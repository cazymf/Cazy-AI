"""Coordinate local capture, Blender scene generation and CAI media encoding."""
from pathlib import Path
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import time
import urllib.request
import zipfile

ADDON_URL = ("https://github.com/MMD-Blender/blender_mmd_tools/releases/download/"
             "v4.5.14/mmd_tools-v4.5.14-bl4.2.zip")
ADDON_SHA = "ed3b78184ae9862be0df04e2e147803d011ad067edd8c31029c92fb719e19a6f"


def report(progress, message, **extras):
    print(json.dumps(dict(progress=progress, message=message, **extras)), flush=True)


def install_addon(runtime):
    destination = runtime / "mmd-4.5.14"
    if (destination / "ready").is_file():
        return destination
    report(1, "Downloading MMD Tools 4.5.14 for Blender")
    with tempfile.TemporaryDirectory(dir=runtime) as name:
        tmp = Path(name)
        archive = tmp / "addon.zip"
        with urllib.request.urlopen(ADDON_URL, timeout=45) as response:
            data = response.read(2_000_000)
        if hashlib.sha256(data).hexdigest() != ADDON_SHA:
            raise RuntimeError("MMD Tools download failed checksum verification.")
        archive.write_bytes(data)
        folder = tmp / "install"
        addon = folder / "mmd_tools"
        with zipfile.ZipFile(archive) as package:
            package.extractall(addon)
        with zipfile.ZipFile(next((addon / "wheels").glob("opencc*.whl"))) as wheel:
            wheel.extractall(folder)
        (folder / "ready").write_text(ADDON_SHA)
        try:
            folder.rename(destination)
        except OSError:
            if not (destination / "ready").is_file():
                raise
    return destination


def run_step(root, name, args, estimate=0):
    log = root / (name + ".log")
    with log.open("wb") as stream:
        proc = subprocess.Popen([str(arg) for arg in args], stdout=stream, stderr=stream,
                                stdin=subprocess.DEVNULL,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        try:
            last = 0
            while proc.poll() is None:
                if (root / "cancel").exists() or os.getppid() != PARENT:
                    raise InterruptedError("MMD job cancelled.")
                if name == "Blender" and time.monotonic() - last >= 1:
                    last = time.monotonic()
                    count = sum(1 for _ in (root / "frames").glob("*.png"))
                    if not count:
                        with log.open("rb") as status:
                            status.seek(max(0, log.stat().st_size - 2048))
                            baked = re.findall(rb"bake: frame (\d+) :: (\d+)", status.read())
                        if baked:
                            current, total = map(int, baked[-1])
                            report(34, f"Simulating physics {current} / {total}")
                    else:
                        report(35 + min(54, int(54*count/max(count, estimate or 600))),
                               f"Rendered {count} frames")
                time.sleep(.2)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
    if proc.returncode:
        with log.open("rb") as stream:
            stream.seek(max(0, log.stat().st_size - 3000))
            tail = stream.read().decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"{name} failed. See {log}\n{tail}")


def encode(root, job):
    frames = sorted((root / "frames").glob("*.png"))
    if not frames or any(p.stem != f"{i:06d}" for i, p in enumerate(frames, 1)):
        raise RuntimeError("Missing or out-of-order render frames.")
    metadata = root / "scene.json"
    if metadata.exists():
        expected = json.loads(metadata.read_text(encoding="utf-8")).get("count")
        if expected and len(frames) != expected:
            raise RuntimeError(f"Expected {expected} frames and received {len(frames)}.")
    rate = job["fps"]
    seconds = len(frames) / rate
    alpha = job.get("transparent", False)
    dest = root / ("Performance.mov" if alpha else "Performance.mp4")
    temp = dest.with_stem("Encoding")
    args = [job["ffmpeg"], "-y", "-loglevel", "error", "-framerate", rate, "-start_number", 1,
            "-i", root / "frames" / "%06d.png"]
    sound = job.get("audio") or job.get("reference")
    if sound:
        args += ["-i", sound, "-map", "0:v:0", "-map", "1:a:0?", "-c:a", "aac", "-b:a", "256k"]
    args += ["-t", f"{seconds:.9f}", "-movflags", "+faststart"]
    if alpha:
        run_step(root, "ProRes", args + ["-c:v", "prores_ks", "-profile:v", "4", "-pix_fmt",
                                         "yuva444p10le", "-alpha_bits", "16", "-threads", 6, temp])
    else:
        args += ["-pix_fmt", "yuv420p"]
        try:
            run_step(root, "NVENC", args + ["-c:v", "h264_nvenc", "-preset", "p6", "-rc",
                                             "vbr", "-cq", 15, "-b:v", 0, temp])
        except RuntimeError:
            report(93, "Hardware encoding failed. Trying CPU H.264.")
            run_step(root, "OpenH264", args + ["-c:v", "libopenh264", "-b:v",
                                               max(8_000_000, job["width"]*job["height"]*rate//3), temp])
    run_step(root, "Verify", [job["ffmpeg"], "-v", "error", "-xerror", "-i", temp, "-f", "null", "-"])
    temp.replace(dest)
    return dest, round(seconds*1000)


def prepare_capture_range(root, job):
    import math

    start = float(job.get("reviewStart", 0))
    length = float(job.get("reviewLength", 4))
    if not math.isfinite(start) or not math.isfinite(length) or start < 0 or not .1 <= length <= 20:
        raise ValueError("Choose a valid shot start and a length between 0.1 and 20 seconds.")
    target = root / "Capture Range.mkv"
    report(2, f"Preparing shot from {start:.2f}s for up to {length:.2f}s")
    run_step(root, "ShotRange", [job["ffmpeg"], "-nostdin", "-v", "error", "-ss", f"{start:.6f}",
                                 "-i", job["reference"], "-t", f"{length:.6f}",
                                 "-map", "0:v:0", "-map", "0:a:0?", "-c:v", "ffv1",
                                 "-level", 3, "-threads", 4, "-c:a", "pcm_s16le", target])
    if not target.is_file() or target.stat().st_size < 1024:
        raise ValueError("The selected shot contains no video. Check the start time.")
    return target


def build(request):
    root = request.parent
    job = json.loads(request.read_text(encoding="utf-8"))
    runtime = Path(job["runtime"])
    if job.get("reviewOnly"):
        from mmd_review import review
        review(root, job, report)
        return
    if not Path(job["blender"]).is_file():
        raise ValueError("Choose Blender in 3D Studio first.")
    if not Path(job["model"]).is_file():
        raise ValueError("Choose a local PMX or PMD model.")
    addon = Path(job["addon"]) if job.get("addon") else install_addon(runtime)
    if not (addon / "mmd_tools" / "__init__.py").is_file():
        raise ValueError("Choose the folder containing mmd_tools or clear it for automatic setup.")
    job["addon"] = str(addon)
    if not job.get("motion"):
        reference = job["reference"]
        if job.get("captureRange"):
            reference = str(prepare_capture_range(root, job))
            job["reference"] = reference
            # Keep the output duration tied to the frames actually decoded from the range.
            job["duration"] = 0
        report(4, "Tracking the performance")
        capture = root / "capture.json"
        run_step(root, "Capture", [sys.executable, "-B", root / "capture.py", reference,
                                   runtime / "pose.task", capture, "--full-rate", "--max-poses", 2])
        report(19, "Solving movement and writing VMD")
        job["video"] = reference
        job.setdefault("solo", True)
        job["motion"] = str(root / "Performance.vmd")
        (root / "solve.json").write_text(json.dumps(job), encoding="utf-8")
        run_step(root, "Solve", [sys.executable, "-B", Path(__file__), root / "solve.json", "--solve"])
        stats = json.loads((root / "motion.json").read_text(encoding="utf-8"))
        report(30, f"Captured {stats['samples']} poses. Wrote {stats['bones']} bone tracks, "
                   f"{stats['morphs']} expressions and {stats['contacts']} foot contacts.")
        if stats["gaps"]:
            report(31, f"Review {stats['gaps']} tracking gaps longer than 350 ms in Blender.")
        if job.get("expression"):
            report(32, f"Face detected on {stats['faceSamples']} samples, hands on {stats['handSamples']}.")
        capture_data = json.loads(capture.read_text(encoding="utf-8"))
        source_seconds = capture_data["duration_ms"] / 1000
        expected = max(1, round(source_seconds * capture_data["fps"]))
        coverage = min(100, round(100 * stats["samples"] / expected))
        if coverage < 60:
            report(33, f"Pose coverage {coverage}%. Missing motion may appear held or inaccurate. "
                       "Inspect the Blender scene before final export.")
        if not job.get("duration"):
            job["duration"] = source_seconds
    if not Path(job["motion"]).is_file():
        raise ValueError("Motion file missing.")
    if (root / "cancel").exists():
        raise InterruptedError("MMD job cancelled.")
    config = root / "scene-request.json"
    config.write_text(json.dumps(job), encoding="utf-8")
    report(34, "Building the Blender scene", vmd=job["motion"])
    run_step(root, "Blender", [job["blender"], "--background", "--factory-startup",
                               "--disable-autoexec", "-t", 8, "--python-exit-code", 1,
                               "-P", root / "mmd_scene.py", "--", config],
             round(job["duration"] * job["fps"]))
    scene = root / "scene.blend"
    if not scene.is_file():
        raise RuntimeError("Blender did not save a scene.")
    scene_data = json.loads((root / "scene.json").read_text(encoding="utf-8"))
    if job["physics"] and not scene_data["physicsBaked"]:
        report(90, "The selected model has no usable rigid body simulation.")
    if scene_data["missingTextures"]:
        report(90, "Missing texture references: " + ", ".join(scene_data["missingTextures"][:8]))
    report(91, f"{scene_data['boneCurves']} animated bone channels, "
               f"{scene_data['rigidBodies']} rigid bodies. {scene_data['device']} selected.")
    if not job["frames"]:
        report(100, "Scene ready", scene=str(scene), vmd=job["motion"])
        return
    report(92, "Encoding and checking the video", scene=str(scene))
    video, duration = encode(root, job)
    report(100, "Performance ready", video=str(video), scene=str(scene), vmd=job["motion"],
           durationMs=duration)


PARENT = os.getppid()
if __name__ == "__main__":
    try:
        request = Path(sys.argv[1]).resolve()
        if "--solve" in sys.argv:
            from mmd_motion import convert
            settings = json.loads(request.read_text(encoding="utf-8"))
            summary = convert(request.parent / "capture.json", Path(settings["motion"]), settings)
            (request.parent / "motion.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
        else:
            build(request)
    except Exception as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
