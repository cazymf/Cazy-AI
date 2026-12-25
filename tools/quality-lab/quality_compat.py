"""Selection and delivery safeguards shared by Quality Lab and Studio tools."""
import math
import os
from pathlib import Path
import subprocess
import tempfile


def temporal_command(command, duration, fps):
    """Correct the pinned renderer's temporal passes only, leaving its other jobs intact."""
    if not duration or not fps or "-vf" not in command or "-t" not in command:
        return command
    i = command.index("-vf") + 1
    graph = command[i]
    # Match the engine's own filters before scaling, never user Visual FX/text.
    flow = "minterpolate=fps=" in graph.partition("scale=")[0]
    sequence = "-start_number" in command and "-framerate" in command
    extracting = "-start_number" in command and "-r" not in command
    if not flow and not sequence and not extracting:
        return command
    result = list(command)
    # Input -t can deliver a frame beyond the requested end, including across
    # a cut. Exclude it before neural sampling or motion estimation.
    stop = f"trim=end={duration:.5f}"
    if extracting:
        # Keep the fractional last source interval but never feed a later
        # scene to RIFE/Real-ESRGAN. Anchor off-grid seeks to output time zero.
        rate, comma, rest = graph.partition(",")
        if not rate.startswith("fps="):
            raise ValueError("Unexpected Quality Lab AI sampling filters.")
        count = math.ceil(duration * fps - 1e-8)
        graph = f"{stop},{rate}:start_time=0,trim=end_frame={count}{comma}{rest}"
    else:
        if flow:
            # minterpolate needs two lookahead samples. The following CFR
            # filter can also buffer the last sample on FFmpeg 7.1. Release
            # actual motion first; padding only the result freezes too early.
            graph = graph.replace("minterpolate=fps=", stop + ",tpad=stop_mode=clone:stop=3,minterpolate=fps=", 1)
            # Anchor CFR before output vsync, even after a gapped VFR seek.
            graph += f",fps={fps}:start_time=0"
        graph += f",trim=end_frame={output_frames(duration, fps)}"
    result[i] = graph
    return result


def output_frames(duration, fps):
    # Exact half frames round forward. Avoid banker's rounding on odd cuts.
    return max(1, math.floor(duration * fps + .5 + 1e-8))


def verify_frames(ffprobe, path, expected):
    """Check the MP4 sample table before publishing. No second decode pass."""
    if not ffprobe:
        raise ValueError("Quality Lab needs FFprobe to verify the generated video.")
    try:
        probe = subprocess.run([ffprobe, "-v", "error", "-select_streams", "v:0",
                                "-show_entries", "stream=nb_frames", "-of", "csv=p=0", str(path)],
                               capture_output=True, check=True, timeout=20,
                               creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        actual = int(probe.stdout.strip() or 0)
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        raise ValueError("Could not verify the Quality Lab video. Check FFprobe and available storage.") from error
    if actual != expected:
        raise ValueError(f"Quality Lab generated {actual} of {expected} video frames. "
                         "Check for a gap in the source or adjust the trim range.")


def protect_temporal_exports(quality):
    """Install once in CAI's isolated processes. Keep the Studio engine unmodified."""
    original = quality._run
    if getattr(original, "_cai_temporal", False):
        return

    def run(cmd, *args, **kwargs):
        duration, fps = kwargs.get("ffmpeg_duration"), kwargs.get("ffmpeg_fps")
        guarded = temporal_command(cmd, duration, fps)
        result = original(guarded, *args, **kwargs)
        if guarded is not cmd and "-r" in guarded:
            verify_frames(quality.engine.get_ffprobe(), guarded[-1], output_frames(duration, fps))
        return result

    run._cai_temporal = True
    quality._run = run


def prepare_destination(source, output, *, other_sources=()):
    """Check the real delivery folder before the expensive scratch render."""
    if not output or not str(output).strip():
        raise ValueError("Choose an output video file.")
    target = Path(output).resolve()
    if target.exists() and not target.is_file():
        raise ValueError(f"Choose an output video file, not a folder: {target}")
    if target.exists() and not os.access(target, os.W_OK):
        raise ValueError(f"Choose a writable output file. Cannot replace {target}")
    for item in (source, *other_sources):
        if not item:
            continue
        original = Path(item).resolve()
        if original == target or (target.exists() and original.is_file() and os.path.samefile(original, target)):
            raise ValueError("Choose an output different from the source video.")
    try:
        target.parent.mkdir(parents=True, exist_ok=True)
        # A sibling checks actual write access without truncating an existing edit.
        with tempfile.NamedTemporaryFile(prefix=".cazy-quality-", dir=target.parent):
            pass
    except OSError as error:
        raise ValueError(f"Cannot write to the export folder {target.parent}. "
                         f"Choose another folder or check its permissions. {error}") from error
    return target


def normalize_motion(settings, changed=None):
    """Reconcile native-sample effects in place. Return a user-visible notice."""
    mode = settings.get("motion_blur_mode", "")
    if not isinstance(mode, str) or not mode.startswith("Cazy Fluid Motion"):
        return ""
    if (settings.get("frame_method", "Native / Duplicate") == "Native / Duplicate"
            and settings.get("upscale", "Lanczos") == "Lanczos"):
        return ""

    if changed == "motion_blur_mode":
        settings.update(frame_method="Native / Duplicate", upscale="Lanczos")
        return "Fluid Motion selected Native / Duplicate and Lanczos automatically."

    # An older recipe has no selection order. Keep its frame generation and
    # scaling choices, including any requested AI models, at the original FPS.
    settings["motion_blur_mode"] = "Temporal mix"
    return "Switched to Temporal mix to keep your frame generation and upscaling settings."
