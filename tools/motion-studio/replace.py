"""Prepare a camera-registered background for one selected 3D Studio performer."""
import bisect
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


def frames(video, size, count, original=False):
    cap = cv2.VideoCapture(str(video))
    try:
        fps = cap.get(cv2.CAP_PROP_FPS)
        if not cap.isOpened() or not math.isfinite(fps) or fps <= 0:
            raise ValueError("Reference is no longer readable.")
        current = -1
        for i in range(count):
            index = round(i * fps / 30)
            while current < index:
                ok, image = cap.read()
                if not ok:
                    if current < 0 or i < count - 2:
                        raise ValueError("Short decode. Convert the reference to constant frame rate.")
                    break
                current += 1
                timestamp = cap.get(cv2.CAP_PROP_POS_MSEC)
                if timestamp > 0 and abs(timestamp - current * 1000 / fps) > 80:
                    raise ValueError("Irregular timestamps. Convert the shot to constant frame rate first.")
                last = image
            image = cv2.resize(last, size, interpolation=cv2.INTER_AREA)
            yield (image, last) if original else image
    finally:
        cap.release()


def bridge_details(details):
    """Interpolate only small gaps bounded by measurements of the same selected track."""
    times = sorted(map(int, details))
    for part in ("face", "left", "right"):
        previous = None
        for i, t in enumerate(times):
            if part not in details[str(t)]:
                continue
            if previous is not None and i > previous + 1 and t - times[previous] <= 135:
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
    indices = []
    for i in range(count):
        ms = i * 1000 / 30
        j = bisect.bisect_left(times, ms)
        k = min((max(0, j-1), min(j, len(times)-1)), key=lambda n: abs(times[n]-ms))
        if abs(times[k]-ms) > 110:
            raise ValueError(f"Missing dancer at {ms/1000:.2f}s. Correct IDs or trim to one continuous shot.")
        indices.append(k)
    aspect = capture["aspect"]
    w, h = (1280, round(640/aspect)*2) if aspect >= 1 else (round(640*aspect)*2, 1280)
    size = (w, h)
    if min(size) < 32:
        raise ValueError("Unsupported aspect ratio.")
    runtime = Path(job.get("runtime", ""))
    use_depth = job.get("depth", False)
    use_detail = job.get("detail", False)
    camera = Camera() if job.get("cameraTracking") else None
    required = (["depth.onnx"] if use_depth else []) + (["face.task", "hand.task"] if use_detail else [])
    if any(not (runtime / name).is_file() for name in required):
        raise ValueError("Missing detail models. Choose Set up local capture or disable depth and details.")
    if shutil.disk_usage(job_path.parent).free < count * w * h * (11 if use_depth else 7) + 1024**3:
        raise ValueError("Insufficient temporary disk space. Trim the shot or change CAI storage.")
    # Average only observations where the dancer was absent. Inpaint never-visible pixels once.
    total = np.zeros((h, w, 3), np.float32)
    weight = np.zeros((h, w), np.float32)
    @lru_cache(maxsize=7)
    def mask_for(k):
        return read_mask(capture_path.parent, samples[k], size, job.get("padding", 24))
    def mask_at(i):
        # Cover small detector gaps and fast limb edges without combining different IDs.
        mask = mask_for(indices[i]).copy()
        for n in range(max(0, i-2), min(count, i+3)):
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
    try:
        for i, (frame, source) in enumerate(frames(job["reference"], size, count, original=True)):
            sample = samples[indices[i]]
            ms = sample["ms"]
            if tracker and str(ms) not in details:
                others = [s for s in rivals[ms] if s is not sample]
                # Preserve full-resolution detail for small faces and hands.
                best = source if max(source.shape[:2]) > max(size) else frame
                details[str(ms)] = tracker.measure(best, sample, others)
            mask = mask_at(i)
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
            if i % max(1, count // 90):
                continue
            visible = (mask == 0).astype(np.uint8)
            if camera:
                frame = cv2.warpAffine(frame, matrix[:2], size)
                visible = cv2.warpAffine(visible, matrix[:2], size, flags=cv2.INTER_NEAREST)
            cv2.accumulate(frame, total, mask=visible)
            weight += visible
    finally:
        if tracker:
            tracker.close()
    job["details"] = details
    job["cameraKeys"] = [camera_key(m, size) for m in transforms] if camera else []
    missing = (weight < max(1, min(4, count // 8))).astype(np.uint8)
    if missing.mean() > .65:
        raise ValueError("Too little background visible. Use a wider shot.")
    plate = (total / np.maximum(weight, 1)[:, :, None]).astype(np.uint8)
    plate = cv2.inpaint(plate, missing, 5, cv2.INPAINT_TELEA)
    folder = job_path.parent / "background"
    folder.mkdir(exist_ok=True)
    boundary = h * (100 - job.get("foreground", 0)) // 100
    for i, frame in enumerate(frames(job["reference"], size, count)):
        mask = cv2.GaussianBlur(mask_at(i), (0, 0), 2)[:, :, None] / np.float32(255)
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
    info = []
    if camera:
        info.append(f"Camera matches {camera.good}/{count-1}")
    if depth:
        info.append(f"Foreground {covered}/{count} ({depth.provider})")
    if tracker:
        faces = sum("face" in entry for entry in details.values())
        hands = sum("left" in entry or "right" in entry for entry in details.values())
        info += [f"Face {faces}/{len(details)}", f"Hands {hands}/{len(details)}"]
    bridge_details(details)
    job["report"] = info
    job["size"] = size
    job["assignments"][0]["replace"] = True
    job_path.write_text(json.dumps(job), encoding="utf-8")
    print(f"Background ready. {missing.mean():.1%} of pixels required inpainting.", flush=True)


if __name__ == "__main__":
    prepare(Path(sys.argv[1]))
