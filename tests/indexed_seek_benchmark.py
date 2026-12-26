"""Check temporary NVIDIA seek pictures and final colours against a decoded edit.

Uses the same tagged, synthetic H.264 source for direct and indexed seeks.
Run with the native Windows build, available NVDEC/NVENC and a fresh directory.
"""

import argparse
import json
import os
from pathlib import Path
import statistics

from cold_seek_benchmark import check_pixels, ffmpeg, fixture, require, run


def verify(args, direct, indexed):
    records = json.loads((indexed / "timing.json").read_text())
    baseline = json.loads((direct / "timing.json").read_text())
    drag = json.loads((indexed / "drag.json").read_text())
    require(len(records) == len(baseline) == 13 and len(drag) == 8, "Incomplete trace")
    queued = []
    for row, control in zip(records, baseline):
        point = row["ms"]
        require(point == control["ms"] and row["spatial"] and row["adjustSpatial"],
                f"Missing native grade at {point}")
        require(row["drafts"] == 1, f"Duplicate or missing draft at {point}")
        for suffix in ("final", "adjusted"):
            name = f"{point}-{suffix}.png"
            require((indexed / name).read_bytes() == (direct / name).read_bytes(),
                    f"Index changed settled pixels at {name}")
        for suffix in ("first", "final"):
            queued.append((point, f"{point}-{suffix}.png"))
    # A short forward step can use the reader's current reference frames.
    cold = [r for r in records if r["accelerated"]]
    require(len(cold) >= 12, f"Only {len(cold)} jumps used the temporary index")
    for row in drag:
        queued.append((row["ms"], f"drag-{row['ms']}.png"))
    queued.append((drag[-1]["ms"], "drag-final.png"))
    pngs = b"".join((indexed / name).read_bytes() for _, name in queued)
    decoded = ffmpeg(args, "-threads", "2", "-f", "image2pipe", "-c:v", "png", "-i", "pipe:0",
                     "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1", data=pngs)
    stride = 640 * 360 * 3
    require(len(decoded) == len(queued)*stride, "Incomplete picture set")
    case = ("main", "spatial", 60)
    for index, (point, name) in enumerate(queued):
        frame = (point*60 + 500)//1000
        check_pixels(decoded[index*stride:(index+1)*stride], frame, case, name)
    # The movie is encoded independently of the index and the live view.
    # Check every frame ID without buffering a whole RGB movie.
    bars = ffmpeg(args, "-threads", "2", "-i", direct / "reference.mp4", "-vf", "crop=iw:36:0:0",
                  "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "-")
    band = 640*36*3
    require(len(bars) == 840*band, "Export length changed")
    for frame in range(840):
        check_pixels(bars[frame*band:(frame+1)*band], frame, case, "decoded")
    require(not list(indexed.rglob("preview.mp4")), "Temporary accelerator was not released")
    return {
        "indexMs": records[0]["indexMs"], "accelerated": len(cold), "captures": len(queued),
        "frames": 840, "dragFrames": len(drag),
        "firstMedianMs": statistics.median(r["firstUs"] for r in cold)/1000,
        "finalMedianMs": statistics.median(r["finalUs"] for r in cold)/1000,
        "dragMedianMs": statistics.median(r["firstUs"] for r in drag)/1000,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--ffprobe", default="ffprobe")
    args = parser.parse_args()
    args.output.mkdir(parents=True)
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    os.environ["QT_FORCE_STDERR_LOGGING"] = "1"
    fixture(args, "main", 2560, 120, 14, 250)
    tagged = args.output / "tagged.mp4"
    ffmpeg(args, "-i", args.output / "main.mp4", "-c:v", "copy", "-bsf:v",
           "h264_metadata=sample_aspect_ratio=1/1:colour_primaries=1:transfer_characteristics=1:"
           "matrix_coefficients=1:video_full_range_flag=0", "-video_track_timescale", "15360", tagged)
    for mode in ("indexed", "export"):
        run([args.test, "--measure-seeks", tagged, args.output / mode, "spatial", "60", mode, "14000"])
    report = verify(args, args.output / "export", args.output / "indexed")
    (args.output / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(report)


if __name__ == "__main__":
    main()
