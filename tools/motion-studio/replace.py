"""Prepare a fixed-camera background for one selected 3D Studio performer."""
import bisect
from functools import lru_cache
import json
import math
import shutil
import sys
from pathlib import Path

import cv2
import numpy as np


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


def frames(video, size, count):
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
            yield cv2.resize(last, size, interpolation=cv2.INTER_AREA)
    finally:
        cap.release()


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
    if shutil.disk_usage(job_path.parent).free < count * w * h * 7 + 1024**3:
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
    for i, frame in enumerate(frames(job["reference"], size, count)):
        if i % max(1, count // 90):
            continue
        visible = (mask_at(i) == 0).astype(np.uint8)
        cv2.accumulate(frame, total, mask=visible)
        weight += visible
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
        cleaned = np.rint(frame * (1-mask) + plate * mask).astype(np.uint8)
        ok, data = cv2.imencode(".png", cleaned, [cv2.IMWRITE_PNG_COMPRESSION, 1])
        if not ok:
            raise RuntimeError("Could not save cleaned background.")
        (folder / f"frame-{i+1:04d}.png").write_bytes(data.tobytes())
        if not i % 30:
            print(f"Rebuilding background {i+1}/{count}", flush=True)
    job["size"] = size
    job["assignments"][0]["replace"] = True
    job_path.write_text(json.dumps(job), encoding="utf-8")
    print(f"Background ready. {missing.mean():.1%} of pixels required inpainting.", flush=True)


if __name__ == "__main__":
    prepare(Path(sys.argv[1]))
