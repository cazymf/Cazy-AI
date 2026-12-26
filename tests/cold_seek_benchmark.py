"""Generate numbered long-GOP media and measure CAI paused timeline seeks.

Uses Python 3.10+ and FFmpeg with libx264. The optional baseline executable
needs the same test harness, with the production sources left untouched.
All inputs are synthetic. A fresh output path is required.
"""

import argparse
import json
import math
import os
from pathlib import Path
import statistics
import subprocess
import sys


def run(args, **options):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, timeout=240, **options).stdout


def ffmpeg(args, *options, data=None):
    return run([args.ffmpeg, "-v", "error", "-nostdin", "-n", *options], input=data)


def require(test, detail):
    if not test:
        raise RuntimeError(detail)


# Twelve bits encode the source index in presentation order, before the
# VFR drop. Long footage stays below 4096 frames. A held B picture must
# not disappear when its interval is longer than the seek lookback.
def retained(index):
    return not (220 <= index <= 490) or not index % 7


def fixture(args, name, width, rate, seconds, gop):
    path = args.output / (name + ".mp4")
    pattern = (f"nullsrc=size=192x16:rate={rate}:duration={seconds},"
               "geq=lum='if(bitand(floor(N/pow(2,floor(X/16))),1),232,20)':cb=128:cr=128")
    select = "select='if(between(n,220,490),not(mod(n,7)),1)'" if name == "vfr" else "null"
    graph = (f"[1:v]scale={width}:{width//16}:flags=neighbor[c];"
             f"[0:v][c]overlay=0:0:shortest=1,{select},setsar=1")
    ffmpeg(args, "-filter_complex_threads", "2", "-f", "lavfi", "-i",
           f"testsrc2=size={width}x{width*9//16}:rate={rate}:duration={seconds}", "-f", "lavfi",
           "-i", pattern, "-filter_complex", graph, "-an", "-c:v", "libx264", "-preset",
           "veryfast", "-threads", "4", "-bf", "3", "-sc_threshold", "0", "-g", str(gop),
           "-crf", "20", "-pix_fmt", "yuv420p", "-fps_mode", "passthrough",
           "-video_track_timescale", "15360", path)

    probe = json.loads(run([args.ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries",
                            "packet=pts_time,flags:stream=has_b_frames", "-of", "json", path]))
    packets = probe["packets"]
    expected = [i for i in range(rate*seconds) if name != "vfr" or retained(i)]
    require(probe["streams"][0]["has_b_frames"] > 0, f"{name} has no reordered frames")
    require(sum("K" in p["flags"] for p in packets) == math.ceil(len(expected)/gop), "Wrong GOP")
    actual = sorted(float(p["pts_time"]) for p in packets)
    require(len(actual) == len(expected) and all(abs(t-i/rate) < .000002 for t, i in zip(actual, expected)),
            f"{name} timestamps do not match the numbered source")
    bars = ffmpeg(args, "-threads", "3", "-i", path, "-vf", "crop=iw:iw/16:0:0,scale=192:16:flags=neighbor",
                  "-fps_mode", "passthrough", "-pix_fmt", "gray", "-f", "rawvideo", "pipe:1")
    require(len(bars) == len(expected) * 192 * 16, "Source truncated")
    for n, index in enumerate(expected):
        base = (16*n + 8)*192 + 8
        value = sum((bars[base + 16*bit] > 125) << bit for bit in range(12))
        require(value == index, f"{name} frame {n} has marker {value}, expected {index}")
    if name == "vfr":
        ffmpeg(args, "-display_rotation", "90", "-i", path, "-c", "copy", args.output / "portrait.mp4")


def marker(frame, source, rate, trim):
    src_rate = 120 if source == "main" else 60
    # Exclude a sample exactly at the upper boundary, with integer maths.
    index = (src_rate * (1000*(2*frame+1) + 2*trim*rate) - 1) // (2000*rate)
    if source in ("portrait", "vfr"):
        while not retained(index):
            index -= 1
    return index


def check_pixels(image, frame, case, stage, overlay=False):
    source, mode, rate = case
    trim = 830 if overlay else 109 if mode == "trim" else 0
    count = 4 if mode == "blur" and stage != "first" else 1
    ids = [marker(max(0, frame-i), source, rate, trim) for i in range(count)]
    for bit in range(12):
        x, y = int((bit+.5)*640/12), 18
        width = 640
        if overlay:
            x, y = 355 + int((bit+.5)*224/12), 123
        elif source == "portrait":
            x, y, width = y, 639-x, 360
        elif mode == "maximum":
            x, y, width = x*3, y*3, 1920
        pos = (y*width + x)*3
        gray = sum(image[pos:pos+3])/3
        expected = 5 + 246 * sum((n >> bit) & 1 for n in ids)/count
        require(abs(gray-expected) < 28, f"{case} {stage} at frame {frame}, bit {bit} mismatch "
                f"on {'inset' if overlay else 'base'} for source IDs {ids}, {gray:.0f} vs {expected:.0f}")
    if frame == 0 and not overlay and mode in ("grade", "layers", "maximum"):
        # A dark bar behind the right half of the white title is clear of
        # the inset. A headless Qt run without fonts must not pass silently.
        scale = 3 if mode == "maximum" else 1
        pixels = (3*(y*640*scale + x) for y in range(234*scale, 255*scale)
                  for x in range(322*scale, 349*scale))
        white = sum(min(image[p:p+3]) > 200 for p in pixels)
        require(white > 10*scale*scale, f"{case} {stage} title missing, check the Qt font directory")
    if mode == "layers" and not overlay and frame < round((14000-830)*rate/1000):
        check_pixels(image, frame, case, stage, True)


def benchmark(args, case, binary, output, baseline=None):
    source, mode, rate = case
    duration = 55000 if source == "long" else 14000
    run([binary, "--measure-seeks", args.output / (source+".mp4"), output, mode, str(rate),
         "export", str(duration)])
    data = json.loads((output / "timing.json").read_text())
    samples = {(row["ms"]*rate + 500)//1000: row for row in data}
    require(len(samples) == 13, "Incomplete sample set")
    parts = ("first", "final", "adjusted") if mode == "blur" else ("first", "final")
    names = [f"{row['ms']}-{part}.png" for row in data for part in parts]
    shape = (360, 640) if source == "portrait" else (640, 360)
    if mode == "maximum":
        shape = (1920, 1080)
    size = shape[0]*shape[1]*3

    def pictures(directory):
        pngs = b"".join((directory / name).read_bytes() for name in names)
        pixels = ffmpeg(args, "-threads", "2", "-f", "image2pipe", "-c:v", "png", "-i",
                        "pipe:0", "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1", data=pngs)
        require(len(pixels) == len(names)*size, "Missing captured picture")
        return {n: pixels[i*size:(i+1)*size] for i, n in enumerate(names)}

    captured = pictures(output)
    if baseline:
        previous = pictures(baseline)
        for name in names:
            require(captured[name] == previous[name], f"{case} changed paused pixels in {name}")
    movie = output / "reference.mp4"
    probe = json.loads(run([args.ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries",
                            "stream=width,height,avg_frame_rate", "-of", "json", movie]))["streams"][0]
    require((probe["width"], probe["height"]) == shape and probe["avg_frame_rate"] == f"{rate}/1",
            f"{case} unexpected output stream {probe}")
    expected = ((duration - (223 if mode == "trim" else 0))*rate + 500)//1000
    errors = []
    cmd = [args.ffmpeg, "-v", "error", "-nostdin", "-threads", "2", "-i", movie, "-fps_mode",
           "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"]
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as stream:
        try:
            for frame in range(expected):
                decoded = stream.stdout.read(size)
                require(len(decoded) == size, f"{case} truncated at {frame}")
                check_pixels(decoded, frame, case, "decoded")
                if frame in samples:
                    pos = samples[frame]["ms"]
                    final = captured[f"{pos}-final.png"]
                    first = captured[f"{pos}-first.png"]
                    check_pixels(first, frame, case, "final" if first == final else "first")
                    check_pixels(final, frame, case, "final")
                    error = sum(abs(a-b) for a, b in zip(decoded, final))/size
                    require(error < 5, f"{case} frame {frame} disagrees with export, MAE {error}")
                    errors.append(error)
            require(not stream.stdout.read(1), "Extra export frame")
            require(stream.wait(timeout=20) == 0, "Decoder failed")
        finally:
            if stream.poll() is None:
                stream.kill()

    rows = ["firstUs", "finalUs"] + (["adjustUs"] if mode == "blur" else [])
    values = {key: sorted(row[key]/1000 for row in data) for key in rows}
    return {"frames": expected, "jumps": len(data), "maxMae": round(max(errors), 3),
            "reuse": sum(row["original"] or row.get("spatial", False) for row in data),
            "localFilter": sum(row.get("spatial", False) for row in data),
            "adjustReuse": sum(row.get("adjustOriginal", False) for row in data),
            "firstJumpMs": [round(data[0][k]/1000, 1) for k in rows],
            "medianMs": [round(statistics.median(v), 1) for v in values.values()],
            "p90Ms": [round(v[math.ceil(.90*len(v))-1], 1) for v in values.values()]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--ffmpeg", default="ffmpeg", help="Fixture encoder and independent decoder with libx264")
    parser.add_argument("--ffprobe", default="ffprobe")
    parser.add_argument("--full", action="store_true")
    parser.add_argument("--require-native", action="store_true",
                        help="Require eligible Windows cases to finish via the native frame handoff")
    args = parser.parse_args()
    args.output.mkdir(parents=True)
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    os.environ["QT_FORCE_STDERR_LOGGING"] = "1"
    if sys.platform == "win32":
        os.environ.setdefault("QT_QPA_FONTDIR", str(Path(os.environ["SystemRoot"]) / "Fonts"))

    fixture(args, "main", 2560, 120, 14, 250)
    cases = [("main", "grade", 60), ("main", "blur", 60), ("main", "layers", 60)]
    if args.full:
        fixture(args, "long", 1920, 60, 55, 200)
        fixture(args, "vfr", 1280, 60, 14, 250)
        cases += [("main", "grade", r) for r in (24, 30, 120)]
        cases += [("main", "maximum", 60), ("main", "single", 60),
                  ("main", "trim", 60), ("long", "grade", 60),
                  ("portrait", "rotated", 30), ("vfr", "blur", 30),
                  ("vfr", "trim", 30), ("vfr", "grade", 60)]
    report = {}
    for case in cases:
        name = ".".join(map(str, case))
        previous = None
        if args.baseline:
            previous = args.output / (name + ".before")
            report[name + ".before"] = benchmark(args, case, args.baseline, previous)
            print(name, "before", report[name + ".before"], flush=True)
        row = benchmark(args, case, args.test, args.output / name, previous)
        if args.require_native:
            reusable = case[1] not in ("single", "rotated")
            require(row["reuse"] == (row["jumps"] if reusable else 0), f"{name} unexpected source path")
            if case[1] == "blur":
                require(row["adjustReuse"] == row["jumps"], f"{name} inspector missed the parked samples")
        print(name, row, flush=True)
        report[name] = row
        (args.output / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
