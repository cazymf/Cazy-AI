"""Local Fight Studio job. Only CAI selects programs and the fresh output folder.

The saved document is pure data. It carries no commands, external model paths,
or output locations. Each invocation operates in a private temporary folder.
"""
from __future__ import annotations

from contextlib import contextmanager
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from time import monotonic

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT))
from combat_camera import frame_shots, SHOTS
from combat_solver import default_plan, solve

SIZES = {360: (640, 360), 720: (1280, 720), 1080: (1920, 1080)}
SAMPLES = (4, 8, 16, 32)
SETTINGS = {"view": "director", "stage": "terrace", "height": 720, "samples": 8, "accents": 1.0}
BEAT_KEYS = {"frame", "actor", "move", "response", "side", "power", "adjust",
             "pressure", "stance", "windup", "shot"}


def _save(path, value):
    with path.open("x", encoding="utf-8") as file:
        json.dump(value, file, allow_nan=False, indent=2, ensure_ascii=False)


def emit(phase, **fields):
    print(json.dumps(dict(phase=phase, **fields), allow_nan=False), flush=True)


def _safe_doc(doc):
    if not isinstance(doc, dict) or doc.get("format") != "cazy-fight" or type(doc.get("schema")) is not int or doc["schema"] != 1:
        raise ValueError("Choose a Fight Studio plan in version 1 format.")
    if set(doc) - {"format", "schema", "plan", "settings"}:
        raise ValueError("This plan contains unsupported fields.")
    plan = doc.get("plan")
    if not isinstance(plan, dict) or set(plan) != {"beats", "fps", "frames"}:
        raise ValueError("The plan needs beats, fps and frames.")
    if not isinstance(plan["beats"], list) or len(plan["beats"]) > 181:
        raise ValueError("Check the contact list.")
    for b in plan["beats"]:
        if not isinstance(b, dict) or set(b) - BEAT_KEYS or b.get("shot", "auto") not in SHOTS:
            raise ValueError("Check the move and camera settings in the plan.")
    controls = doc.get("settings", {})
    if not isinstance(controls, dict) or set(controls) - SETTINGS.keys():
        raise ValueError("Unsupported render options.")
    settings = {**SETTINGS, **controls}
    if (settings["view"] not in ("locked", "director")
            or settings["stage"] not in ("terrace", "neutral")
            or type(settings["height"]) is not int or settings["height"] not in SIZES
            or type(settings["samples"]) is not int or settings["samples"] not in SAMPLES
            or type(settings["accents"]) not in (float, int) or not 0. <= settings["accents"] <= 1.5):
        raise ValueError("Check camera, stage, accents and resolution.")
    return plan, settings


def compute(doc):
    plan, options = _safe_doc(doc)
    data = solve(plan)
    locked = options["view"] == "locked"
    framing = frame_shots(plan, data, locked)
    if not locked:
        framing["fixed"] = frame_shots(plan, data, True)["cameras"][0]
    else:
        framing["fixed"] = framing["cameras"][0]
    data["framing"] = framing
    return data


def _program(request, key):
    path = Path(request.get(key) or "")
    if not path.is_absolute() or not path.is_file():
        raise RuntimeError(f"Could not find {key}. Check the local installation.")
    return path.resolve()


@contextmanager
def _parent_alive():
    """A close or crash must not leave a headless background renderer behind."""
    parent = os.getppid()
    if sys.platform != "win32":
        yield lambda: os.getppid() == parent
        return
    import ctypes as c
    from ctypes import wintypes as wt
    kernel = c.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.argtypes = (wt.DWORD, wt.BOOL, wt.DWORD)
    kernel.OpenProcess.restype = wt.HANDLE
    kernel.WaitForSingleObject.argtypes = (wt.HANDLE, wt.DWORD)
    kernel.WaitForSingleObject.restype = wt.DWORD
    kernel.CloseHandle.argtypes = (wt.HANDLE,)
    handle = kernel.OpenProcess(0x00100000, False, parent)
    if not handle:
        raise RuntimeError("Cannot monitor CAI while rendering. Restart the editor and try again.")
    try:
        yield lambda: kernel.WaitForSingleObject(handle, 0) == 258
    finally:
        kernel.CloseHandle(handle)


def _run(command, label, dest, work, alive, total=0, capture=False):
    """Count completed PNGs. Polling uses the worker process, never the UI."""
    log = dest/(label+".log")
    program = [str(s) for s in command]
    env = {**os.environ, "PYTHONUTF8":"1", "TEMP":str(work), "TMP":str(work)}
    for key in ("PYTHONHOME", "PYTHONPATH", "BLENDER_SYSTEM_SCRIPTS", "BLENDER_USER_EXTENSIONS"):
        env.pop(key, None)
    for key in ("BLENDER_USER_SCRIPTS", "BLENDER_USER_CONFIG", "BLENDER_USER_DATAFILES"):
        env[key] = str(work/key.lower())
    last_count = 0

    def check():
        if not alive() or (work/"cancel").exists():
            raise InterruptedError("Cancelled. No new movie was published.")

    check()
    with log.open("xb") as stream:
        proc = subprocess.Popen(program, cwd=work, stdin=subprocess.DEVNULL, stdout=stream,
                                stderr=stream, env=env, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        try:
            while True:
                try:
                    proc.wait(timeout=.16)
                    break
                except subprocess.TimeoutExpired:
                    check()
                    if total:
                        count = last_count
                        while count < total and (work/"frames"/f"Fight_{count+1:04d}.png").is_file():
                            count += 1
                        if count != last_count:
                            last_count = count
                            emit("drawing", done=count, count=total)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
    check()
    if proc.returncode:
        with log.open("rb") as stream:
            stream.seek(max(0, log.stat().st_size-1536))
            lines = [line for line in stream.read().decode("utf-8", errors="replace").splitlines()
                     if line and not line.startswith(("Blender quit", "Blender 5.", "Blender 4."))]
        detail = " ".join(lines[-3:])[-640:]
        raise RuntimeError(f"{label} failed. {detail} See {log.name}.")
    if capture:
        if log.stat().st_size > 8*1024*1024:
            raise RuntimeError(f"Unexpected {label} audit data.")
        return log.read_text(encoding="utf-8")


def _movie(ffmpeg, probe, dest, work, alive, fps, size, count):
    frames = work/"frames"
    files = sorted(f.name for f in frames.glob("*.png"))
    if files != [f"Fight_{i:04d}.png" for i in range(1, count+1)]:
        raise RuntimeError("The image sequence is incomplete. Check the Blender log and available disk space.")
    base = [ffmpeg, "-nostdin", "-hide_banner", "-v", "error", "-n", "-framerate", fps,
            "-start_number", 1, "-i", frames/"Fight_%04d.png", "-an", "-frames:v", count,
            # Convert display-referred RGB code values to limited 709 YUV.
            # An inherited PNG sRGB tag can override the MP4 'colr' box
            # despite explicit encoder flags. Normalize the filter output.
            "-vf", "scale=in_range=pc:out_range=tv:out_color_matrix=bt709,format=yuv420p,"
            "setparams=colorspace=bt709:range=tv:color_trc=bt709:color_primaries=bt709",
            "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
            "-color_range", "tv", "-g", 2*fps, "-movflags", "+faststart",
            "-bsf:v", "h264_metadata=colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1:video_full_range_flag=0"]
    partial = work/"GPU.mp4"
    encoder = "h264_nvenc"
    emit("encode", encoder=encoder)
    try:
        _run(base+["-c:v", encoder, "-preset", "p6", "-profile:v", "high",
                   "-tune", "hq", "-rc", "vbr", "-b:v", 0, "-cq", 15, partial],
             "NVENC", dest, work, alive)
    except RuntimeError:
        partial = work/"CPU.mp4"
        encoder = "libopenh264"
        emit("encode", encoder=encoder, fallback=True)
        _run(base+["-c:v", encoder, "-b:v", max(6_000_000, size[0]*size[1]*fps//3), "-threads", 4, partial],
             "OpenH264", dest, work, alive)
    emit("checking")
    # Decode every picture, then validate the presentation clock, delivered
    # pixel format, matrix, dimensions and frame count independently.
    _run([ffmpeg, "-nostdin", "-v", "error", "-xerror", "-i", partial, "-f", "null", "-"],
         "Decode", dest, work, alive)
    data = json.loads(_run([probe, "-v", "error", "-select_streams", "v:0",
        "-show_entries", "frame=best_effort_timestamp_time:stream=codec_name,width,height,pix_fmt,color_space,"
        "color_transfer,color_primaries,color_range,avg_frame_rate,duration", "-of", "json", partial],
        "Audit", dest, work, alive, capture=True))
    meta = data["streams"][0]
    times = [float(p["best_effort_timestamp_time"]) for p in data["frames"]]
    error = max((abs(v-i/fps) for i,v in enumerate(times)), default=0.)
    if not (len(times) == count and error < .0001 and (meta["width"],meta["height"]) == size
            and meta["codec_name"] == "h264" and meta["pix_fmt"] == "yuv420p"
            and meta["avg_frame_rate"] == f"{fps}/1" and meta.get("color_range") == "tv"
            and all(meta.get(c) == "bt709" for c in ("color_space", "color_transfer", "color_primaries"))
            and abs(float(meta["duration"])-count/fps) < .0001):
        raise RuntimeError("The decoded movie failed its timing, size or color check. See Audit.log.")
    return partial, dict(encoder=encoder, frames=count, stream=meta, max_clock_error_ms=round(error*1000,5))


def build(request, scratch):
    """Publish only inside a newly allocated attempt. Sources are read only."""
    mode = request.get("mode")
    doc = request["document"]
    plan, settings = _safe_doc(doc)
    if mode not in ("preview", "scene", "render"):
        raise ValueError("Unknown action.")
    if (scratch/"cancel").exists():
        raise InterruptedError("Cancelled before pose solving.")
    start = monotonic()
    emit("solving")
    data = compute(doc)
    if mode == "preview":
        # The preview is consumed only after a successful worker exit.
        _save(scratch/"preview.json", data)
        emit("preview", count=len(data["frames"]))
        return

    dest = Path(request["destination"])
    if not dest.is_absolute() or not dest.is_dir() or any(dest.iterdir()):
        raise ValueError("Each render needs a new empty folder.")
    blender = _program(request, "blender")
    if mode == "render":
        ffmpeg, probe = _program(request, "ffmpeg"), _program(request, "ffprobe")
    count, fps = plan["frames"], plan["fps"]
    width, height = SIZES[settings["height"]]
    # Frame files and the movie share a volume. Reserve room for scene data
    # and uncompressed RGB plus overhead so even noisy pictures can complete.
    required = 128*1024**2 + (width*height*count*4 if mode == "render" else 0)
    if shutil.disk_usage(dest).free < required:
        raise RuntimeError(f"Allow {required/1024**3:.2f} GB of free space for the render or try a smaller picture.")
    models = request.get("models", ["", ""])
    if (not isinstance(models, list) or len(models) != 2 or not all(isinstance(p, str) for p in models)):
        raise ValueError("Choose a local MMD character or the original actor for each slot.")
    performance = request.get("performance", False)
    if type(performance) is not bool:
        raise ValueError("Only an explicit local choice may enable rig performance.")
    addon = request.get("addon", "")
    if any(models) and (not isinstance(addon, str) or not Path(addon).is_absolute()):
        raise ValueError("Install CAI MMD Tools before selecting an imported character.")
    _save(dest/"Fight.cazyfight", doc)
    summary = data["report"].copy()
    framing = data.pop("framing")
    summary["camera"] = {k: v for k, v in framing.items() if k not in ("cameras", "fixed")}
    emit("building", count=count)
    with _parent_alive() as alive, tempfile.TemporaryDirectory(prefix=".work-", dir=dest) as folder:
        work = Path(folder)
        (work/"frames").mkdir()
        # The cancel sentinel lives in the user's private editor workspace.
        # Test it in every step, even if our movie scratch folder is elsewhere.
        connected = lambda: alive() and not (scratch/"cancel").exists()
        _save(work/"scene.json", dict(document=doc, solution=data, render=mode=="render",
                                      models=models, addon=addon, performance=performance))
        target = work/"scene.json"
        _run([blender, "--background", "--factory-startup", "--disable-autoexec", "--threads", 6,
              "--python-exit-code", 1, "--python", ROOT/"combat_scene.py", "--", target],
             "Blender", dest, work, connected, count if mode == "render" else 0)
        scene = dest/"Fight.blend"
        result = json.loads((work/"stage.json").read_text(encoding="utf-8"))
        if (not scene.is_file() or scene.stat().st_size < 1024 or result.get("frames") != count
                or result.get("fps") != fps or len(result.get("actors",[])) != 2):
            raise RuntimeError("The saved scene failed the actor, duration or frame-rate check.")
        summary["stage"] = result
        fields = dict(scene=str(scene), directory=str(dest))
        if mode == "render":
            movie, audit = _movie(ffmpeg, probe, dest, work, connected, fps, (width,height), count)
            summary["delivery"] = audit
            video = dest/"Fight.mp4"
            fields.update(video=str(video), durationMs=round(count*1000/fps))
        summary["seconds"] = round(monotonic()-start, 3)
        _save(dest/"Report.json", summary)
        if not connected():
            raise InterruptedError("Cancelled before saving the movie.")
        if mode == "render":
            if video.exists():
                raise FileExistsError("A newer movie occupies the destination.")
            movie.rename(video)
    emit("ready", seconds=summary["seconds"], **fields)


def main():
    packet = sys.stdin.buffer.read(256*1024+1)
    if len(packet) > 256*1024:
        raise ValueError("The request is too large.")
    request = json.loads(packet.decode("utf-8"))
    if not isinstance(request, dict):
        raise ValueError("Provide a Fight Studio request.")
    if request.get("mode") == "examples":
        emit("examples", plans={k:default_plan(k) for k in ("hands", "sword", "rush")})
    else:
        build(request, Path.cwd())


if __name__ == "__main__":
    try:
        main()
    except InterruptedError as exc:
        emit("cancelled", message=str(exc))
        sys.exit(2)
    except Exception as exc:
        emit("error", message=str(exc) or type(exc).__name__)
        sys.exit(1)
