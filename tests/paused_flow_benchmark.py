"""Compare paused optical flow with a full-cadence editor and real decoded movies.

Both editor builds must include the --measure-seeks flow harness. Use a new
output directory and a fixture FFmpeg with libx264, independent from CAI's.
"""

import argparse
import json
import os
from pathlib import Path
import statistics
import sys

from cold_seek_benchmark import ffmpeg, fixture, require, run
from paused_edits_benchmark import error, fixture as chart


CASES = (
    ("chart", 60, "half", 2000),
    ("main", 60, "slow", 14000),
    ("chart", 24, "slow", 2000),
    ("chart", 30, "fast", 2000),
    ("main", 120, "half", 14000),
    ("main", 60, "ramp", 14000),
    ("chart", 24, "ramp", 2000),
    ("chart", 60, "trimmed", 2000),
    ("main", 30, "trimmed", 14000),
    ("main", 120, "phase", 14000),
    ("chart", 60, "phase", 2000),
    ("vfr", 30, "variable", 14000),
    ("vfr", 60, "variable", 14000),
    ("cut", 60, "cut", 2000),
    ("main", 60, "shutter", 14000),
    ("vfr", 30, "sparse", 14000),
    ("vfr", 60, "sparse", 14000),
    ("vfr", 60, "late", 14000),
    ("vfr", 120, "late", 14000),
)
STRIDE = 192 * 108 * 3


def prepare(args):
    chart(args)
    fixture(args, "main", 2560, 120, 14, 250)
    fixture(args, "vfr", 1280, 60, 14, 250)
    ffmpeg(args, "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=24:duration=2",
           "-vf", "negate=enable='gte(t,1)',drawbox=x=0:y=0:w=200:h=200:c=black:t=fill,"
           "drawbox=x=0:y=0:w=200:h=200:c=white:t=fill:enable='gte(t,1)'",
           "-an", "-c:v", "libx264", "-threads", "2", "-crf", "15", "-pix_fmt", "yuv420p",
           args.output / "cut.mp4")


def capture(args, case, label, binary):
    source, fps, action, length = case
    folder = args.output / ("-".join(map(str, case)) + "-" + label)
    run([binary, "--measure-seeks", args.output / f"{source}.mp4", folder,
         "flow", str(fps), action, str(length)])


def decode(args, folder, fps, count):
    path = folder / "flow.mp4"
    info = json.loads(run([args.ffprobe, "-v", "error", "-select_streams", "v:0",
                           "-show_entries", "stream=width,height,avg_frame_rate",
                           "-of", "json", path]))["streams"][0]
    require((info["width"], info["height"], info["avg_frame_rate"]) == (192, 108, f"{fps}/1"),
            f"Incorrect stream {path}: {info}")
    frames = ffmpeg(args, "-threads", "2", "-i", path, "-fps_mode", "passthrough",
                    "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1")
    require(len(frames) == count * STRIDE, f"Wrong frame count in {path}")
    return frames


def preview(args, folder, indices, stage):
    images = b"".join((folder / f"{i}-{stage}.png").read_bytes() for i in indices)
    pixels = ffmpeg(args, "-threads", "2", "-f", "image2pipe", "-c:v", "png", "-i", "pipe:0",
                    "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1", data=images)
    require(len(pixels) == len(indices) * STRIDE, f"Incomplete {stage} sequence in {folder}")
    return pixels


def compare(args, case):
    _, fps, action, _ = case
    name = "-".join(map(str, case))
    folders = [args.output / f"{name}-{side}" for side in ("control", "optimized")]
    traces = [json.loads((d / "timing.json").read_bytes()) for d in folders]
    indices = [row["frame"] for row in traces[0]]
    require(indices == [row["frame"] for row in traces[1]], f"Different positions in {name}")
    expected = 11 + {"cut": 4, "late": 2, "slow": 2}.get(action, 0)
    require(len(indices) == expected and sorted(set(indices)) == indices,
            f"Missing measurements in {name}")
    require(indices[:3] == list(range(indices[0], indices[0] + 3)) and
            indices[-3:] == list(range(indices[-1] - 2, indices[-1] + 1)),
            f"Missing edge frames in {name}")
    count = indices[-1] + 1
    a, b = [decode(args, folder, fps, count) for folder in folders]
    require(a == b, f"Different delivered pixels in {name}")
    repairs = []
    for stage in ("first", "final"):
        old, new = [preview(args, folder, indices, stage) for folder in folders]
        if old != new:
            mismatches = [i for n, i in enumerate(indices)
                          if old[n*STRIDE:(n+1)*STRIDE] != new[n*STRIDE:(n+1)*STRIDE]]
            # The original .10x path lost its held predictor at the
            # midpoint of this sparse trim and one near-end sample.
            # Permit only strictly closer settled pictures there, never
            # a different first picture, changed timing or changed movie.
            require(stage == "final" and action == "late" and set(mismatches) <= {count // 2, count - 3},
                    f"{name} {stage} changed at {mismatches}")
            for i in mismatches:
                n = indices.index(i)
                reference = b[i*STRIDE:(i+1)*STRIDE]
                prior = error(old[n*STRIDE:(n+1)*STRIDE], reference)
                after = error(new[n*STRIDE:(n+1)*STRIDE], reference)
                require(after < prior and (i != count // 2 or prior > 4.),
                        f"Unexpected hold change in {name} at {i}: {prior} to {after}")
                repairs.append(i)
    # Encoding is lossy. Report the settled-to-delivery distance separately.
    mae = {i: error(new[n*STRIDE:(n+1)*STRIDE], b[i*STRIDE:(i+1)*STRIDE])
           for n, i in enumerate(indices)}
    if action == "late":
        require(max(mae.values()) < 2., f"Lost held predictor in {name}: {mae}")
    if action == "cut":
        # The top left patch inverts from black to white at 1 s, before
        # applying half speed. Nearest-neighbour cuts switch within half
        # a source-frame interval. Neither output should blend this patch.
        offset = 3 * (192 * 20 + 20)
        cut = [b[i * STRIDE + offset] for i in range(count)]
        require(max(cut[:2*fps - 2]) < 24 and min(cut[2*fps:]) > 230
                and all(v < 24 or v > 230 for v in cut), f"Blended cut in {name}")
        for n, i in enumerate(indices):
            require(abs(new[n*STRIDE + offset] - cut[i]) < 24, f"Wrong cut side at {i}")
    times = [{kind: [row[kind] for row in trace] for kind in ("firstUs", "finalUs")} for trace in traces]
    return {"case": name, "fps": fps, "action": action, "indices": indices, "frames": count,
            "deliveryRgbMae": mae, "repairs": repairs,
            "control": times[0], "optimized": times[1]}


def summarize(rows):
    # Only full half-second prerolls are eligible. The temporal shutter
    # always consumes the original cadence.
    use = [row for row in rows if row["action"] != "shutter"]
    frames = sum(r["frames"] for r in rows)
    positions = sum(len(r["indices"]) for r in rows)
    repairs = sum(len(r["repairs"]) for r in rows)
    print(f"Matched {positions} first pictures, {positions - repairs} settled pictures and "
          f"{frames} movie frames per build. Repaired {repairs} sparse holds.")
    for label in ("control", "optimized"):
        for kind in ("firstUs", "finalUs"):
            times = [t / 1000 for row in use for i, t in zip(row["indices"], row[label][kind])
                     if i - row["indices"][0] >= row["fps"] // 2]
            print(f"{label} {kind[:-2]} median {statistics.median(times):.2f} ms on {len(times)} target seeks")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--ffprobe", default="ffprobe")
    args = parser.parse_args()
    require(not args.test.samefile(args.baseline), "Use two distinct builds")
    args.output.mkdir(parents=True)
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    os.environ["QT_FORCE_STDERR_LOGGING"] = "1"
    if sys.platform == "win32":
        os.environ.setdefault("QT_QPA_FONTDIR", str(Path(os.environ["SystemRoot"]) / "Fonts"))
    prepare(args)
    rows = []
    for i, case in enumerate(CASES):
        pair = [("control", args.baseline), ("optimized", args.test)]
        if i % 2:
            pair.reverse()
        for label, binary in pair:
            capture(args, case, label, binary)
        rows.append(compare(args, case))
        (args.output / "results.json").write_text(json.dumps(rows, indent=2), encoding="utf-8")
        print(f"Verified {rows[-1]['case']}", flush=True)
    summarize(rows)


if __name__ == "__main__":
    main()
