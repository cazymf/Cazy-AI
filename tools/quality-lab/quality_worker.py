"""Local JSON-lines bridge for the pinned Cazy Studio Quality Lab renderer."""
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time

import engine
import install_ai_addons
import quality_engine as quality
from quality_compat import normalize_motion, prepare_destination, protect_temporal_exports, require_sdr_input


def emit(event, **data):
    print(json.dumps({"event": event, **data}, ensure_ascii=True), flush=True)


def cancellation(event):
    for line in sys.stdin:
        if line.strip() == "cancel":
            event.set()
            return


def publish(source, target, cancelled):
    target = Path(target)
    if cancelled.is_set():
        raise RuntimeError("Quality Lab render cancelled.")
    # An empty destination directory may disappear during a long render.
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(prefix=".cazy-quality-", suffix=".mp4",
                                     dir=target.parent, delete=False) as stage:
        staged = Path(stage.name)
        try:
            with Path(source).open("rb") as frames:
                while block := frames.read(4 * 1024 * 1024):
                    if cancelled.is_set():
                        raise RuntimeError("Quality Lab render cancelled.")
                    stage.write(block)
            stage.close()
            if cancelled.is_set():
                raise RuntimeError("Quality Lab render cancelled.")
            os.replace(staged, target)
        finally:
            stage.close()
            staged.unlink(missing_ok=True)


def timeline_presets(fps):
    """Return the pinned engine's defaults without opening or rendering any media."""
    if type(fps) is not int or not 1 <= fps <= 240:
        raise ValueError("A timeline preset requires a project frame rate between 1 and 240.")
    info = engine.MediaInfo(fps=fps)
    return {name: quality.encode_settings(quality.suggested_settings(info, name))
            for name in quality.PRESETS}


def main():
    request = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    if request.get("mode") == "timelinePresets":
        # The pinned preset policy reads only the project's output rate.
        # Do not probe a source file or build a throwaway edited master.
        fps = request.get("fps")
        emit("timelinePresets", fps=fps, defaults=timeline_presets(fps))
        return
    ffmpeg = request["ffmpeg"]
    ffprobe = request["ffprobe"]
    engine.get_ffmpeg = lambda: ffmpeg
    engine.get_ffprobe = lambda: ffprobe
    root = Path(request["primary"])
    scratch = Path(request["scratch"])
    tempfile.tempdir = str(scratch)
    studio_state = Path(request["privateState"])
    os.environ["LOCALAPPDATA"] = str(studio_state)
    mode = request["mode"]
    legacy = request.get("legacyFFmpeg")
    available = install_ai_addons.verified_media_tool(legacy)
    if legacy and not available and mode not in ("preflight", "setup"):
        raise RuntimeError("FFmpeg 7.1 verification failed. Open Advanced → Media tools to repair it.")
    if available:
        cached_legacy = Path(legacy)
        quality._legacy_ffmpeg_cache_path = lambda: cached_legacy
    # Studio's original NVENC fallback downloads a wheel automatically.
    # In CAI, only a separately confirmed setup action may fetch a binary.
    def local_media_only(status=None, cancel=None):
        if available:
            return str(cached_legacy)
        raise RuntimeError("Install the optional compatible FFmpeg from Advanced → Media tools.")

    quality._ensure_legacy_ffmpeg = local_media_only
    values = request.get("settings", {})
    if mode == "preflight":
        addons = quality.local_addons(root)
        media = "verified" if available else ("verification failed" if legacy else "optional, not installed")
        report = ["FFmpeg 7.1: " + media]
        report.extend(f"{name}: {'available' if addons.get(name) else 'setup required'}" for name in ("RIFE", "Real-ESRGAN"))
        model = values.get("restoration_model", "Off")
        if model != "Off":
            setup = quality.creative_vsr_preflight(model, values.get("restoration_repo", ""),
                values.get("restoration_weights", ""), values.get("restoration_python", ""))
            report.append(model + ": " + setup["message"])
        emit("preflight", text="\n".join(report))
        return
    cancelled = threading.Event()
    threading.Thread(target=cancellation, args=(cancelled,), daemon=True).start()
    if mode == "setup":
        selection = request.get("output")
        if selection == "FFmpeg":
            if request.get("mediaApproved") is not True:
                raise ValueError("Confirm the media tools installation before downloading.")
            if available:
                emit("preflight", text=f"FFmpeg 7.1 is already verified at {cached_legacy}")
                return
            result = install_ai_addons.install_media_tools(
                request["mediaRoot"], request["mediaLicense"], cancelled,
                status=lambda text: emit("status", text=text),
                progress=lambda pct: emit("progress", percent=pct, text="Installing FFmpeg 7.1"))
            emit("preflight", text=result)
            return
        tools = ("RIFE", "RealESRGAN") if selection == "Both" else (selection,)
        for index, tool in enumerate(tools):
            install_ai_addons.install_addon(root, tool, cancelled,
                status=lambda text: emit("status", text=text),
                progress=lambda pct: emit("progress", percent=(index * 100 + pct) / len(tools), text="Installing " + tool))
        emit("preflight", text="AI addon installation completed. Use Check AI setup to verify availability.")
        return
    source = Path(request["source"]).resolve(strict=True)
    info = engine.probe(str(source))
    if info.kind != "video" or info.width <= 0 or info.height <= 0:
        raise ValueError("Quality Lab needs a readable video source.")
    contract = request.get("timelineMaster") or {}
    if contract:
        expected = Path(contract["path"]).resolve(strict=True)
        if source != expected or source.stat().st_size != contract["bytes"]:
            raise ValueError("Edited timeline master changed; refusing original footage or stale input.")
        if (info.width, info.height) != (contract["width"], contract["height"]):
            raise ValueError("Edited timeline master does not match the project canvas.")
        if abs(info.duration - contract["durationMs"] / 1000) > max(.25, 3 / max(1, info.fps)):
            raise ValueError("Edited timeline master duration does not match the requested range.")
    elif mode in ("inspect", "compare", "render"):
        require_sdr_input(ffprobe, source)
    opts = quality.suggested_settings(info, request.get("preset", "TikTok Master"))
    merged = {**quality.encode_settings(opts), **values}
    if contract:
        merged.update(start=0, duration=0)
        if request.get("preserveCanvas"):
            merged.update(resolution="Source", fit="Fit / black bars")
    merged["scratch_dir"] = str(scratch)
    opts = quality.decode_settings(merged)
    # Validate individual values first so malformed recipes still fail. Older
    # saved jobs and direct callers can bypass the controls in either UI.
    notice = normalize_motion(merged)
    if notice:
        opts.motion_blur_mode = merged["motion_blur_mode"]
        emit("status", text=notice)
    opts.start = float(merged.get("start", 0))
    opts.duration = float(merged.get("duration", 0))
    if not all(math.isfinite(value) for value in (opts.start, opts.duration)):
        raise ValueError("Start and duration must be finite.")
    opts.validate()
    visual_fx = request.get("visualFx") or None
    if mode == "probe":
        emit("probe", info=quality.media_summary(info), settings=quality.encode_settings(opts))
        return
    if mode == "inspect":
        width, height, fps = quality.output_specs(info, opts)
        lines = [
            f"Source: {info.width} × {info.height} @ {info.fps:g} FPS",
            f"Source duration: {info.duration:.2f} seconds",
            f"Output: {width} × {height} @ {fps:g} FPS",
            f"Frame generation: {opts.frame_method}",
            f"Upscaling: {opts.upscale}",
            f"AI processing rate: {quality.ai_processing_fps(info, opts, fps):g} FPS",
            f"Temporal restoration: {opts.restoration_model}",
            f"Motion effect: {opts.motion_blur_mode}",
            f"Virtual shutter: {opts.fluid_shutter}°",
            f"Encoder: {opts.encoder}",
            f"Start: {opts.start:.2f}s; duration: {opts.duration:.2f}s (0 = remaining)",
            f"Editor effects: {len(visual_fx or [])}",
        ]
        if fps > info.fps and opts.frame_method == "Native / Duplicate":
            lines.append("Output repeats frames; no additional motion detail is generated.")
        if notice:
            lines.append(notice)
        lines.append("Requested settings only; actual GPU usage and quality require a render.")
        emit("inspect", text="\n".join(lines))
        return
    if mode == "compare":
        original, enhanced = quality.compare_images(str(source), opts.start, opts, request["previewDirectory"],
                                                    visual_fx_stack=visual_fx)
        emit("compare", original=original, enhanced=enhanced)
        return
    if mode != "render":
        raise ValueError("Unknown Quality Lab operation.")
    target = prepare_destination(source, request["output"])
    if opts.restoration_model == "RealBasicVSR":
        os.environ.setdefault("TORCH_HOME", str(studio_state / "torch"))
        os.environ.setdefault("MPLCONFIGDIR", str(studio_state / "matplotlib"))
        creative_run = quality._creative_run

        def run_realbasicvsr_compatible(arguments, *args, **kwargs):
            if len(arguments) > 1 and Path(arguments[1]).name == "inference_realbasicvsr.py":
                # The x4 temporal model has very large intermediate feature maps.
                # Limit inference sequence length rather than silently replacing
                # the selected model or modifying the user's source resolution.
                arguments = ["--max_seq_len=2" if item.startswith(("--max-seq-len=", "--max_seq_len="))
                             else item for item in arguments]
                emit("status", text="RealBasicVSR: reduced inference sequence length to 2 frames for memory protection.")
                try:
                    return creative_run(arguments, *args, **kwargs)
                except RuntimeError as error:
                    message = str(error)
                    if any(term in message.lower() for term in ("out of memory", "not enough memory", "alloc_failed", "bad allocation")):
                        raise RuntimeError("RealBasicVSR ran out of memory at the current source resolution. "
                                           "Turn Temporal restoration Off or use a smaller source. "
                                           "The selected model is not silently replaced.\n" + message[-600:]) from error
                    raise
            return creative_run(arguments, *args, **kwargs)

        quality._creative_run = run_realbasicvsr_compatible
    if legacy:
        if opts.encoder == "CPU x264":
            engine.get_ffmpeg = lambda: str(cached_legacy)
        else:
            select_encoder = quality._select_nvenc_ffmpeg

            def select_with_local_fallback(ffmpeg, encoder, status=None, cancel=None):
                executable, usable, note = select_encoder(ffmpeg, encoder, status=status, cancel=cancel)
                return (executable, usable, note) if usable else (str(cached_legacy), False, note)

            quality._select_nvenc_ffmpeg = select_with_local_fallback
    # The bundled LGPL FFmpeg lacks libx264. Auto H.264 can use OpenH264
    # when GPU encoding is unavailable; explicit codec requests remain unchanged.
    if opts.encoder == "Auto / NVIDIA NVENC":
        executable = engine.get_ffmpeg()
        listing = subprocess.run([executable, "-hide_banner", "-encoders"],
                                 capture_output=True, text=True, timeout=15, check=True).stdout
        if "libx264" not in listing and "libopenh264" in listing:
            original_encode = quality._encode_options
            def compatible_encode(options, software=False):
                if software and options.encoder == "Auto / NVIDIA NVENC":
                    width, height, fps = quality.output_specs(info, options)
                    bitrate = max(256, round(18000 * width * height / (1920 * 1080) * fps / 30
                                             * {"Maximum": 1.5, "High": 1, "Balanced": .7}[options.quality]))
                    emit("status", text="CPU fallback: OpenH264 (bundled LGPL encoder).")
                    return ["-c:v", "libopenh264", "-b:v", f"{bitrate}k"]
                return original_encode(options, software)
            quality._encode_options = compatible_encode
    with tempfile.TemporaryDirectory(prefix="cazy-lab-", dir=scratch) as working:
        intermediate = Path(working) / "quality.mp4"
        estimate = engine.ExportTimeEstimate(time.monotonic())

        def progress(percent, stage, done, total):
            now = time.monotonic()
            estimate.observe(now, percent)
            elapsed, remaining, _ = estimate.read(now)
            emit("progress", percent=min(99, percent), text=stage, done=done, total=total,
                 elapsed=engine.export_clock(elapsed),
                 remaining=engine.export_clock(remaining) if remaining is not None else None)

        protect_temporal_exports(quality)
        quality.render_quality(str(source), str(intermediate), opts,
            status=lambda text: emit("status", text=text), cancel=cancelled,
            root=str(root), sample=request.get("sample", False),
            progress=progress, visual_fx_stack=visual_fx)
        emit("delivery", text="Delivering the export...")
        publish(intermediate, target, cancelled)
    emit("complete", output=str(target), elapsed=engine.export_clock(time.monotonic() - estimate.started))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, RuntimeError, TypeError, KeyError) as error:
        emit("error", text=str(error))
        sys.exit(1)
