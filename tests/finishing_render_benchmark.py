"""Check the finishing-presets CTest outputs through a second local decoder."""

import argparse
from array import array
import json
import math
from pathlib import Path
import statistics
import sys

from cold_seek_benchmark import ffmpeg, require, run


def examine(args, name, fps, grey_count):
    path = args.output / name
    stream = json.loads(run([args.ffprobe, "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=width,height,avg_frame_rate,color_space,color_range,color_transfer,color_primaries",
        "-of", "json", path]))["streams"][0]
    require((stream["width"], stream["height"], stream["avg_frame_rate"]) == (320, 180, f"{fps}/1"),
            f"Unexpected canvas or frame rate in {name}: {stream}")
    require((stream.get("color_space"), stream.get("color_transfer"),
             stream.get("color_primaries"), stream.get("color_range"))
            == ("bt709", "bt709", "bt709", "tv"), f"Expected a limited Rec.709 delivery in {name}")
    # The decoder can infer this from H.264 even if the MP4 lacks its own signal.
    require(path.read_bytes().count(bytes.fromhex("00000013 636f6c72 6e636c78 0001 0001 0001 00")) == 1,
            f"Missing limited Rec.709 MP4 colr box in {name}")
    # The title is in the middle, so inspect a patch clear of it and the
    # moving edges. A misplaced cut or an extra graded clip must fail.
    pixels = ffmpeg(args, "-threads", "2", "-i", path, "-an", "-vf", "crop=40:20:70:122",
                    "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1")
    stride = 40 * 20 * 3
    count = 5 * fps // 2
    require(len(pixels) == count * stride, f"Wrong decoded count in {name}")
    colors = []
    for i in range(count):
        region = pixels[i*stride:(i+1)*stride]
        rgb = tuple(statistics.mean(region[channel::3]) for channel in range(3))
        if i < grey_count:
            require(max(rgb) - min(rgb) < 10 and 80 < rgb[0] < 100, f"{name} frame {i} lacks the selected grade")
        else:
            require(rgb[0] > 220 and max(rgb[1:]) < 16, f"{name} frame {i} was unexpectedly graded")
        colors.append(rgb)
    def mean_rgb(portion):
        return [round(statistics.mean(c), 2) for c in zip(*portion)]
    print(name, count, "pictures.", grey_count, "selected", mean_rgb(colors[:grey_count]),
          count - grey_count, "unchanged", mean_rgb(colors[grey_count:]))

    pcm = array("f", ffmpeg(args, "-threads", "2", "-i", path, "-vn", "-ac", "1",
                            "-ar", "48000", "-f", "f32le", "pipe:1"))
    if sys.byteorder != "little":
        pcm.byteswap()
    require(len(pcm) >= 120000, f"Missing audio in {name}")
    # Compare the inner 48 windows including the automation on clip two.
    return [math.sqrt(statistics.mean(v*v for v in pcm[i:i+2400])) for i in range(2400, 117600, 2400)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--ffprobe", default="ffprobe")
    args = parser.parse_args()
    baseline = examine(args, "before.mp4", 24, 0)
    edited = examine(args, "after.mp4", 60, 105)
    require(min(baseline) > .025, "Missing control tone")
    ratios = [b/a for a, b in zip(baseline, edited)]
    require(.22 < min(ratios) <= max(ratios) < .28, "Incorrect fader product or displaced audio envelope")
    print(len(ratios), "RMS ratios, minimum, median, maximum",
          *(round(v, 5) for v in (min(ratios), statistics.median(ratios), max(ratios))))


if __name__ == "__main__":
    main()
