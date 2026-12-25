"""Prepare a camera-registered background for one selected 3D Studio performer."""
import bisect
from collections import deque
from functools import lru_cache
import json
import math
import shutil
import sys
from pathlib import Path

import cv2
import numpy as np

from vision import Camera, Depth, Detail, camera_key, foreground_mask


def selected_samples(capture, job):
    if len(job["assignments"]) != 1:
        raise ValueError("Assign exactly one dancer in replacement mode.")
    tracks = {track["id"]: track["samples"] for track in capture["tracks"]}
    for swap in job.get("swaps", []):
        a, b, cut = swap["a"], swap["b"], swap["ms"]
        first, second = tracks[a], tracks[b]
        tracks[a] = [s for s in first if s["ms"] < cut] + [s for s in second if s["ms"] >= cut]
        tracks[b] = [s for s in second if s["ms"] < cut] + [s for s in first if s["ms"] >= cut]
    return sorted(tracks[job["assignments"][0]["tracks"][0]], key=lambda s: s["ms"])


def read_mask(folder, sample, size, padding):
    name = sample.get("mask", "")
    if not name or Path(name).name != name:
        raise ValueError("Detect performers again in replacement mode.")
    mask = cv2.imdecode(np.frombuffer((folder / name).read_bytes(), np.uint8), cv2.IMREAD_GRAYSCALE)
    if mask is None or not np.any(mask):
        raise ValueError("Empty performer mask. Choose a clearer shot.")
    mask = cv2.resize(mask, size, interpolation=cv2.INTER_NEAREST)
    r = max(0, min(100, padding))
    return cv2.dilate(mask, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2*r+1, 2*r+1)))


def frames(video, size, count, original=False, timestamps=False):
    cap = cv2.VideoCapture(str(video))
    try:
        fps = cap.get(cv2.CAP_PROP_FPS)
        if not cap.isOpened() or not math.isfinite(fps) or fps <= 0:
            raise ValueError("Reference is no longer readable.")
        current = -1
        for i in range(count):
            index = round(i * fps / 30)
            while current < index:
                # Decode through skipped high-rate samples without transferring unused RGB.
                # Preserve the last decoded picture for the short-tail fallback below.
                skip = current + 1 < index and i < count - 2
                if skip:
                    ok = cap.grab()
                else:
                    ok, image = cap.read()
                if not ok:
                    if current < 0 or i < count - 2:
                        raise ValueError("Short decode. Convert the reference to constant frame rate.")
                    break
                current += 1
                timestamp = cap.get(cv2.CAP_PROP_POS_MSEC)
                if timestamp > 0 and abs(timestamp - current * 1000 / fps) > 80:
                    raise ValueError("Irregular timestamps. Convert the shot to constant frame rate first.")
                if not skip:
                    last = image
            image = cv2.resize(last, size, interpolation=cv2.INTER_AREA)
            if timestamps:
                yield image, round(timestamp if timestamp > 0 else current * 1000 / fps)
            else:
                yield (image, last) if original else image
    finally:
        cap.release()


def shared_texture(before, after):
    def texture(image):
        gray = cv2.cvtColor(image, cv2.COLOR_BGR2GRAY).astype(np.float32)
        return gray - cv2.GaussianBlur(gray, (7, 7), 1.5)
    left, right = texture(before), texture(after)
    if min(left.std(), right.std()) < 2:
        return 1.  # Insufficient texture to prove a discontinuity.
    window = cv2.createHanningWindow(left.shape[::-1], cv2.CV_32F)
    return cv2.phaseCorrelate(left, right, window)[1]


def shared_edges(a, b):
    """Require corroboration from separated margins before vetoing a foreground wipe."""
    first, second = [cv2.cvtColor(im, cv2.COLOR_BGR2GRAY) for im in (a, b)]
    h, w = first.shape
    matches = 0
    for x in (8, w-29):
        for y in (8, h-29):
            region = first[y:y+21, x:x+21]
            if region.std() < 4:
                continue
            search = second[y-8:y+29, x-8:x+29]
            peak = cv2.matchTemplate(search, region, cv2.TM_CCOEFF_NORMED).max()
            matches += int(peak > .85)
    return matches >= 2


def shared_features(a, b):
    """Exclude sudden zoom and roll only with geometrically consistent matches."""
    if not hasattr(cv2, "SIFT_create"):
        return None
    sift = cv2.SIFT_create(nfeatures=128, contrastThreshold=.02)
    (p, first), (q, second) = (sift.detectAndCompute(cv2.cvtColor(im, cv2.COLOR_BGR2GRAY), None)
                              for im in (a, b))
    if min(len(p), len(q)) < 8:
        return None
    pairs = cv2.BFMatcher().knnMatch(first, second, k=2)
    matches = [x for x, y in pairs if x.distance < .8 * y.distance]
    if len(matches) < 3:
        return False
    left = np.float32([p[m.queryIdx].pt for m in matches])
    right = np.float32([q[m.trainIdx].pt for m in matches])
    transform, inliers = cv2.estimateAffinePartial2D(left, right, method=cv2.RANSAC,
                                                    ransacReprojThreshold=2., maxIters=200)
    if transform is None or not .4 < np.linalg.norm(transform[:, 0]) < 2.5:
        return False
    if inliers is None or inliers.sum() < 3:
        return False
    # Repeated texture can produce coincidental keypoint matches. Validate the image overlap.
    gray = cv2.cvtColor(a, cv2.COLOR_BGR2GRAY)
    warped = cv2.warpAffine(gray, transform, gray.shape[::-1])
    visible = cv2.warpAffine(np.ones_like(gray), transform, gray.shape[::-1]) > 0
    if visible.mean() < .2:
        return False
    x = warped[visible].astype(np.float32)
    y = cv2.cvtColor(b, cv2.COLOR_BGR2GRAY)[visible].astype(np.float32)
    return bool(x.std() > 2 and y.std() > 2 and np.corrcoef(x, y)[0, 1] > .45)


def shot_boundaries(images):
    """Return (first output frame, source ms) for persistent, distributed changes only."""
    def histogram(image):
        return cv2.calcHist([image], [0, 1, 2], None, [6, 6, 6], [0, 256] * 3)
    window = deque(maxlen=6)
    cuts = []
    for i, (image, stamp) in enumerate(images):
        if window and stamp == window[-1][1]:
            continue  # A repeated 24 Hz image adds no evidence against a flash.
        tiles = cv2.resize(image, (10, 6), interpolation=cv2.INTER_AREA)
        window.append((image, stamp, tiles, i))
        if len(window) < 6:
            continue
        a, b = window[2], window[3]
        jumps = cv2.absdiff(a[2], b[2]).mean(axis=2)
        jump = jumps.mean()
        if jump < 3.5 or np.count_nonzero(jumps > 3) < 24:
            continue
        neighbors = [(window[k], window[k+1]) for k in (0, 1, 3, 4)]
        if any(cv2.absdiff(x[2], y[2]).mean() > .65 * jump for x, y in neighbors):
            continue
        # A single moderately strong peak can come from the moving foreground.
        support = shared_texture(a[0], b[0])
        if support >= .35 or np.median([support, shared_texture(window[1][0], window[4][0]),
                                        shared_texture(window[0][0], window[5][0])]) >= .20:
            continue
        if shared_edges(a[0], b[0]):
            continue
        # Check expensive features only after lighting, motion and flash rejection.
        shared = shared_features(a[0], b[0])
        if shared:
            continue
        if np.count_nonzero(jumps > 23) >= 36 and cv2.compareHist(
                histogram(a[0]), histogram(b[0]), cv2.HISTCMP_BHATTACHARYYA) >= .55:
            cuts.append((b[3], b[1]))
        # A similar palette requires positive evidence from both neighboring shots.
        elif shared is False and all(shared_texture(x[0], y[0]) > .45 for x, y in neighbors):
            cuts.append((b[3], b[1]))
    return cuts


def sample_indices(times, count, cuts):
    """Select only measurements inside the same source shot, including at non-30 Hz rates."""
    indices = []
    lo = first = 0
    for end, stamp in [*cuts, (count, math.inf)]:
        hi = bisect.bisect_left(times, stamp)
        for i in range(first, end):
            ms = i * 1000 / 30
            if lo < hi:
                j = bisect.bisect_left(times, ms, lo, hi)
                k = min((max(lo, j-1), min(j, hi-1)), key=lambda n: abs(times[n] - ms))
                if abs(times[k] - ms) <= 110:
                    indices.append(k)
                    continue
            raise ValueError(f"Missing dancer at {ms/1000:.2f}s. Correct IDs or trim to one continuous shot.")
        first, lo = end, hi
    return indices


def bridge_details(details, cuts=()):
    """Interpolate only small gaps bounded by measurements of the same selected track."""
    times = sorted(map(int, details))
    for part in ("face", "left", "right"):
        previous = None
        for i, t in enumerate(times):
            if part not in details[str(t)]:
                continue
            if (previous is not None and i > previous + 1 and t - times[previous] <= 135
                    and bisect.bisect_right(cuts, times[previous]) == bisect.bisect_right(cuts, t)):
                start = times[previous]
                a, b = details[str(start)][part], details[str(t)][part]
                for m in times[previous+1:i]:
                    f = (m-start) / (t-start)
                    if part == "face":
                        value = {k: (1-f)*a[k] + f*b[k] for k in a.keys() & b.keys()}
                    else:
                        value = ((1-f)*np.asarray(a) + f*np.asarray(b)).tolist()
                    details[str(m)][part] = value
            previous = i


def prepare(job_path):
    job = json.loads(job_path.read_text(encoding="utf-8"))
    capture_path = Path(job["capture"])
    capture = json.loads(capture_path.read_text(encoding="utf-8"))
    samples = selected_samples(capture, job)
    times = [s["ms"] for s in samples]
    count = math.ceil(capture["duration_ms"] * 30 / 1000)
    if not times or count <= 0:
        raise ValueError("No frames for this track.")
    indices = sample_indices(times, count, [])
    aspect = capture["aspect"]
    w, h = (1280, round(640/aspect)*2) if aspect >= 1 else (round(640*aspect)*2, 1280)
    size = (w, h)
    if min(size) < 32:
        raise ValueError("Unsupported aspect ratio.")
    runtime = Path(job.get("runtime", ""))
    use_depth = job.get("depth", False)
    use_detail = job.get("detail", False)
    required = (["depth.onnx"] if use_depth else []) + (["face.task", "hand.task"] if use_detail else [])
    if any(not (runtime / name).is_file() for name in required):
        raise ValueError("Missing detail models. Choose Set up local capture or disable depth and details.")
    if shutil.disk_usage(job_path.parent).free < count * w * h * (11 if use_depth else 7) + 1024**3:
        raise ValueError("Insufficient temporary disk space. Trim the shot or change CAI storage.")
    cuts = shot_boundaries(frames(job["reference"], (160, 96), count, timestamps=True))
    if cuts:
        indices = sample_indices(times, count, cuts)
    # Average only observations where the dancer was absent. Inpaint never-visible pixels once.
    total = np.zeros((h, w, 3), np.float32)
    weight = np.zeros((h, w), np.float32)
    @lru_cache(maxsize=7)
    def mask_for(k):
        return read_mask(capture_path.parent, samples[k], size, job.get("padding", 24))
    def mask_at(i, first, end):
        # Cover small detector gaps and fast limb edges without combining different IDs.
        mask = mask_for(indices[i]).copy()
        for n in range(max(first, i-2), min(end, i+3)):
            cv2.bitwise_or(mask, mask_for(indices[n]), dst=mask)
        return mask
    transforms = []
    details = {}
    rivals = {}
    for track in capture["tracks"]:
        for s in track["samples"]:
            rivals.setdefault(s["ms"], []).append(s)
    depth = Depth(runtime / "depth.onnx") if use_depth else None
    front = job_path.parent / "front"
    if depth:
        front.mkdir(exist_ok=True)
    covered = 0
    tracker = Detail(runtime) if use_detail else None
    folder = job_path.parent / "background"
    folder.mkdir(exist_ok=True)
    boundary = h * (100 - job.get("foreground", 0)) // 100
    source_frames = frames(job["reference"], size, count, original=True)
    clean_frames = frames(job["reference"], size, count)
    first = matched = 0
    missing_fraction = 0.
    try:
        # Advance both decoders sequentially. Retain only one shot-sized plate in memory.
        for end in [f for f, _ in cuts] + [count]:
            camera = Camera() if job.get("cameraTracking") else None
            total.fill(0)
            weight.fill(0)
            for i in range(first, end):
                frame, source = next(source_frames)
                sample = samples[indices[i]]
                ms = sample["ms"]
                if tracker and str(ms) not in details:
                    others = [s for s in rivals[ms] if s is not sample]
                    # Preserve full-resolution detail for small faces and hands.
                    best = source if max(source.shape[:2]) > max(size) else frame
                    details[str(ms)] = tracker.measure(best, sample, others)
                mask = mask_at(i, first, end)
                if depth:
                    raw = read_mask(capture_path.parent, sample, size, 0)
                    alpha = foreground_mask(depth(frame), raw, sample["image"])
                    covered += int(np.any(alpha > 127))
                    layer = cv2.cvtColor(frame, cv2.COLOR_BGR2BGRA)
                    layer[:, :, 3] = alpha
                    layer[alpha == 0] = 0
                    ok, encoded = cv2.imencode(".png", layer, [cv2.IMWRITE_PNG_COMPRESSION, 1])
                    if not ok:
                        raise RuntimeError("Could not save foreground layer.")
                    (front / f"frame-{i+1:04d}.png").write_bytes(encoded.tobytes())
                    # Register stable background only. Keep foreground objects out of the clean plate.
                    mask[alpha > 30] = 255
                matrix = camera.update(frame, mask) if camera else np.eye(3)
                transforms.append(matrix)
                if i % 30 == 0:
                    print(f"Tracking camera and pose {i+1}/{count}", flush=True)
                if (i - first) % max(1, (end - first) // 90):
                    continue
                visible = (mask == 0).astype(np.uint8)
                if camera:
                    frame = cv2.warpAffine(frame, matrix[:2], size)
                    visible = cv2.warpAffine(visible, matrix[:2], size, flags=cv2.INTER_NEAREST)
                cv2.accumulate(frame, total, mask=visible)
                weight += visible
            if camera:
                matched += camera.good
            missing = (weight < max(1, min(4, (end - first) // 8))).astype(np.uint8)
            if missing.mean() > .65:
                raise ValueError("Too little background visible. Use a wider shot.")
            plate = (total / np.maximum(weight, 1)[:, :, None]).astype(np.uint8)
            plate = cv2.inpaint(plate, missing, 5, cv2.INPAINT_TELEA)
            missing_fraction += missing.mean() * (end - first) / count
            for i in range(first, end):
                frame = next(clean_frames)
                mask = cv2.GaussianBlur(mask_at(i, first, end), (0, 0), 2)[:, :, None] / np.float32(255)
                mask[boundary:] = 0
                local = plate
                if camera:
                    inverse = cv2.invertAffineTransform(transforms[i][:2])
                    local = cv2.warpAffine(plate, inverse, size, borderMode=cv2.BORDER_REPLICATE)
                cleaned = np.rint(frame * (1-mask) + local * mask).astype(np.uint8)
                ok, data = cv2.imencode(".png", cleaned, [cv2.IMWRITE_PNG_COMPRESSION, 1])
                if not ok:
                    raise RuntimeError("Could not save cleaned background.")
                (folder / f"frame-{i+1:04d}.png").write_bytes(data.tobytes())
                if not i % 30:
                    print(f"Rebuilding background {i+1}/{count}", flush=True)
            first = end
    finally:
        source_frames.close()
        clean_frames.close()
        if tracker:
            tracker.close()
    job["details"] = details
    job["cameraKeys"] = [camera_key(m, size) for m in transforms] if camera else []
    job["shotBoundaries"] = cuts
    info = []
    if cuts:
        info.append(f"Separated {len(cuts)+1} shots for background and pose tracking")
    if camera:
        info.append(f"Camera matches {matched}/{count-1-len(cuts)}")
    if depth:
        info.append(f"Foreground {covered}/{count} ({depth.provider})")
    if tracker:
        faces = sum("face" in entry for entry in details.values())
        hands = sum("left" in entry or "right" in entry for entry in details.values())
        info += [f"Face {faces}/{len(details)}", f"Hands {hands}/{len(details)}"]
    bridge_details(details, [stamp for _, stamp in cuts])
    job["report"] = info
    job["size"] = size
    job["assignments"][0]["replace"] = True
    job_path.write_text(json.dumps(job), encoding="utf-8")
    print(f"Background ready. {missing_fraction:.1%} of pixels required inpainting.", flush=True)


if __name__ == "__main__":
    prepare(Path(sys.argv[1]))
