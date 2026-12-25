"""Sample original presentation timestamps with RIFE v4.6 before timeline compositing."""

from bisect import bisect_right
from collections import Counter, deque
from contextlib import closing, contextmanager
from fractions import Fraction
from itertools import groupby
import json
import math
import os
from pathlib import Path
from queue import Empty, SimpleQueue
import re
import subprocess
import tempfile
import threading


def _check(cancelled):
    if cancelled.is_set():
        raise RuntimeError("Cancelled by user.")


@contextmanager
def _process(args, cancelled, *, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
             stderr=subprocess.PIPE, cwd=None):
    """Interrupt pipe reads and writes as well as GPU inference on cancellation."""
    _check(cancelled)
    proc = subprocess.Popen(args, stdin=stdin, stdout=stdout, stderr=stderr, cwd=cwd,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    stop = threading.Event()

    def monitor():
        while not stop.wait(.1):
            if cancelled.is_set():
                if proc.poll() is None:
                    proc.kill()
                return

    watcher = threading.Thread(target=monitor, daemon=True)
    watcher.start()
    try:
        yield proc
    finally:
        stop.set()
        watcher.join()
        if proc.poll() is None:
            proc.kill()
        proc.wait()
        for stream in (proc.stdin, proc.stdout, proc.stderr):
            if stream:
                try:
                    stream.close()
                except BrokenPipeError:
                    pass
        _check(cancelled)


class _MotionClock:
    """Lazy source PTS in microseconds. Mirrors clip_timing.cpp velocitySource."""

    def __init__(self, job, fps, start, end):
        self.start, self.end, self.fps = start, end, fps
        clock = job["rifeClock"]
        if not isinstance(clock, dict) or "rifeTimes" in job:
            raise ValueError("RIFE requires one unambiguous timing source.")
        self.count, self.first = job.get("frames"), clock.get("firstFrame")
        self.speed, keys = job.get("speed"), clock.get("knots")
        # Signed thousandths of an output frame. Retain a trimmed clip's
        # original sample grid without materializing per-frame timestamps.
        self.phase = clock.get("phase", 0)
        if type(self.phase) is not int or abs(self.phase) > 1000:
            raise ValueError("Invalid RIFE timeline phase.")
        if (type(self.count) is not int or self.count < 1 or type(self.first) is not int or self.first < 0
                or self.first + self.count > 604800 * fps + 1 or start >= end
                or type(self.speed) not in (int, float) or not .1 <= self.speed <= 4
                or not isinstance(keys, list) or len(keys) == 1 or len(keys) > 24):
            raise ValueError("Invalid RIFE clock or speed.")
        self.local, self.keys = [], keys
        for i, key in enumerate(keys):
            if not isinstance(key, list) or len(key) != 3 or any(type(x) not in (int, float) for x in key):
                raise ValueError("Invalid RIFE speed point.")
            src, rate, pos = key
            if (not 0 <= src <= 86400000 or not .1 <= rate <= 4 or not abs(pos) <= 864000001
                    or (i and (keys[i-1][0] >= src or self.local[-1] >= pos))):
                raise ValueError("Invalid RIFE speed point bounds.")
            if i:
                x, v, t = keys[i-1]
                k = (rate - v) / (src - x)
                span = (src - x) / v if abs(rate - v) < 1e-8 else math.log1p((rate - v) / v) / k
                if abs(t + span - pos) > .001:
                    raise ValueError("Inconsistent RIFE speed curve.")
            self.local.append(pos)
        if abs(self._source_ms(0) * 1000 - start) > 2:
            raise ValueError("The RIFE speed curve does not start at the clip trim.")

    def _source_ms(self, t):
        if not self.keys:
            return self.start / 1000 + t * self.speed
        i = bisect_right(self.local, t)
        src, rate, pos = self.keys[max(0, i-1)]
        delta = t - pos
        if 0 < i < len(self.keys):
            x, v, _ = self.keys[i]
            if abs(v - rate) >= 1e-8:
                k = (v - rate) / (x - src)
                return src + math.expm1(k * delta) * rate / k
        return src + delta * rate

    def __len__(self):
        return self.count

    def __getitem__(self, index):
        if index < 0:
            index += self.count
        if not 0 <= index < self.count:
            raise IndexError(index)
        t = ((self.first + index) * 1000 + self.phase) / self.fps
        return min(self.end - 1, max(self.start, round(self._source_ms(t) * 1000)))


def _validate(job, request, destination):
    if not isinstance(job, dict) or not isinstance(request, dict):
        raise ValueError("RIFE needs a clip and render settings.")

    def path(value):
        if not isinstance(value, (str, os.PathLike)) or not value:
            return Path()
        return Path(value)

    def seconds(value):
        if type(value) not in (int, float) or not 0 <= value <= 86400 or not math.isfinite(value):
            raise ValueError("RIFE needs finite source times within one day.")
        return round(value * 1_000_000)

    def integer(data, name, lower, upper):
        value = data.get(name)
        if type(value) is not int or not lower <= value <= upper:
            raise ValueError(f"Invalid RIFE {name}.")
        return value

    width = integer(job, "width", 16, 7680)
    height = integer(job, "height", 16, 7680)
    if width % 2 or height % 2:
        raise ValueError("RIFE needs even video dimensions.")
    fps = integer(request, "fps", 1, 240)
    integer(job, "retimeStream", 0, 2**31 - 1)
    start, end = seconds(job.get("sourceStart")), seconds(job.get("sourceEnd"))
    if "rifeClock" in job:
        times = _MotionClock(job, fps, start, end)
    else:
        samples = job.get("rifeTimes")
        if not isinstance(samples, list) or not samples or integer(job, "frames", 1, len(samples)) != len(samples):
            raise ValueError("RIFE needs one source timestamp per output frame.")
        times = [seconds(value) for value in samples]
        if (start >= end or times[0] < start or times[-1] > end
                or any(a > b for a, b in zip(times, times[1:]))):
            raise ValueError("RIFE timestamps must be ordered and inside the source trim.")
    for name in ("ffmpeg", "ffprobe"):
        if not path(request.get(name)).is_file():
            raise RuntimeError(f"RIFE needs the installed {name} tool.")
    source = path(job.get("path"))
    if (not source.is_file() or not destination.parent.is_dir()
            or (destination.exists() and (not destination.is_file() or source.samefile(destination)))):
        raise ValueError("RIFE needs a local source and a separate output file.")

    exe = path(request.get("rifeExe"))
    if exe.is_absolute() and exe.is_file():
        for root in (exe.parent, exe.parent / "models", exe.parent.parent / "models"):
            model = root / "rife-v4.6"
            if all((model / name).is_file() and (model / name).stat().st_size > 0
                   for name in ("flownet.param", "flownet.bin")):
                return times, exe, model
    raise RuntimeError("Install or repair RIFE v4.6 in Quality Lab's AI setup, or select Optical flow.")


def _source_color(job, request, cancelled):
    # Probe the selected stream, not v:0. Query the decoder's pixel-format
    # table as well, because bits_per_raw_sample is often missing on HEVC.
    cmd = [request["ffprobe"], "-v", "error", "-protocol_whitelist", "file",
           "-select_streams", str(job["retimeStream"]), "-show_entries",
           "stream=pix_fmt,color_space,color_range,color_transfer,color_primaries,bits_per_raw_sample"
           ":stream_side_data=side_data_type:pixel_format=name:component=bit_depth",
           "-of", "json=compact=1", str(Path(job["path"]).resolve())]
    with _process(cmd, cancelled, stdout=subprocess.PIPE) as proc:
        output, _ = proc.communicate()
        try:
            info = json.loads(output) if not proc.returncode else {}
            stream = info["streams"][0]
            fmt = next(p for p in info["pixel_formats"] if p["name"] == stream["pix_fmt"])
            depth = max(int(c["bit_depth"]) for c in fmt["components"])
            depth = max(depth, int(stream.get("bits_per_raw_sample") or 0))
        except (KeyError, IndexError, ValueError, TypeError, StopIteration) as error:
            raise RuntimeError("RIFE could not identify the source video format. Check the video and FFprobe.") from error
    if (stream.get("color_transfer") in ("smpte2084", "arib-std-b67", "smpte428")
            or any(re.search("HDR|DOVI|Dolby Vision|Mastering display|Content light level",
                             data.get("side_data_type", ""), re.I) for data in stream.get("side_data_list", []))):
        raise RuntimeError("RIFE requires SDR video. Tone-map the HDR source to an 8-bit SDR copy first.")
    if depth > 8:
        raise RuntimeError("RIFE supports 8-bit SDR video. Convert this high bit depth source to an 8-bit SDR copy first.")
    if (stream.get("color_space") not in (None, "unknown", "gbr", "rgb", "smpte170m", "bt470bg", "bt709")
            or stream.get("color_primaries") == "bt2020"):
        raise RuntimeError("RIFE needs a BT.601 or BT.709 SDR source. Convert this color space before interpolation.")
    return stream


class _Color:
    """Keep direct YUV samples and generated RGB samples in the same color space."""
    def __init__(self, stream, cv2, np):
        self.cv2, self.np = cv2, np
        matrix = stream.get("color_space")
        if matrix in ("gbr", "rgb"):
            matrix = "bt709" if stream.get("color_primaries") == "bt709" else "smpte170m"
        full = stream.get("color_range") == "pc" or stream["pix_fmt"].startswith("yuvj")
        self.flags = ["-color_range", "pc" if full else "tv"]
        self.scale = ":out_range=" + self.flags[-1]
        if matrix in ("bt709", "bt470bg", "smpte170m"):
            self.flags.extend(["-colorspace", matrix])
            self.scale += ":out_color_matrix=" + matrix
        for field, option in (("color_transfer", "-color_trc"), ("color_primaries", "-color_primaries")):
            if stream.get(field) not in (None, "unknown"):
                self.flags.extend([option, stream[field]])

        # OpenCV's I420 conversion is fixed to limited-range BT.601. Applying
        # it to BT.709 footage clips saturated channels before RIFE sees them.
        self.fast = matrix != "bt709" and not full
        if self.fast:
            return
        kr, kb = (.2126, .0722) if matrix == "bt709" else (.299, .114)
        y = np.array([kb, 1 - kr - kb, kr])
        u = (np.array([1, 0, 0]) - y) / (2 * (1 - kb))
        v = (np.array([0, 0, 1]) - y) / (2 * (1 - kr))
        transform = np.vstack((y, u, v))
        if not full:
            transform *= np.array([219, 224, 224])[:, None] / 255
        bias = np.array([0 if full else 16, 128, 128])
        inverse = np.linalg.inv(transform)
        self.to_yuv = np.column_stack((transform, bias)).astype(np.float32)
        self.to_bgr = np.column_stack((inverse, -inverse @ bias)).astype(np.float32)

    def decode(self, raw, w, h):
        cv2, np = self.cv2, self.np
        flat = np.frombuffer(raw, np.uint8)
        if self.fast:
            return cv2.cvtColor(flat.reshape(h * 3 // 2, w), cv2.COLOR_YUV2BGR_I420)
        y, u, v = np.split(flat, (w * h, w * h * 5 // 4))
        def expand(plane):
            return cv2.resize(plane.reshape(h // 2, w // 2), (w, h), interpolation=cv2.INTER_NEAREST)
        return cv2.transform(cv2.merge((y.reshape(h, w), expand(u), expand(v))), self.to_bgr)

    def encode(self, bgr):
        cv2 = self.cv2
        if self.fast:
            return cv2.cvtColor(bgr, cv2.COLOR_BGR2YUV_I420).tobytes()
        y, u, v = cv2.split(cv2.transform(bgr, self.to_yuv))
        size = (bgr.shape[1] // 2, bgr.shape[0] // 2)
        return b"".join([y.tobytes()] + [cv2.resize(p, size, interpolation=cv2.INTER_AREA).tobytes() for p in (u, v)])


def _source(job, request, first, cancelled, color):
    """Read native, non-duplicated frames and their exact microsecond timestamps."""
    width, height = job["width"], job["height"]
    start, end = job["sourceStart"], job["sourceEnd"]
    seek = max(start, first / 1_000_000 - .5)
    vf = (f"settb=AVTB,trim=start={start:.6f}:end={end:.6f},scale={width}:{height}:flags=lanczos{color.scale},"
          "format=yuv420p,showinfo=checksum=0")
    command = [request["ffmpeg"], "-hide_banner", "-nostats", "-nostdin", "-loglevel", "info",
               "-copyts", "-start_at_zero", "-filter_threads", "2", "-threads", "4",
               "-ss", f"{seek:.6f}", "-noaccurate_seek", "-protocol_whitelist", "file",
               "-i", str(Path(job["path"]).resolve()), "-map", f"0:{job['retimeStream']}",
               "-an", "-sn", "-dn", "-vf", vf, "-fps_mode", "passthrough", "-threads:v", "1",
               "-f", "rawvideo", "-pix_fmt", "yuv420p", "-flush_packets", "1", "-"]
    stamps = SimpleQueue()
    errors = deque(maxlen=4)
    stamp = re.compile(rb"\bn:\s*(\d+)\s+pts:\s*(-?\d+)\s+pts_time:\S+(?:\s+duration:\s*(\d+))?")

    def parse(stream):
        try:
            for line in stream:
                if b"Parsed_showinfo" in line:
                    match = stamp.search(line)
                    if match:
                        stamps.put(tuple(int(v or 0) for v in match.groups()))
                else:
                    errors.append(line[-300:])
        finally:
            stamps.put(None)

    size = width * height * 3 // 2
    with _process(command, cancelled, stdout=subprocess.PIPE) as proc:
        reader = threading.Thread(target=parse, args=(proc.stderr,), daemon=True)
        reader.start()
        try:
            index, previous = 0, -1
            while True:
                raw = proc.stdout.read(size)
                _check(cancelled)
                if not raw:
                    break
                if len(raw) != size:
                    raise RuntimeError("RIFE source decoder returned a partial frame.")
                try:
                    item = stamps.get(timeout=5)
                except Empty as error:
                    raise RuntimeError("RIFE could not read timestamps from FFmpeg. Repair the media tools.") from error
                if item is None or item[0] != index or item[1] < previous:
                    raise RuntimeError("RIFE could not read ordered video timestamps. Check the source file.")
                index += 1
                if item[1] != previous:
                    previous = item[1]
                    yield previous, item[2], raw
            if proc.wait():
                raise RuntimeError("RIFE source decoder failed. " + b"".join(errors).decode(errors="replace")[-600:])
        finally:
            if proc.poll() is None:
                proc.kill()
            reader.join()


def _cut(a, b, w, h, cv2, np):
    """Detect abrupt luma and chroma changes on small YUV plane previews."""
    def preview(raw):
        planes = np.frombuffer(raw, np.uint8)
        y, u, v = np.split(planes, (w * h, w * h * 5 // 4))
        return [cv2.resize(p.reshape(-1, width), (64, 36), interpolation=cv2.INTER_AREA)
                for p, width in ((y, w), (u, w // 2), (v, w // 2))]

    left, right = preview(a), preview(b)
    for x, y in zip(left, right):
        change = cv2.absdiff(x, y)
        mean = float(change.mean())
        if mean < 18:
            continue
        hist = [cv2.calcHist([p], [0], None, [32], [0, 256]) for p in (x, y)]
        if (cv2.compareHist(*hist, cv2.HISTCMP_BHATTACHARYYA) > .5
                or mean > 58 or float((change > 45).mean()) > .58):
            return True
    return False


def _factor(points):
    """Prefer the smallest grid that reproduces this batch's actual sample phases."""
    phases = [(i, p) for i, p in points if p]
    if not phases:
        return 1
    density = max(Counter(i for i, _ in phases).values()) + 1
    limit = min(120, max(12, 2 * density))
    # Millisecond container timebases can alternate 33/34 ms frames at
    # 30 FPS. Tolerate that quantization without turning 2x work into 12x.
    tolerance = min(.02, .15 / density)
    for factor in range(2, limit):
        if all(abs(round(t * factor) / factor - t) <= tolerance for _, t in phases):
            return factor
    return limit


def _batch(frames, points, job, exe, model, folder, emit, cancelled, color):
    """RIFE 20221029 maps zero-based output i to i * input_count / -n.
    With -n = input_count * factor, the final factor outputs repeat the last
    input. Ignore those and always take aligned samples directly from source.
    """
    cv2, np = color.cv2, color.np
    factor = _factor(points)
    positions = [i * factor + round(p * factor) for i, p in points]
    synthetic = [pos for pos in positions if pos % factor]
    if not synthetic:
        for pos in positions:
            emit(frames[pos // factor])
        return
    w, h = job["width"], job["height"]
    first, last = synthetic[0] // factor, synthetic[-1] // factor + 1
    with tempfile.TemporaryDirectory(dir=folder) as work:
        src = Path(work) / "in"
        dst = Path(work) / "out"
        src.mkdir()
        dst.mkdir()
        for i in range(first, last + 1):
            _check(cancelled)
            bgr = color.decode(frames[i], w, h)
            ok, image = cv2.imencode(".png", bgr, [cv2.IMWRITE_PNG_COMPRESSION, 0])
            if not ok:
                raise RuntimeError("Could not prepare RIFE input frames.")
            (src / f"{i - first:08d}.png").write_bytes(image)
        count = (last - first + 1) * factor
        cmd = [str(exe), "-m", str(model), "-i", "in", "-o", "out", "-n", str(count),
               "-f", "%08d.png", "-j", "1:1:2", "-v"]
        ready, needed = set(), set(synthetic)
        pending = iter(groupby(positions))
        target, repeats = next(pending)
        logs = deque(maxlen=4)
        with _process(cmd, cancelled, cwd=work) as proc:
            for line in proc.stderr:
                _check(cancelled)
                match = re.search(rb"(\d+)\.png done", line)
                if not match:
                    logs.append(line[-240:])
                    continue
                # Saving is parallel. Consume in timeline order and immediately
                # discard unneeded dense samples to bound scratch usage.
                file_id = int(match[1])
                position = first * factor + file_id - 1
                if position in needed:
                    ready.add(position)
                else:
                    (dst / f"{file_id:08d}.png").unlink(missing_ok=True)
                while target is not None and (target % factor == 0 or target in ready):
                    if target % factor:
                        path = dst / f"{target - first * factor + 1:08d}.png"
                        image = cv2.imdecode(np.fromfile(path, np.uint8), cv2.IMREAD_COLOR)
                        if image is None or image.shape[:2] != (h, w):
                            raise RuntimeError("RIFE produced an unreadable or incorrectly sized sample.")
                        raw = color.encode(image)
                        path.unlink()
                        ready.remove(target)
                    else:
                        raw = frames[target // factor]
                    for _ in repeats:
                        emit(raw)
                    target, repeats = next(pending, (None, None))
            if proc.wait() or target is not None:
                raise RuntimeError("RIFE interpolation failed. Check Vulkan and the v4.6 model. "
                                   + b"".join(logs).decode(errors="replace")[-520:])


def _sample(job, request, times, exe, model, folder, emit, cancelled, color):
    w, h = job["width"], job["height"]
    # One overlapping endpoint carries interpolation continuously across batches.
    max_inputs = max(4, min(48, (128 << 20) // (w * h * 3 // 2)))
    with closing(_source(job, request, times[0], cancelled, color)) as source:
        head = next(source, None)
        if head is None:
            raise RuntimeError("RIFE found no video frames inside the selected source range.")
        left, duration, raw = head
        frames, points, cursor = [raw], [], 0
        for right, length, current in source:
            stop = cursor
            while stop < len(times) and times[stop] < right:
                stop += 1
                if not stop % 4096:
                    _check(cancelled)
            mix = stop > cursor and times[stop - 1] > left and frames[-1] != current
            cut = mix and _cut(frames[-1], current, w, h, color.cv2, color.np)
            index = len(frames) - 1
            for sample in range(cursor, stop):
                t = times[sample]
                phase = (t - left) / (right - left) if mix and not cut and t > left else 0
                points.append((index, phase))
            cursor = stop
            if not cut:
                frames.append(current)
            if cut or len(frames) >= max_inputs or len(points) >= 180 or stop == len(times):
                _batch(frames, points, job, exe, model, folder, emit, cancelled, color)
                frames, points = [current], []
            if stop == len(times):
                return
            duration = length or (right - left)
            left = right
        if times[-1] > left + max(duration, 1000) + 1000:
            raise RuntimeError("Source video ended before the requested RIFE range. Check the clip trim.")
        points.extend((len(frames) - 1, 0.) for _ in range(cursor, len(times)))
        _batch(frames, points, job, exe, model, folder, emit, cancelled, color)


def render_rife(job, request, destination, cancelled, progress):
    """Write a complete lossless, silent prepass. The timeline retains source audio."""
    _check(cancelled)
    if not isinstance(destination, (str, os.PathLike)) or not destination:
        raise ValueError("Choose a RIFE intermediate output file.")
    target = Path(destination).resolve()
    times, exe, model = _validate(job, request, target)
    try:
        import cv2
        import numpy as np
    except ImportError as error:
        raise RuntimeError("RIFE requires OpenCV and NumPy in the Vector Motion runtime.") from error
    color = _Color(_source_color(job, request, cancelled), cv2, np)
    w, h, fps = job["width"], job["height"], request["fps"]
    with tempfile.TemporaryDirectory(prefix="rife-", dir=target.parent) as work:
        stage = Path(work) / "retimed.mkv"
        cmd = [request["ffmpeg"], "-hide_banner", "-loglevel", "error", "-nostdin",
               "-f", "rawvideo", "-pixel_format", "yuv420p", "-video_size", f"{w}x{h}",
               "-framerate", str(fps), *color.flags, "-i", "-", "-an", "-c:v", "ffv1", "-level", "3",
               "-threads", "4", "-pix_fmt", "yuv420p", *color.flags, str(stage)]
        written = 0
        with tempfile.TemporaryFile(dir=work) as log, _process(
                cmd, cancelled, stdin=subprocess.PIPE, stderr=log) as writer:
            def emit(raw):
                nonlocal written
                _check(cancelled)
                writer.stdin.write(raw)
                written += 1
                if progress:
                    progress(written / (len(times) + 1))
            try:
                _sample(job, request, times, exe, model, work, emit, cancelled, color)
                writer.stdin.close()
                status = writer.wait()
            except cv2.error as error:
                raise RuntimeError("RIFE frame conversion failed. Check the video and model output.") from error
            except BrokenPipeError:
                status = writer.wait()
            if status or written != len(times):
                log.seek(0)
                raise RuntimeError("RIFE lossless encoding failed. Check free disk space. "
                                   + log.read().decode(errors="replace")[-480:])
        probe = [request["ffprobe"], "-v", "error", "-select_streams", "v:0", "-count_packets",
                 "-show_entries", "stream=codec_name,pix_fmt,width,height,avg_frame_rate,nb_read_packets",
                 "-of", "json", str(stage)]
        with _process(probe, cancelled, stdout=subprocess.PIPE) as verify:
            report, _ = verify.communicate()
            try:
                stream = json.loads(report)["streams"][0] if not verify.returncode else {}
                rate = Fraction(stream.get("avg_frame_rate", "0"))
            except (IndexError, KeyError, TypeError, ValueError, ZeroDivisionError) as error:
                raise RuntimeError("RIFE prepass could not be verified by FFprobe.") from error
        if (stream.get("codec_name") != "ffv1" or stream.get("pix_fmt") != "yuv420p"
                or (stream.get("width"), stream.get("height")) != (w, h)
                or stream.get("nb_read_packets") != str(written)
                or rate != fps):
            raise RuntimeError("RIFE prepass did not match the requested frame count, size or frame rate.")
        _check(cancelled)
        os.replace(stage, target)
    if progress:
        progress(1.)
    return str(target)
