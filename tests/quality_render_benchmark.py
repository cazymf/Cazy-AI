"""Independently verify Quality Lab test-render timing and image identity.

Run after CazyAI --quality-test-render with CAZY_TEST_QUALITY_OUTPUT set
to a fresh directory. Use an independent FFmpeg build for decoding.
"""

import argparse
from array import array
from fractions import Fraction
import json
import math
from pathlib import Path

from cold_seek_benchmark import ffmpeg, require, run


# Relative timeline start in project frames, output rate and expected count.
OUTPUTS = {
    "full.mp4": (0, 24, 240),
    "Test 4500-8500 ms.mp4": (108, 24, 96),
    "Test 2500-5500 ms.mp4": (60, 60, 180),
    "Test 620-1020 ms.mp4": (15, 24, 9),
    "Test 680-1030 ms.mp4": (16, 24, 9),
    "Test 0-3000 ms.mp4": (0, 24, 72),
}
STRIDE = 320 * 180 * 3


def probe(args, path, rate, count):
    streams = json.loads(run([args.ffprobe, "-v", "error", "-show_entries",
                              "stream=codec_type,avg_frame_rate,width,height,duration,nb_frames",
                              "-of", "json", path]))["streams"]
    video, = [s for s in streams if s["codec_type"] == "video"]
    audio, = [s for s in streams if s["codec_type"] == "audio"]
    require((video["width"], video["height"], Fraction(video["avg_frame_rate"]), int(video["nb_frames"]))
            == (320, 180, rate, count), f"Wrong video stream in {path.name}")
    duration = count / rate
    for stream in (video, audio):
        require(abs(float(stream["duration"]) - duration) < .002, f"Duration mismatch in {path.name}")
    samples = array("h")
    samples.frombytes(ffmpeg(args, "-threads", "2", "-i", path, "-map", "0:a:0",
                             "-ac", "1", "-ar", "48000", "-f", "s16le", "-"))
    target = round(duration*48000)
    require(target <= len(samples) <= target + 1024, f"Wrong audio length in {path.name}")
    levels = []
    for at in range(0, target - 2400 + 1, 2400):
        window = samples[at:at+2400]
        levels.append(math.sqrt(sum(x*x for x in window) / 2400)/32768)
    require(levels and min(levels) > .005, f"Unexpected silent audio in {path.name}")
    return round(min(levels), 4)


def frame_at(n, rate):
    # Native / Duplicate selects the last frame before this sample's
    # upper half-frame. A boundary tie belongs to the following sample.
    return ((2*n + 1)*24 - 1) // (2*rate)


def compare(args, path, reference):
    start, rate, count = OUTPUTS[path.name]
    low_rms = probe(args, path, rate, count)
    pixels = ffmpeg(args, "-threads", "2", "-i", path, "-an", "-fps_mode", "passthrough",
                    "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1")
    require(len(pixels) == count * STRIDE, f"Wrong decoded count in {path.name}")
    errors = []
    for n in range(count):
        source = start + frame_at(n, rate)
        expected = 14 if 15 <= source <= 22 else source
        actual = pixels[n*STRIDE:(n+1)*STRIDE]
        marker = sum((actual[3*(16*320+20+40*bit)] > 128) << bit for bit in range(8))
        require(marker == expected, f"{path.name} frame {n} shows {marker}, expected {expected}")
        if reference is not None:
            target = reference[source*STRIDE:(source+1)*STRIDE]
            errors.append(sum(abs(a-b) for a, b in zip(actual, target)) / STRIDE)
    require(max(errors, default=0.) < 4, f"Substantial disagreement with full delivery in {path.name}")
    return pixels, {"frames": count, "fps": rate, "minAudioRms": low_rms,
                    "maxFrameRgbMae": round(max(errors, default=0.), 4)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--ffprobe", default="ffprobe")
    args = parser.parse_args()
    paths = [args.output / "full.mp4", *sorted(args.output.glob("FinishedExports/Quality Tests/*/*.mp4"))]
    require(len(paths) == len(OUTPUTS) and {p.name for p in paths} == OUTPUTS.keys(),
            "A requested output is missing, duplicated or failed to cancel")
    require((args.output / "numbered.mp4").read_bytes() == (args.output / "previous.mp4").read_bytes(),
            "The previous delivery was modified")
    kept, = args.output.glob("FinishedExports/Quality Tests/*/kept.txt")
    require(kept.read_bytes() == b"keep", "A newer file was overwritten")
    reference = None
    records = {}
    for path in paths:
        frames, info = compare(args, path, reference)
        if reference is None:
            reference = frames
        records[path.name] = info
        print(path.name, info)
    print("Verified", sum(r["frames"] for r in records.values()), "decoded pictures and all audio windows.")


if __name__ == "__main__":
    main()
