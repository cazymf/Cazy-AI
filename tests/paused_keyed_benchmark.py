"""Compare paused color + transform edits against a pre-change editor build.

Use the same --measure-seeks keyed harness on both runs. Inputs are synthetic,
including sparse B pictures, full / absent / partial tags and off-grid trims.
The previous binary must retain its ordinary separate compositor for the
new eligible cases. Use the same release media tools in both build folders.
"""

import argparse
import json
import os
from pathlib import Path
import statistics
import subprocess

from cold_seek_benchmark import ffmpeg, fixture, require, run


TARGETS = ("small-24-zoom", "small-24-still", "vfr-60-hold", "tagged-60-hold",
           "vfr-30-crop", "tagged-24-zoom", "main-120-zoom", "main-60-crop")
CONTROLS = ("partial-60-zoom", "tagged-24-rotate", "vfr-60-opacity", "tagged-24-dense")
TIMES = ("firstUs", "finalUs", "parkedUs", "adjustUs")
STRIDE = 640 * 360 * 3


def prepare(args):
    fixture(args, "main", 2560, 120, 14, 250)
    fixture(args, "vfr", 1280, 60, 14, 250)
    for variant in ("partial", "tagged"):
        tags = "h264_metadata=video_full_range_flag=0"
        if variant == "tagged":
            tags += ":colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1"
        ffmpeg(args, "-i", args.output / "vfr.mp4", "-c:v", "copy", "-bsf:v", tags,
               args.output / (variant + ".mp4"))
    ffmpeg(args, "-f", "lavfi", "-i", "testsrc2=size=320x180:rate=24:duration=14,setsar=1",
           "-c:v", "libx264", "-threads", "2", "-pix_fmt", "yuv420p", args.output / "small.mp4")
    for kind in ("main", "vfr", "small", "tagged", "partial"):
        path = args.output / f"{kind}.mp4"
        tags = ("color_range", "color_space", "color_primaries", "color_transfer")
        probe = json.loads(run([args.ffprobe, "-v", "error", "-select_streams", "v:0",
                                "-show_entries", "stream=" + ",".join(tags), "-of", "json", path]))
        expected = ["tv"] + ["bt709"] * 3 if kind == "tagged" else ["unknown"] * 4
        if kind == "partial":
            expected[0] = "tv"
        require([probe["streams"][0].get(k, "unknown") for k in tags] == expected,
                f"Unexpected source tags in {path}")


def compare(args, name, after="optimized"):
    fps = int(name.split("-")[1])
    before, current = [args.output / f"{name}-{key}" for key in ("control", after)]
    left, right = [json.loads((folder / "timing.json").read_bytes()) for folder in (before, current)]
    indices = [(row["ms"] * fps + 500) // 1000 for row in left]
    require(len(set(indices)) == len(indices) == len(right) == 13, f"Incomplete trace in {name}")
    expected = name in TARGETS and not args.fallback
    for a, b in zip(left, right):
        require(a["ms"] == b["ms"], f"Clock mismatch in {name}")
        for field in ("spatial", "adjustSpatial"):
            require(not a[field] and b[field] == expected, f"Wrong route in {name} at {b['ms']} for {field}")
        for stage in ("first", "final", "parked", "adjusted"):
            png = f"{a['ms']}-{stage}.png"
            require((before / png).read_bytes() == (current / png).read_bytes(), f"{name} changed {png}")
    pictures = b"".join((current / f"{r['ms']}-final.png").read_bytes() for r in right)
    pixels = ffmpeg(args, "-threads", "2", "-f", "image2pipe", "-c:v", "png", "-i", "pipe:0",
                    "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1", data=pictures)
    require(len(pixels) == len(indices) * STRIDE, f"Missing settled frame in {name}")
    samples = {n: pixels[i*STRIDE:(i+1)*STRIDE] for i, n in enumerate(indices)}

    def decode(folder):
        movie = folder / "reference.mp4"
        probe = json.loads(run([args.ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries",
                                "stream=width,height,avg_frame_rate", "-of", "json", movie]))["streams"][0]
        require((probe["width"], probe["height"], probe["avg_frame_rate"]) == (640, 360, f"{fps}/1"),
                f"Wrong output clock or size in {movie}")
        return subprocess.Popen([args.ffmpeg, "-v", "error", "-nostdin", "-threads", "2", "-i", movie,
                                 "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"],
                                stdout=subprocess.PIPE)

    count = (2632 * fps + 500) // 1000
    errors = []
    with decode(before) as a, decode(current) as b:
        for n in range(count):
            frame = a.stdout.read(STRIDE)
            require(len(frame) == STRIDE and frame == b.stdout.read(STRIDE), f"Different movie frame {n} in {name}")
            if n in samples:
                errors.append(sum(abs(x-y) for x, y in zip(frame, samples[n])) / STRIDE)
        require(not a.stdout.read(1) and not b.stdout.read(1), f"Extra movie frame in {name}")
        require(a.wait(timeout=15) == b.wait(timeout=15) == 0, f"Decoder failed in {name}")
    require(len(errors) == len(samples) and max(errors) < 5, f"Preview/export disagreement in {name}: {errors}")
    return {"case": name, "frames": count, "maxRgbMae": round(max(errors), 3),
            "control": left, "optimized": right}


def summarize(rows):
    print(f"Matched {sum(len(r['control']) for r in rows)*4} preview images and "
          f"{sum(r['frames'] for r in rows)} decoded movie frames")
    for label in ("control", "optimized"):
        traces = [t for row in rows if row["case"] in TARGETS for t in row[label]]
        print(label, len(traces), "target edits, median milliseconds",
              {k[:-2]: round(statistics.median(r[k] for r in traces)/1000, 2) for k in TIMES})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--ffprobe", default="ffprobe")
    parser.add_argument("--fallback", action="store_true", help="Test a build missing the optional filter DLL")
    args = parser.parse_args()
    require(not args.test.samefile(args.baseline), "Use two distinct builds")
    args.output.mkdir(parents=True)
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    os.environ["QT_FORCE_STDERR_LOGGING"] = "1"
    prepare(args)
    rows = []
    for i, name in enumerate(TARGETS + CONTROLS):
        source, fps, variant = name.split("-")
        pair = [("control", args.baseline), ("optimized", args.test)]
        if i % 2:
            pair.reverse()
        for label, binary in pair:
            run([binary, "--measure-seeks", args.output / f"{source}.mp4", args.output / f"{name}-{label}",
                 "keyed", fps, variant, "14000"])
        rows.append(compare(args, name))
        (args.output / "results.json").write_text(json.dumps(rows, indent=2), encoding="utf-8")
        print(f"Verified {name}, max RGB MAE {rows[-1]['maxRgbMae']}", flush=True)
    summarize(rows)


if __name__ == "__main__":
    main()
