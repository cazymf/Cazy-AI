"""Selection and delivery safeguards shared by Quality Lab and Studio tools."""
import json
import math
import os
import re
from pathlib import Path
import subprocess
import tempfile


def require_sdr_input(ffprobe, source):
    """A direct file bypasses the timeline's HDR-to-SDR conversion."""
    if not ffprobe:
        raise ValueError("Quality Lab needs FFprobe to check the source color format.")
    try:
        probe = subprocess.run([ffprobe, "-v", "error", "-protocol_whitelist", "file", "-select_streams", "V:0",
                                "-show_entries", "stream=color_space,color_primaries,color_transfer,codec_tag_string:"
                                "stream_side_data=side_data_type", "-of", "json", "-i", str(source)],
                               capture_output=True, check=True, timeout=20,
                               creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        stream = json.loads(probe.stdout)["streams"][0]
        if not isinstance(stream, dict):
            raise ValueError("Invalid video stream")
        entries = stream.get("side_data_list", [])
        if not isinstance(entries, list) or not all(isinstance(item, dict) for item in entries):
            raise ValueError("Invalid metadata")
    except (ValueError, KeyError, IndexError, TypeError, OSError, subprocess.SubprocessError) as error:
        raise ValueError("Could not verify the source color format. Check FFprobe and the video file.") from error
    side = [str(entry.get("side_data_type", "")).lower() for entry in entries]
    if (stream.get("color_transfer") in ("smpte2084", "arib-std-b67", "smpte428", "bt2020-10", "bt2020-12")
            or stream.get("color_space") in ("bt2020nc", "bt2020c", "ictcp")
            or stream.get("color_primaries") in ("bt2020", "smpte431", "smpte432")
            or str(stream.get("codec_tag_string", "")).lower() in ("dvhe", "dvh1", "dva1", "dvav", "dav1")
            or any(word in name for name in side for word in (
                "hdr", "dovi", "dolby vision", "mastering display", "content light level"))):
        raise ValueError("Direct Quality Lab input needs SDR BT.709 or BT.601. Add tagged BT.2020 PQ/HLG to the "
                         "edited timeline to convert it, or supply an SDR copy for unsupported HDR or wide gamut.")


def temporal_command(command, duration, fps):
    """Correct the pinned renderer's temporal passes only, leaving its other jobs intact."""
    if not duration or not fps or "-vf" not in command or "-t" not in command:
        return command
    i = command.index("-vf") + 1
    graph = command[i]
    # Match the engine's own filters before scaling, never user Visual FX/text.
    before_scale = graph.partition("scale=")[0]
    flow = "minterpolate=fps=" in before_scale
    cadence = re.search(r"(?:^|,)(fps=[0-9]+(?:\.[0-9]+)?)(?=,|$)", before_scale)
    extracting = "-start_number" in command and "-r" not in command
    sequence = not extracting and "-start_number" in command and "-framerate" in command
    # In FFmpeg 7.1 eq/hqdn3d before fps can signal EOF at the timestamp
    # of the final picture. This also affects ordinary graded video.
    filtered = cadence is not None and cadence.start(1) > 0 and "-r" in command
    if not flow and not sequence and not extracting and not filtered:
        return command
    result = list(command)
    # An input -t and trim in a coarse stream timebase both round to a
    # whole tick. At 24 Hz a 303 ms cut needs the picture at 291.67 ms.
    # Allow bounded decoder lookahead, then trim on a microsecond clock
    # before any temporal operation. Keep output -t and source audio intact.
    if "-i" in command and not sequence and command.index("-t") < command.index("-i"):
        result[command.index("-t") + 1] = f"{duration + 1:.6f}"
    stop = f"settb=AVTB,trim=end={duration:.6f}"
    if extracting:
        # Keep the fractional last source interval but never feed a later
        # scene to RIFE/Real-ESRGAN. Anchor off-grid seeks to output time zero.
        rate, comma, rest = graph.partition(",")
        if not rate.startswith("fps="):
            raise ValueError("Unexpected Quality Lab AI sampling filters.")
        count = math.ceil(duration * fps - 1e-8)
        graph = f"{stop},{rate}:start_time=0:eof_action=pass,trim=end_frame={count}{comma}{rest}"
    else:
        if flow:
            # minterpolate needs two lookahead samples. The following CFR
            # filter can also buffer the last sample on FFmpeg 7.1. Release
            # actual motion first; padding only the result freezes too early.
            graph = graph.replace("minterpolate=fps=", stop + ",tpad=stop_mode=clone:stop=3,minterpolate=fps=", 1)
            # Anchor CFR before output vsync, even after a gapped VFR seek.
            graph += f",fps={fps}:start_time=0"
        elif cadence and (sequence or filtered):
            start, end = cadence.span(1)
            rate = float(cadence.group(1)[4:])
            if sequence and float(command[command.index("-framerate") + 1]) == rate == fps:
                # RIFE already supplied a numbered CFR image per output tick.
                # Do not resample or pad it. A missing image must fail the audit.
                graph = graph[:start] + "null" + graph[end:]
            elif filtered:
                # Exclude the next scene before feeding one lookahead sample
                # to fps. Do this after temporal processing, never by repeating
                # a final encoded picture in place of the lost source picture.
                graph = (stop + "," + graph[:start] + "tpad=stop_mode=clone:stop=1,"
                         + cadence.group(1) + ":start_time=0" + graph[end:])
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
