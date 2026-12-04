"""Analyze a source interval with local FFmpeg, OpenCV and Tesseract."""
import csv
from bisect import bisect_left
from fractions import Fraction
import io
import json
import subprocess
import sys
from pathlib import Path

import cv2
import numpy as np


NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
WIDTH, HEIGHT = 256, 144


def frames(config, start, end, fps, width, height, filters, fmt="gray"):
    command = [config["ffmpeg"], "-nostdin", "-v", "error", "-ss", f"{start/1000:.6f}",
               "-protocol_whitelist", "file", "-i", config["source"], "-t", f"{(end-start)/1000:.6f}",
               "-map", "0:v:0", "-an", "-sn", "-dn", "-vf", f"fps={fps},{filters}", "-pix_fmt", fmt,
               "-threads", "1", "-f", "rawvideo", "pipe:1"]
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, creationflags=NO_WINDOW) as child:
        try:
            channels = 3 if fmt == "bgr24" else 1
            size = width * height * channels
            index = 0
            while data := child.stdout.read(size):
                if len(data) != size:
                    raise RuntimeError("Incomplete gameplay frame from FFmpeg.")
                stamp = min(end - 1, start + round(index * 1000 / fps))
                shape = (height, width, 3) if channels == 3 else (height, width)
                yield stamp, np.frombuffer(data, dtype=np.uint8).reshape(shape)
                index += 1
            if child.wait() != 0:
                raise RuntimeError("The gameplay motion scan could not decode the requested source.")
        finally:
            if child.poll() is None:
                child.kill()


def motion_samples(config, start, end, rate):
    previous = None
    for stamp, image in frames(config, start, end, rate, WIDTH, HEIGHT, f"scale={WIDTH}:{HEIGHT}"):
        central = image[16:132, 48:210]
        if previous is not None:
            flow = cv2.calcOpticalFlowFarneback(previous, central, None, .5, 2, 13, 2, 5, 1.1, 0)
            length = cv2.magnitude(flow[..., 0], flow[..., 1])
            change = float(np.mean(cv2.absdiff(previous, central)))
            luma = float(np.mean(central) - np.mean(previous))
            active = length >= .35
            vertical = float(np.mean(flow[..., 1][active])) if np.any(active) else 0
            strength = float(np.percentile(length, 85))
            score = 2 * strength + .7 * change + .35 * abs(luma) + abs(vertical)
            yield {"ms": stamp, "score": round(score, 2), "flow": round(strength, 2),
                   "vertical": round(vertical, 2), "flash": round(luma, 2)}
        previous = central


def scan_motion(config):
    start, end = config["start"], config["end"]
    profile = config["profile"]
    rate = [8, 12, 20, 30][profile]
    bucket_ms = [2200, 1500, 1050, 800][profile]
    peaks = {}
    flashes = {}
    count = 0
    for point in motion_samples(config, start, end, rate):
        bucket = (point["ms"] - start) // bucket_ms
        if bucket not in peaks or point["score"] > peaks[bucket]["score"]:
            peaks[bucket] = point
        flash_bucket = (point["ms"] - start) // max(350, bucket_ms // 2)
        if point["flash"] >= 7 and (flash_bucket not in flashes or point["flash"] > flashes[flash_bucket]["flash"]):
            flashes[flash_bucket] = point
        count += 1
    candidates = [point for point in peaks.values() if point["score"] >= 7.0]
    primary_times = [point["ms"] for point in candidates]
    last_flash = -1000
    for point in flashes.values():
        first = bisect_left(primary_times, point["ms"] - 180)
        near_motion = first < len(primary_times) and primary_times[first] <= point["ms"] + 180
        if not near_motion and point["ms"] - last_flash > 180:
            candidates.append(point)
            last_flash = point["ms"]
    # Densely inspect the strongest windows while retaining candidates throughout the source.
    refine_count = [6, 12, 20, 30][profile]
    dense_rate = min(240, max(rate, config.get("sourceFps", 120)))
    for point in sorted(candidates, key=lambda p: p["score"], reverse=True)[:refine_count]:
        begin = max(start, point["ms"] - 125)
        stop = min(end, point["ms"] + 125)
        dense = list(motion_samples(config, begin, stop, dense_rate))
        if dense:
            # Per-source-frame differences are smaller. Compare nearby flashes and motion locally.
            best = max(dense, key=lambda sample: sample["score"])
            point.update({"ms": best["ms"], "refined": True, "flash": best["flash"],
                          "vertical": best["vertical"], "flow": best["flow"]})
            read_damage_cues(config, point)
    return {"motionFrames": count, "motion": sorted(candidates, key=lambda p: p["ms"])}


def read_damage_cues(config, point):
    engine = config.get("ocr")
    if not engine:
        return
    begin = max(config["start"], point["ms"] - 200)
    end = min(config["end"], point["ms"] + 350)
    # The cropped battlefield excludes the party list and the challenge banner.
    crop = "crop=iw*.60:ih*.51:iw*.20:ih*.27,scale=800:400"
    found = {}
    for stamp, picture in frames(config, begin, end, 12, 800, 400, crop, "bgr24"):
        hsv = cv2.cvtColor(picture, cv2.COLOR_BGR2HSV)
        bright = cv2.inRange(hsv, (0, 115, 160), (179, 255, 255))
        close = cv2.morphologyEx(bright, cv2.MORPH_CLOSE, np.ones((2, 2), dtype=np.uint8))
        ok, image = cv2.imencode(".png", 255 - close)
        if not ok:
            continue
        result = subprocess.run([engine, "stdin", "stdout", "-l", "eng", "--psm", "11",
                                 "-c", "tessedit_char_whitelist=0123456789", "tsv"],
                                input=image.tobytes(), capture_output=True, creationflags=NO_WINDOW, timeout=8)
        if result.returncode:
            continue
        for item in csv.DictReader(io.StringIO(result.stdout.decode("utf-8", "replace")), delimiter="\t"):
            text = (item["text"] or "").strip()
            if text.isascii() and text.isdigit() and 4 <= len(text) <= 8 and float(item["conf"]) >= 53:
                found.setdefault(text, stamp)
    if found:
        point["numbers"] = [{"digits": digits, "ms": stamp} for digits, stamp in sorted(found.items(), key=lambda pair: pair[1])[:6]]


def ocr_rows(engine, crop):
    # The four English party labels use fixed relative rows at the default Genshin HUD scale.
    tiles = []
    for center in (.255, .333, .417, .503):
        row = round((center - .235) / .303 * crop.shape[0])
        radius = max(7, round(crop.shape[0] * .045))
        band = crop[max(0, row-radius):min(crop.shape[0], row+radius)]
        if band.size == 0:
            return []
        band = cv2.resize(band, (400, 48), interpolation=cv2.INTER_CUBIC)
        _, band = cv2.threshold(band, 195, 255, cv2.THRESH_BINARY_INV)
        tiles.append(cv2.copyMakeBorder(band, 12, 12, 12, 12, cv2.BORDER_CONSTANT, value=255))
    ok, image = cv2.imencode(".png", np.vstack(tiles))
    if not ok:
        return []
    response = subprocess.run([engine, "stdin", "stdout", "-l", "eng", "--psm", "6", "tsv"],
                              input=image.tobytes(), capture_output=True, creationflags=NO_WINDOW, timeout=10)
    if response.returncode:
        return []
    rows = [[], [], [], []]
    for item in csv.DictReader(io.StringIO(response.stdout.decode("utf-8", "replace")), delimiter="\t"):
        text = "".join(character for character in (item["text"] or "") if character.isalpha())
        confidence = float(item["conf"])
        if 3 <= len(text) <= 24 and confidence >= 42:
            y = int(item["top"]) + int(item["height"]) // 2
            rows[min(3, y // 72)].append((text, confidence))
    return [" ".join(word for word, _ in row) for row in rows]


def scan_hud(config):
    engine = config.get("ocr")
    if not engine:
        return []
    start, end = config["start"], config["end"]
    samples = []
    rate = 2 if config["profile"] >= 2 else 1
    crop = "crop=iw*.097:ih*.303:iw*.823:ih*.235,scale=280:440"
    for stamp, picture in frames(config, start, end, rate, 280, 440, crop):
        rows = ocr_rows(engine, picture)
        if sum(bool(name) for name in rows) >= 2:
            samples.append({"ms": stamp, "party": rows})
    return samples


def main():
    cv2.setNumThreads(2)
    config = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    if config["actions"] and config.get("ffprobe"):
        probe = subprocess.run([config["ffprobe"], "-v", "error", "-protocol_whitelist", "file",
                                "-select_streams", "v:0", "-show_entries", "stream=avg_frame_rate",
                                "-of", "csv=p=0", config["source"]], capture_output=True,
                               creationflags=NO_WINDOW, timeout=12)
        try:
            config["sourceFps"] = round(float(Fraction(probe.stdout.decode("ascii").strip())))
        except (ZeroDivisionError, ValueError):
            config["sourceFps"] = 120
    result = {"motionFrames": 0, "motion": []}
    if config["actions"]:
        result = scan_motion(config)
    result["hud"] = scan_hud(config)
    result["sourceFps"] = config.get("sourceFps", 120)
    print(json.dumps(result, ensure_ascii=True, separators=(",", ":")), flush=True)


if __name__ == "__main__":
    main()
