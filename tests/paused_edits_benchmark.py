"""Measure paused scale edits and A/B toggles against actual source and export pixels.

Use a fresh output directory outside the checkout. The fixture encoder requires
libx264. Both editor builds need the --measure-seeks inspect harness.
"""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from cold_seek_benchmark import ffmpeg, require, run


ZOOMS = {"zoom360": (640, 4.), "zoom720": (1280, 2.),
         "scale169": (640, 1.69), "scale101": (640, 1.01)}


def fixture(args):
    path = args.output / "chart.mp4"
    # A stripe pair vanishes if reduced to a single pixel before zoom.
    # The offset white box catches crop errors. Six bits identify source PTS.
    ffmpeg(args, "-filter_complex_threads", "2", "-f", "lavfi", "-i",
           "testsrc2=size=2560x1440:rate=24:duration=2", "-f", "lavfi", "-i",
           "nullsrc=size=2560x128:rate=24:duration=2,geq=lum='if(bitand(X,2),230,20)':cb=128:cr=128",
           "-f", "lavfi", "-i", "nullsrc=size=192x32:rate=24:duration=2,"
           "geq=lum='if(bitand(floor(N/pow(2,floor(X/32))),1),230,20)':cb=128:cr=128",
           "-filter_complex", "[0:v][1:v]overlay=0:656:shortest=1[band];"
           "[band][2:v]overlay=1296:842:shortest=1,drawbox=x=1140:y=585:w=43:h=30:c=white:t=fill,setsar=1",
           "-an", "-c:v", "libx264", "-crf", "13", "-threads", "2", "-preset", "fast", "-pix_fmt", "yuv420p",
           "-colorspace", "bt709", "-color_trc", "bt709", "-color_primaries", "bt709", "-color_range", "tv",
           "-bsf:v", "h264_metadata=colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1:"
           "video_full_range_flag=0", path)
    tags = json.loads(run([args.ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries",
                           "stream=color_range,color_space,color_primaries,color_transfer,sample_aspect_ratio,pix_fmt",
                           "-of", "json", path]))["streams"][0]
    require(tags == {"color_range": "tv", "color_space": "bt709", "color_primaries": "bt709",
                     "color_transfer": "bt709", "sample_aspect_ratio": "1:1", "pix_fmt": "yuv420p"},
            f"Unexpected source colour or format {tags}")
    return path


def frame_id(pixels, width, height, scale):
    w, h = 2*int(width*scale/2), 2*int(height*scale/2)
    x0, y0 = 2*((width-w)//4), 2*((height-h)//4)
    y = y0 + int(858*h/1440)
    pos = [y*width + x0 + int((1312 + 32*i)*w/2560) for i in range(6)]
    return sum((pixels[3*p] > 120) << i for i, p in enumerate(pos))


def decode_movie(args, path, width, height, scale):
    info = json.loads(run([args.ffprobe, "-v", "error", "-show_entries",
                           "stream=width,height,avg_frame_rate", "-select_streams", "v:0",
                           "-of", "json", path]))["streams"][0]
    require((info["width"], info["height"], info["avg_frame_rate"]) == (width, height, "60/1"),
            f"Incorrect stream {path.name}: {info}")
    size = width*height*3
    with subprocess.Popen([args.ffmpeg, "-v", "error", "-nostdin", "-threads", "2", "-i", path,
                           "-fps_mode", "passthrough", "-pix_fmt", "rgb24", "-f", "rawvideo", "pipe:1"],
                          stdout=subprocess.PIPE) as stream:
        try:
            for i in range(120):
                decoded = stream.stdout.read(size)
                require(len(decoded) == size, f"{path.name} truncated at {i}")
                expected = ((2*i+1)*24 - 1)//120
                found = frame_id(decoded, width, height, scale)
                require(found == expected, f"{path.name} frame {i} shows {found}, expected {expected}")
                if i == 63:  # 1050 ms in the inspector trace
                    sample = decoded
            require(not stream.stdout.read(1) and stream.wait(timeout=20) == 0, f"Bad export {path.name}")
        finally:
            if stream.poll() is None:
                stream.kill()
    return sample


def error(actual, expected):
    require(len(actual) == len(expected), "Different picture sizes")
    return round(sum(abs(a-b) for a, b in zip(actual, expected))/len(actual), 3)


def contrast(pixels, width, height):
    start = (height//2)*width*3
    return round(sum((1 if x & 2 else -1)*pixels[start + 3*x] for x in range(width))*2/width, 2)


def inspect(args, source, test, name):
    current = name == "after"
    directory = args.output / name
    run([test, "--measure-seeks", source, directory, "inspect", "60", "export"])
    rows = {row["step"]: row for row in json.loads((directory / "timing.json").read_bytes())}
    for key, row in rows.items():
        final = (directory / f"{key}-final.png").read_bytes()
        if key.endswith("back"):
            require(final == (directory / f"{key[:-4]}-final.png").read_bytes(), f"{key} changed on return")
            if current:
                require(row["cache"] and final == (directory / f"{key}-first.png").read_bytes(),
                        f"{key} needs an exact immediate hit")
        if key not in ZOOMS:
            if current and args.baseline:
                require(final == (args.output / "before" / f"{key}-final.png").read_bytes(),
                        f"Unrelated image changed for {key}")
            continue
        width, scale = ZOOMS[key]
        height = width*9//16
        stage = {}
        for which in ("first", "final"):
            pixels = ffmpeg(args, "-i", directory / f"{key}-{which}.png", "-pix_fmt", "rgb24", "-f", "rawvideo", "-")
            require(len(pixels) == width*height*3 and frame_id(pixels, width, height, scale) == 25,
                    f"{key} wrong paused sample or size at {which}")
            stage[which] = pixels
        stage["mp4"] = decode_movie(args, directory / f"{key}.mp4", width, height, scale)
        row["previewVsMp4"] = error(stage["final"], stage["mp4"])
        if current:
            require(row["previewVsMp4"] < 6, f"{key} incorrect settled preview")
        if width*scale == 2560:
            if current and args.require_native:
                require(stage["first"] == stage["final"] and not row["original"],
                        f"{key} did not use the direct native crop")
            original = ffmpeg(args, "-threads", "2", "-i", source, "-vf",
                              f"select=eq(n\\,25),crop={width}:{height}", "-frames:v", "1",
                              "-pix_fmt", "rgb24", "-f", "rawvideo", "-")
            for part, pixels in stage.items():
                diff = error(pixels, original)
                response = contrast(pixels, width, height)
                row[part] = {"rgbMae": diff, "contrast": response}
                if current:
                    require(diff < 8 and response > 180, f"{key} lost detail in {part}: {row[part]}")
    require((directory / "slow-final.png").read_bytes() != (directory / "flow-final.png").read_bytes(),
            "Interpolation did not change the final sample")
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--require-native", action="store_true")
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--ffprobe", default="ffprobe")
    args = parser.parse_args()
    args.output.mkdir(parents=True)
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    os.environ["QT_FORCE_STDERR_LOGGING"] = "1"
    if sys.platform == "win32":
        os.environ.setdefault("QT_QPA_FONTDIR", str(Path(os.environ["SystemRoot"]) / "Fonts"))
    source = fixture(args)
    report = {}
    if args.baseline:
        report["before"] = inspect(args, source, args.baseline, "before")
    report["after"] = inspect(args, source, args.test, "after")
    (args.output / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print("Verified source markers, settled pixels, A/B toggles and 480 rendered frames per build.")


if __name__ == "__main__":
    main()
