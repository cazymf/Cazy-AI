"""Selection and delivery safeguards shared by Quality Lab and Studio tools."""
from __future__ import annotations

import copy
from contextvars import ContextVar
from dataclasses import dataclass
from fractions import Fraction
import json
import math
import os
import re
from pathlib import Path
import subprocess
import tempfile


@dataclass(frozen=True)
class StreamRange:
    """Track bounds relative to FFmpeg's seek origin, in seconds."""
    video_start: float = 0.
    video_end: float | None = None
    audio_end: float | None = None
    pictures: int | None = None
    origin: float = 0.


def stream_range(metadata, video):
    # Never infer a trailing hold from a low frame count. VFR gaps, B frames
    # and delayed tracks can all disagree with nb_frames / avg_frame_rate.
    def number(value, default=None):
        try:
            result = float(value)
            return result if math.isfinite(result) else default
        except (TypeError, ValueError, OverflowError):
            return default

    origin = number(metadata.get("format", {}).get("start_time"), 0.)

    def start(stream):
        return number(stream.get("start_time"), origin) - origin

    def end(stream):
        try:
            duration = float(int(stream["duration_ts"]) * Fraction(stream["time_base"]))
        except (KeyError, ValueError, TypeError, ZeroDivisionError, OverflowError):
            duration = number(stream.get("duration"), 0.)
        return start(stream) + duration if duration > 0 and math.isfinite(duration) else None

    audio = next((s for s in metadata["streams"] if s.get("codec_type") == "audio"), {})
    frames = number(video.get("nb_frames"))
    return StreamRange(start(video), end(video), end(audio), int(frames) if frames else None, origin)


def covering_picture(ffprobe, source, bounds, start):
    """Return the packet spanning a seek, without decoding a long recording.

    An exact -ss can drop a held VFR picture before its presentation ends.
    Do not guess its duration from the average rate or a later scene. Seek
    the preceding keyframe, inspect a bounded number of video packets, and
    decline preroll if packet timings are unavailable or ambiguous.
    """
    if not (ffprobe and source and isinstance(bounds, StreamRange) and start > 0):
        return None
    at = start + bounds.origin
    try:
        result = subprocess.run(
            [ffprobe, "-v", "error", "-protocol_whitelist", "file", "-select_streams", "V:0",
             "-read_intervals", f"{at:.6f}%+#2048", "-show_entries", "packet=pts_time,duration_time,flags",
             "-of", "json", "-i", str(source)], capture_output=True, check=True, timeout=10,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        candidates = []
        for packet in json.loads(result.stdout)["packets"]:
            if set(packet.get("flags", "")) & {"C", "D"}:
                continue
            if "pts_time" not in packet or "duration_time" not in packet:
                continue
            pts, length = float(packet["pts_time"]), float(packet["duration_time"])
            if not math.isfinite(pts + length) or length <= 0:
                continue
            if pts <= at + 1e-6 and at < pts + length - 1e-6:
                candidates.append((max(0., pts - bounds.origin), pts + length - bounds.origin))
        if len(candidates) == 1:
            return candidates[0]
    except (ValueError, KeyError, AttributeError, TypeError, OSError, subprocess.SubprocessError):
        pass
    return None


def require_sdr_input(ffprobe, source):
    """A direct file bypasses the timeline's HDR-to-SDR conversion."""
    if not ffprobe:
        raise ValueError("Quality Lab needs FFprobe to check the source color format.")
    try:
        probe = subprocess.run([ffprobe, "-v", "error", "-protocol_whitelist", "file",
                                "-show_entries", "format=start_time:stream=codec_type,start_time,duration,duration_ts,"
                                "time_base,nb_frames,color_space,color_primaries,color_transfer,codec_tag_string:"
                                "stream_disposition=attached_pic:stream_side_data=side_data_type", "-of", "json", "-i", str(source)],
                               capture_output=True, check=True, timeout=20,
                               creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        metadata = json.loads(probe.stdout)
        streams = metadata["streams"]
        if not isinstance(streams, list) or not all(isinstance(s, dict) for s in streams):
            raise ValueError("Invalid video stream")
        stream = next(s for s in streams if s.get("codec_type", "video") == "video")
        if stream.get("disposition", {}).get("attached_pic"):
            raise ValueError("First video stream is a cover image")
        bounds = stream_range(metadata, stream)
        entries = stream.get("side_data_list", [])
        if not isinstance(entries, list) or not all(isinstance(item, dict) for item in entries):
            raise ValueError("Invalid metadata")
    except (ValueError, KeyError, StopIteration, AttributeError, TypeError, OSError, subprocess.SubprocessError) as error:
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
    return bounds


def render_duration(info, opts, sample):
    """Permit a real single picture, including frame-accurate timeline cuts."""
    if not all(math.isfinite(v) and v >= 0 for v in (info.duration, opts.start, opts.duration)):
        raise ValueError("Invalid Quality Lab trim range.")
    if opts.start >= info.duration:
        raise ValueError("Start position is past the end of the source.")
    remaining = info.duration - opts.start
    duration = min(opts.duration or remaining, remaining)
    return min(3., duration) if sample else duration


@dataclass(frozen=True)
class ExportPlan:
    duration: float
    fps: int
    frames: int
    held_frames: int
    notes: tuple[str, ...]
    preroll: float = 0.
    size: tuple[int, int] = (0, 0)
    whole_master_frames: int = 0


def export_plan(quality, info, opts, sample=False, bounds=None, source_path=None, *, timeline_master=False):
    """Resolve the same recipe for inspection, encoding and final sample audit."""
    duration = render_duration(info, opts, sample)
    width, height, fps = quality.output_specs(info, opts)
    frames = output_frames(duration, fps)
    held = 0
    notes = []
    picture_seconds = duration
    if isinstance(bounds, StreamRange):
        if ((bounds.video_end is not None and opts.start >= bounds.video_end - 1e-8)
                or opts.start + duration <= bounds.video_start):
            raise ValueError("This range has no video sample. Move the trim inside the video track.")
        if bounds.video_end is not None:
            picture_seconds = min(duration, bounds.video_end - opts.start)
            if (bounds.audio_end is not None and bounds.audio_end > bounds.video_end
                    and opts.start + duration <= bounds.audio_end + .001):
                held = frames - output_frames(picture_seconds, fps)
                if held:
                    notes.append(f"Audio outlasts the video. Holding the last picture for {held} output frames.")
    picture = covering_picture(quality.engine.get_ffprobe(), source_path, bounds, opts.start)
    preroll = 0.
    if picture and opts.start - picture[0] > 1e-6 and opts.restoration_model == "Off":
        preroll = opts.start - picture[0]
        notes.append(f"Keeping the picture already on screen at {opts.start:.6f} s. Audio trim is unchanged.")
    elif (isinstance(bounds, StreamRange) and 0 < opts.start < bounds.video_start
          and opts.restoration_model == "Off"):
        # Before the first video packet a demuxer seek can also skip the
        # first audio packet. Decode from the media origin and trim audio.
        preroll = opts.start
    source = info.fps
    fluid = opts.motion_blur_mode.startswith("Cazy Fluid Motion")
    gpu = fluid and opts.motion_blur_mode.endswith("RIFE GPU")
    rife = opts.frame_method == "RIFE AI" and fps > source + .5
    flow = opts.frame_method == "Optical Flow" and fps > source + .4
    sampling = source
    if gpu:
        sampling, internal = quality.fluid_gpu_sampling(source, fps, opts.fluid_gpu_quality)
        quality.fluid_motion_filters(internal, fps, opts.fluid_shutter)
        notes.append(f"GPU exposure sampling: {sampling:g} → {internal:g} → {fps:g} FPS.")
    elif fluid:
        quality.fluid_motion_filters(source, fps, opts.fluid_shutter, opts.motion_blur_mode.endswith("Optical Flow"))
    elif opts.frame_method != "Native / Duplicate" and not (rife or flow):
        notes.append(f"{opts.frame_method} is idle at this output rate. No new motion is generated.")
    if opts.upscale != "Lanczos" and not (rife or flow):
        sampling = quality.ai_processing_fps(info, opts, fps)
    if gpu or rife or opts.upscale != "Lanczos" or opts.restoration_model != "Off":
        if ((picture is not None and picture[1] >= opts.start + picture_seconds - 1e-6)
                or picture_seconds * sampling <= 1 + 1e-5
                or isinstance(bounds, StreamRange) and bounds.pictures == 1):
            raise ValueError("This AI pass needs at least two source frames. Extend the trim or use "
                             "Native / Duplicate with Lanczos, Temporal mix and restoration Off.")
    # An edited timeline has already been cut on the project grid. For a
    # complete native CFR master with matching packet count and duration,
    # keep the demuxer's rational clock through the final fps filter.
    whole = 0
    if (timeline_master and not sample and not opts.start and not opts.duration and not preroll
            and opts.frame_method == "Native / Duplicate" and not fluid and opts.upscale == "Lanczos"
            and opts.restoration_model == "Off" and isinstance(bounds, StreamRange)
            and not bounds.video_start and bounds.video_end and bounds.pictures and bounds.pictures > 0
            and 0 < source <= 240 and source == int(source)
            and abs(bounds.video_end * source - bounds.pictures) < .001
            and duration + 1e-6 >= bounds.video_end):
        whole = bounds.pictures
    return ExportPlan(duration, fps, frames, held, tuple(notes), preroll, (width, height), whole)


_active_plan = ContextVar("quality_export_plan", default=None)


def portable_recipe_issue(executable, opts, visual_fx=None, *, still=False):
    """Identify unsupported grade filters and requested CPU codecs before model work."""
    needed = set()
    if opts.saturation != 100 or opts.contrast != 100:
        needed.add("eq")
    if opts.denoise or any(effect.get("enabled", True) and effect.get("amount", 50)
                          and effect.get("name") in ("Intelligent Denoising", "Temporal Detail Stabilization")
                          for effect in visual_fx or () if isinstance(effect, dict)):
        needed.add("hqdn3d")

    def available(flag):
        result = subprocess.run([executable, "-hide_banner", flag], capture_output=True,
                                text=True, timeout=15, check=True,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        return {line.split()[1] for line in result.stdout.splitlines() if len(line.split()) >= 2}

    missing = sorted(needed - available("-filters")) if needed else []
    if not still and (opts.encoder == "CPU x264" or opts.restoration_model != "Off"):
        if "libx264" not in available("-encoders"):
            missing.append("CPU x264")
    if missing:
        return ("This recipe needs " + ", ".join(missing) +
                ". Open Quality Lab → Advanced → Media tools to install the compatible FFmpeg or change the recipe.")
    return ""


def enable_portable_encoder(quality, executable, status=None):
    """Keep explicit encoders intact. Auto can use the base package without NVENC."""
    original = quality._encode_options
    if getattr(original, "_cai_portable", False):
        return
    listing = subprocess.run([executable, "-hide_banner", "-encoders"], capture_output=True, text=True,
                             timeout=15, check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)).stdout
    if "libx264" in listing or "libopenh264" not in listing:
        return

    def encode(options, software=False):
        plan = _active_plan.get()
        if plan and software and options.encoder == "Auto / NVIDIA NVENC":
            width, height = plan.size
            bitrate = max(256, round(18000 * width * height / (1920 * 1080) * plan.fps / 30
                                     * {"Maximum": 1.5, "High": 1, "Balanced": .7}[options.quality]))
            if status:
                status("CPU fallback: OpenH264 (bundled LGPL encoder).")
            return ["-c:v", "libopenh264", "-b:v", f"{bitrate}k"]
        return original(options, software)

    encode._cai_portable = True
    quality._encode_options = encode


def render_planned(quality, plan, *args, **kwargs):
    # Studio Tools can run several jobs in one interpreter. Never let one
    # video's audio tail or sample range affect another thread's filters.
    protect_temporal_exports(quality)
    token = _active_plan.set(plan)
    try:
        return quality.render_quality(*args, **kwargs)
    finally:
        _active_plan.reset(token)


def compare_stills(quality, source, timestamp, opts, folder, bounds, visual_fx=None):
    """Decode once and compare the same picture, even in a VFR hold or final frame."""
    info = quality.engine.probe(str(source))
    end = opts.start + render_duration(info, opts, False)
    if bounds.video_end is not None:
        end = min(end, bounds.video_end)
    if opts.start >= end or bounds.video_start >= end:
        raise ValueError("This range has no video sample to compare.")
    at = timestamp if opts.start <= timestamp < end else opts.start
    packet = covering_picture(quality.engine.get_ffprobe(), source, bounds, at)
    seek = packet[0] if packet else at
    before = opts.clone()
    before.denoise = before.sharpen = 0
    before.contrast = before.saturation = 100
    left = quality._filter_chain(info, before, only_image=True)
    right = quality._filter_chain(info, opts, only_image=True)
    root = Path(folder).resolve()
    root.mkdir(parents=True, exist_ok=True)
    # FFmpeg can exit successfully without emitting an image. A fresh
    # workspace prevents a preceding comparison from reappearing as new.
    with tempfile.TemporaryDirectory(prefix="compare-", dir=root) as scratch:
        fx = quality.visual_fx_graph(visual_fx or [], scratch)
        if fx:
            right.append(fx)
        scale = "scale=960:-2:flags=lanczos"
        graph = (f"[0:v:0]settb=AVTB,trim=end={end - seek:.6f},split=2[before][after];"
                 f"[before]{','.join(left)},{scale}[original];[after]{','.join(right)},{scale}[enhanced]")
        cmd = [quality.engine.get_ffmpeg(), "-v", "error", "-nostdin", "-ss", f"{seek:.6f}",
               "-i", str(Path(source).resolve()), "-filter_complex", graph]
        names = ("original", "enhanced")
        for name in names:
            cmd.extend(["-map", f"[{name}]", "-frames:v", "1", name + ".png"])
        subprocess.run(cmd, cwd=scratch, capture_output=True, timeout=90, check=True,
                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        images = [Path(scratch) / (name + ".png") for name in names]
        if not all(path.is_file() and path.stat().st_size for path in images):
            raise ValueError("This trim contains no complete video sample to compare.")
        for path in images:
            os.replace(path, root / path.name)
        return tuple(str(root / path.name) for path in images)


def temporal_command(command, duration, fps, held_frames=0, preroll=0., whole_master_frames=0):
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
    # Even a bare fps filter can select a sample *after* a short trim, e.g.
    # when a VFR recording has no new picture in the requested interval.
    final_encode = "-i" in command and "-fps_mode" in command and "-r" in command
    filtered = cadence is not None and "-r" in command and (cadence.start(1) > 0 or final_encode)
    if not flow and not sequence and not extracting and not filtered:
        return command
    result = list(command)
    # An input -t and trim in a coarse stream timebase both round to a
    # whole tick. At 24 Hz a 303 ms cut needs the picture at 291.67 ms.
    # Allow bounded decoder lookahead, then trim on a microsecond clock
    # before any temporal operation. Time the audio separately below.
    if "-i" in command and not sequence and command.index("-t") < command.index("-i"):
        result[command.index("-t") + 1] = f"{duration + 1 + preroll:.6f}"
    stop = f"settb=AVTB,trim=end={duration:.6f}"
    if whole_master_frames > 0 and final_encode and filtered and not (flow or sequence or extracting or preroll):
        # 5/24 s lands exactly on 12.5 output ticks at 60 Hz. A premature
        # conversion to 208333 microseconds advances that picture to tick 12.
        stop = f"trim=end_frame={whole_master_frames}"
    # During an off-grid seek, rounding the next packet down can replace
    # the verified initial picture before it has even been displayed.
    rounding = ":round=up" if preroll and not sequence else ""
    if preroll and not sequence and "-ss" in command:
        seek = command.index("-ss") + 1
        result[seek] = f"{max(0., float(command[seek]) - preroll):.6f}"
        # Pin only the covering picture to time zero. Keep every subsequent
        # original PTS relative to the requested (not decoder) start.
        stop = f"settb=AVTB,setpts='max(0,PTS-{round(preroll * 1e6)})',trim=end={duration:.6f}"
    if extracting:
        # Keep the fractional last source interval but never feed a later
        # scene to RIFE/Real-ESRGAN. Anchor off-grid seeks to output time zero.
        rate, comma, rest = graph.partition(",")
        if not rate.startswith("fps="):
            raise ValueError("Unexpected Quality Lab AI sampling filters.")
        count = math.ceil(duration * fps - 1e-8)
        graph = f"{stop},{rate}:start_time=0{rounding}:eof_action=pass,trim=end_frame={count}{comma}{rest}"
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
                         + cadence.group(1) + ":start_time=0" + rounding + graph[end:])
        count = output_frames(duration, fps)
        if held_frames:
            # Extend only the measured audio tail. If an earlier sample is
            # missing the audit must still fail, so never pad indefinitely.
            graph += f",trim=end_frame={count - held_frames},tpad=stop_mode=clone:stop={held_frames}"
        graph += f",trim=end_frame={count}"
        if final_encode and command[-3] == "-t":
            # End video by the integer frame count above, not a five-place
            # duration. For 5/24 s at 60 Hz, -t 0.20833 drops sample 13.
            # Keep the audio trim exact even for a sub-tick selection.
            offset = 0. if sequence else preroll
            result[-3:-1] = ["-af", f"atrim=start={offset:.9f}:end={duration + offset:.9f},asetpts=PTS-{offset:.9f}/TB"]
    result[i] = graph
    # Seeking to zero can skip an AAC packet preceding the first video
    # keyframe. Let FFmpeg open naturally at the media origin in that case.
    if final_encode and "-ss" in result:
        seek = result.index("-ss")
        if float(result[seek + 1]) == 0:
            del result[seek:seek + 2]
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
        if not actual:
            raise ValueError("This trim contains no complete video sample. Include a source frame or move the start earlier.")
        raise ValueError(f"Quality Lab generated {actual} of {expected} video frames. "
                         "Check for a gap in the source or adjust the trim range.")


def protect_temporal_exports(quality):
    """Install once in CAI's isolated processes. Keep the Studio engine unmodified."""
    original = quality._run
    if getattr(original, "_cai_temporal", False):
        return

    def run(cmd, *args, **kwargs):
        duration, fps = kwargs.get("ffmpeg_duration"), kwargs.get("ffmpeg_fps")
        plan = _active_plan.get()
        held = plan.held_frames if plan and fps == plan.fps and "-r" in cmd else 0
        guarded = temporal_command(cmd, duration, fps, held, plan.preroll if plan else 0.,
                                   plan.whole_master_frames if plan else 0)
        result = original(guarded, *args, **kwargs)
        if guarded is not cmd and "-r" in guarded:
            verify_frames(quality.engine.get_ffprobe(), guarded[-1],
                          plan.frames if plan else output_frames(duration, fps))
        return result

    run._cai_temporal = True
    quality._run = run
    quality._start_duration = render_duration
    original_rife = quality._rife_interpolation_command

    def rife_command(executable, frames_dir, out_dir, input_count, source_fps, output_fps):
        command, count, model = original_rife(executable, frames_dir, out_dir, input_count, source_fps, output_fps)
        # The v4 sampler accepts an explicit count. Match the MP4 half-up
        # policy instead of rounding a tie down to the nearest even number.
        # Leave legacy 2x models and the source sample count untouched.
        if "-n" in command:
            count = max(2, output_frames(input_count / source_fps, output_fps))
            command[command.index("-n") + 1] = str(count)
        return command, count, model

    quality._rife_interpolation_command = rife_command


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


def check_cancelled(cancelled):
    if cancelled.is_set():
        raise RuntimeError("Quality Lab render cancelled.")


_NOT_TRACKED = object()


def destination_snapshot(target):
    """Detect replacement or editing by another export while a long job runs."""
    path = Path(target)
    try:
        info = path.lstat()
    except FileNotFoundError:
        return None
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns


def publish(source, target, cancelled, *, disposable=False, expected=_NOT_TRACKED):
    """Commit a complete encode. Never open an existing destination for writing."""
    source, target = Path(source), Path(target)

    def commit(stage):
        if expected is not _NOT_TRACKED and (target.resolve() != target or destination_snapshot(target) != expected):
            raise OSError("The output changed during rendering. The newer file was left untouched.")
        check_cancelled(cancelled)
        os.replace(stage, target)

    check_cancelled(cancelled)
    size = source.stat().st_size
    if not size:
        raise ValueError("The encoder produced an empty file. The existing export is unchanged.")
    target.parent.mkdir(parents=True, exist_ok=True)
    if disposable and source.stat().st_dev == target.parent.stat().st_dev:
        # A private intermediate on the destination volume already is a
        # complete stage. Avoid duplicating a multi-gigabyte render at 99%.
        commit(source)
        return
    with tempfile.NamedTemporaryFile(prefix=".cazy-quality-", suffix=".mp4",
                                     dir=target.parent, delete=False) as stage:
        staged = Path(stage.name)
        try:
            with source.open("rb") as frames:
                while block := frames.read(4 * 1024 * 1024):
                    check_cancelled(cancelled)
                    stage.write(block)
            stage.flush()
            os.fsync(stage.fileno())
            stage.close()
            if staged.stat().st_size != size:
                raise OSError("The exported copy is incomplete.")
            commit(staged)
        finally:
            stage.close()
            staged.unlink(missing_ok=True)


class RecoveredExport(RuntimeError):
    def __init__(self, target, saved, failure):
        self.path = saved
        reason = failure.strerror or str(failure)
        super().__init__(f"Could not deliver to {target}. {reason}\nFinished video saved separately at {saved}")


def deliver_completed(intermediate, target, cancelled, recovery=None, *, expected=_NOT_TRACKED):
    """Only call for a private *finished* encode. Preserve it on late I/O failure."""
    try:
        publish(intermediate, target, cancelled, disposable=True, expected=expected)
        return
    except OSError as failure:
        check_cancelled(cancelled)
        candidates = [Path(target).parent]
        if recovery:
            candidates.append(Path(recovery))
        for folder in dict.fromkeys(candidates):
            try:
                folder.mkdir(parents=True, exist_ok=True)
                # Reserve a private file. An existing export or earlier
                # recovery may never be overwritten by this fallback.
                with tempfile.NamedTemporaryFile(dir=folder, prefix="Quality-Recovered-",
                                                 suffix=".mp4", delete=False) as reserved:
                    saved = Path(reserved.name)
                try:
                    publish(intermediate, saved, cancelled, disposable=True)
                except (OSError, RuntimeError, ValueError):
                    saved.unlink(missing_ok=True)
                    raise
            except OSError:
                continue
            raise RecoveredExport(target, saved, failure) from failure
        raise RuntimeError(f"Export delivery failed. No recovery copy could be saved. {failure}") from failure


def pending_stage(text):
    """The Studio encoder reports completion before CAI has delivered the MP4."""
    return "Preparing delivery…" if text == "Complete" or text.startswith("Quality export completed:") else text


def snapshot_project(project, sample):
    """Protect all source files, even those beyond a three-second test slice."""
    snapshot = copy.deepcopy(project)
    sources = [clip.path for clip in snapshot.clips] + [snapshot.music_path]
    if sample:
        left, clips = 3., []
        for clip in snapshot.clips:
            if clip.duration > left:
                # Studio's separate timeline renderer validates a minimum
                # source interval of 80 ms *before* clip speed is applied.
                if left * clip.speed < .08:
                    break
                clip.end = clip.start + left * clip.speed
            clips.append(clip)
            left -= clip.duration
            if left <= 0:
                break
        snapshot.clips = clips
    if not snapshot.clips:
        raise ValueError("No edited clips available to export.")
    return snapshot, sources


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
