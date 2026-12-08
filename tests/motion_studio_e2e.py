"""Opt-in Windows integration test using a locally downloaded, licensed reference."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import sys
import time

import cv2
import numpy as np


REPO = Path(__file__).resolve().parent.parent


def run(*args):
    started = time.perf_counter()
    subprocess.run([str(arg) for arg in args], check=True)
    return time.perf_counter() - started


def glb_animation(path):
    raw = path.read_bytes()
    _, _, total, json_size, kind = struct.unpack_from("<4sIII4s", raw)
    assert total == len(raw) and kind == b"JSON"
    data = json.loads(raw[20:20 + json_size])
    binary = memoryview(raw)[28 + json_size:]
    assert len(data["skins"]) == 2
    assert len(data["animations"]) == 1, "All actors must share one exported animation"
    animation = data["animations"][0]

    def samples(accessor_id):
        accessor = data["accessors"][accessor_id]
        view = data["bufferViews"][accessor["bufferView"]]
        count = {"VEC3": 3, "VEC4": 4}[accessor["type"]]
        assert accessor["componentType"] == 5126
        return np.ndarray((accessor["count"], count), dtype="<f4", buffer=binary,
                          offset=view.get("byteOffset", 0) + accessor.get("byteOffset", 0),
                          strides=(view.get("byteStride", count * 4), 4))

    def changes(channel):
        values = samples(animation["samplers"][channel["sampler"]]["output"])
        return (np.ptp(values, axis=0) > .025).any()

    for skin in data["skins"]:
        moving = [ch for ch in animation["channels"]
                  if ch["target"]["path"] == "rotation" and ch["target"]["node"] in skin["joints"] and changes(ch)]
        assert len(moving) >= 8, "Expected observed motion to animate both arms and both legs"
    moving_roots = [ch for ch in animation["channels"] if ch["target"]["path"] == "translation"
                    and data["nodes"][ch["target"]["node"]].get("name", "").startswith("Performer ")
                    and changes(ch)]
    assert len(moving_roots) == 2
    return len(animation["channels"])


def main(args):
    folder = args.output.resolve()
    folder.mkdir(parents=True, exist_ok=False)
    capture = folder / "capture.json"
    tools = REPO / "tools" / "motion-studio"
    capture_time = run(sys.executable, tools / "capture.py", args.video.resolve(), args.weights.resolve(), capture)
    data = json.loads(capture.read_text(encoding="utf-8"))
    assert data["max_simultaneous"] >= 2
    for track in data["tracks"]:
        track["samples"] = [dict(sample, ms=sample["ms"] - 4000) for sample in track["samples"]
                            if 4000 <= sample["ms"] < 9000]
    pair = sorted(data["tracks"], key=lambda track: len(track["samples"]), reverse=True)[:2]
    assert len(pair) == 2 and all(len(track["samples"]) >= 50 for track in pair)
    for track in pair:
        assert (folder / f'track-{track["id"]}.jpg').is_file()
    overlap = set(s["ms"] for s in pair[0]["samples"]) & set(s["ms"] for s in pair[1]["samples"])
    assert len(overlap) >= 48
    sides = [[(s["image"][23][0] + s["image"][24][0]) / 2 for s in t["samples"]] for t in pair]
    assert min(max(sides[0]), max(sides[1])) < max(min(sides[0]), min(sides[1])), "IDs crossed sides in fixture"
    data.update(duration_ms=5000, tracks=pair)
    capture.write_text(json.dumps(data), encoding="utf-8")
    run(args.blender, "--background", "--factory-startup", "--python-exit-code", 1,
        "--python", REPO / "tests" / "motion_studio_fixture.py", "--", folder)
    job = folder / "job.json"
    job.write_text(json.dumps({"capture": str(capture), "output": str(folder), "fbx": True,
                               "assignments": [{"tracks": [track["id"]], "model": str(folder / name)}
                                               for track, name in zip(pair, ("Coral.glb", "Cobalt.glb"))]}),
                   encoding="utf-8")
    generation_time = run(args.blender, "--background", "--factory-startup", "--disable-autoexec", "--python-exit-code", 1,
                          "--python", tools / "retarget.py", "--", job)
    scene = folder / "Scene.glb"
    channel_count = glb_animation(scene)
    assert (folder / "Scene.blend").stat().st_size > 0
    assert (folder / "Scene.fbx").read_bytes().startswith(b"Kaydara FBX Binary")
    run(args.blender, "--background", "--factory-startup", "--python-exit-code", 1,
        "--python", REPO / "tests" / "motion_studio_fixture.py", "--", folder / "Scene.fbx", "--verify-fbx")
    for number in (12, 75, 130):
        rgba = cv2.imread(str(folder / "frames" / f"frame-{number:04}.png"), cv2.IMREAD_UNCHANGED)
        assert rgba is not None and rgba.shape[2] == 4 and rgba[:, :, 3].min() == 0 and rgba[:, :, 3].max() == 255
    overlay = folder / "Scene.mov"
    encode_time = run(args.ffmpeg, "-v", "error", "-framerate", 30, "-i", folder / "frames" / "frame-%04d.png",
                      "-an", "-c:v", "qtrle", "-pix_fmt", "argb", overlay)
    composite = folder / "composite.mp4"
    run(args.cai, "--motion-studio-test", scene, overlay, composite)
    decoded = cv2.VideoCapture(str(composite))
    decoded.set(cv2.CAP_PROP_POS_MSEC, 900)
    ok, frame = decoded.read()
    assert ok and frame is not None, "CAI composite could not be decoded"
    blue, green, red = np.moveaxis(frame.astype(int), -1, 0)
    assert (blue > red + 85).sum() > 10000, "Background did not show through transparent render"
    assert (red > blue + 22).sum() > 40, "Coral character did not appear above background"
    print(f"Usable tracks {[(t['id'], len(t['samples'])) for t in pair]}, {len(overlap)} shared samples. "
          f"{channel_count} animation channels. CPU capture {capture_time:.2f} s, "
          f"Blender {generation_time:.2f} s, alpha encode {encode_time:.2f} s.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("video", "weights", "blender", "ffmpeg", "cai", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    main(parser.parse_args())
