"""Video-only timing suggestions for paired blocking, in the chosen edit grid.

All intervals are inclusive and relative to the selected in-point. No source
pixels, filenames, audio, tags or identifying features leave this module.
"""
from __future__ import annotations

from bisect import bisect_right
from dataclasses import dataclass
from fractions import Fraction
import json
import ntpath
import os
from pathlib import Path
from statistics import median
import subprocess
import threading
import time


W, H = 64, 40
Y = W*H
SIZE = Y*3//2
# Local demuxers only. No scripts, image sequences, playlists or external URLs.
INPUT = ["-v", "error", "-protocol_whitelist", "file", "-format_whitelist",
         "mov,mp4,m4a,3gp,3g2,mj2,matroska,webm,avi,mpegts,mpeg,asf,flv,ogg,mxf",
         "-max_alloc", "268435456", "-max_pixels", "33554432", "-max_streams", "64",
         "-probesize", "8388608", "-analyzeduration", "4000000", "-threads", "2"]


def _local(path, tool=None):
    """Reject URLs, UNC/device paths and remote volumes before opening media."""
    def validate(name):
        drive, rest = ntpath.splitdrive(name)
        if (not name or "\0" in name or name.startswith(("//", "\\\\")) or ":" in rest
                or (drive and (len(drive) != 2 or not ntpath.isabs(name)))):
            raise ValueError("Choose an ordinary local video file.")
        if os.name == "nt":
            import ctypes
            root = Path(name).anchor or Path.cwd().anchor
            if ctypes.windll.kernel32.GetDriveTypeW(root) not in (2, 3, 5, 6):
                raise ValueError("Copy the video to a local drive first.")

    if not isinstance(path, (str, Path)):
        raise ValueError("Expected a local file.")
    validate(str(path))
    try:
        local = Path(path).resolve(strict=True)
        validate(str(local))
        if not local.is_file():
            raise ValueError("A regular local file is required.")
    except (OSError, RuntimeError):
        raise ValueError("The selected local file is missing or unavailable.") from None
    if tool and local.name.lower() not in (tool, tool+".exe"):
        raise ValueError("Choose the bundled FFmpeg and FFprobe executables.")
    return str(local)


def _check(cancelled):
    if cancelled():
        raise InterruptedError("Reference timing cancelled.")


def _run(command, limit, timeout, cancelled):
    """Bound both the duration and output, including while the child is silent."""
    _check(cancelled)
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    try:
        proc = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL, creationflags=flags)
    except OSError:
        raise RuntimeError("Could not start the bundled video tools.") from None
    data = bytearray()
    errors = []

    def drain():
        try:
            while len(data) <= limit:
                chunk = proc.stdout.read(min(65536, limit+1-len(data)))
                if not chunk:
                    return
                data.extend(chunk)
        except OSError as exc:
            errors.append(exc)

    reader = threading.Thread(target=drain, daemon=True)
    deadline = time.monotonic()+timeout
    try:
        reader.start()
        while reader.is_alive() or proc.poll() is None:
            _check(cancelled)
            if len(data) > limit or errors:
                raise RuntimeError("Unexpected video output. Choose a smaller local clip.")
            if time.monotonic() >= deadline:
                raise RuntimeError("Reference timing timed out. Try a shorter local clip.")
            try:
                proc.wait(timeout=.06)
            except subprocess.TimeoutExpired:
                continue
            reader.join(.06)
        _check(cancelled)
        if proc.returncode or errors or len(data) > limit:
            raise RuntimeError("Could not read the selected video interval with the bundled decoder.")
        return data
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()
        if reader.ident is not None:
            reader.join()
        proc.stdout.close()


def _sample(video, start_ms, duration_ms, fps, ffmpeg, ffprobe, cancelled):
    if type(fps) is not int or fps not in (24, 30, 60):
        raise ValueError("Choose 24, 30 or 60 fps.")
    if type(start_ms) is not int or not 0 <= start_ms <= 2**31-1:
        raise ValueError("Use a nonnegative in-point in milliseconds.")
    if type(duration_ms) is not int or not 1000 <= duration_ms <= 30000:
        raise ValueError("Choose between one and 30 seconds of video.")
    _check(cancelled)
    path = _local(video)
    decoder, probe = _local(ffmpeg, "ffmpeg"), _local(ffprobe, "ffprobe")
    info = _run([probe, *INPUT, "-select_streams", "V:0", "-show_entries",
                 "stream=index,width,height,start_time,duration,time_base:format=start_time",
                 "-of", "json", "-i", path], 65536, 10, cancelled)
    try:
        parsed = json.loads(info)
        track = parsed["streams"][0]
        index = int(track["index"])
        pixels = int(track["width"])*int(track["height"])
        begin = float(track.get("start_time", 0.))
        start = begin-float(parsed.get("format", {}).get("start_time", begin))
        duration = float(track.get("duration", "inf"))
        clock = Fraction(track["time_base"])
    except (KeyError, IndexError, ValueError, TypeError, ZeroDivisionError):
        raise ValueError("This file has no readable video stream.") from None
    if not 0 < pixels <= 33554432 or index < 0:
        raise ValueError("Use a local video up to 8K UHD.")
    if start_ms/1000. >= start+duration:
        raise ValueError("Choose an in-point before the last video frame ends.")
    if start_ms/1000. < start-.001:
        raise ValueError("The video stream begins later. Choose an in-point with a picture.")
    count = (duration_ms*fps+500)//1000
    # Seek to the preceding keyframe. Keep its preroll until the fps filter
    # selects the sample covering this instant, even inside a VFR hold.
    # Millisecond clocks can encode an exact 30 fps sample as 367 ms. A
    # half-clock allowance prevents a spurious drop/repeat every third frame.
    # Keep the original clock on streams with finer timestamps.
    correction = "settb=1/6000000,setpts=PTS-3000," if clock == Fraction(1, 1000) else ""
    filters = (f"{correction}fps=fps={fps}:start_time=0:round=up:eof_action=pass,"
               f"scale={W}:{H}:flags=area:out_range=full,format=yuv420p")
    cmd = [decoder, "-nostdin", "-hide_banner", "-xerror", *INPUT, "-ss", f"{start_ms/1000.:.3f}",
           "-noaccurate_seek", "-i", path, "-t", f"{duration_ms/1000.+.25:.3f}",
           "-map", f"0:{index}", "-an", "-sn", "-dn", "-filter_threads", "1",
           "-vf", filters, "-frames:v", str(count), "-fps_mode", "passthrough",
           "-c:v", "rawvideo", "-threads:v", "1", "-f", "rawvideo", "pipe:1"]
    raw = _run(cmd, count*SIZE, 10+duration_ms/750., cancelled)
    if len(raw) < 2*SIZE or len(raw) % SIZE:
        raise RuntimeError("Too few complete video pictures in this interval.")
    return raw, count


@dataclass
class _Change:
    frame: int
    average: float
    delta: float = 0.
    area: float = 0.
    chroma: float = 0.
    color: float = 0.
    energy: float = 0.
    pan: bool = False
    dark: bool = False
    flash: bool = False

    @property
    def boundary(self):
        return self.delta+.38*self.chroma+24.*self.color


def _histogram(plane):
    # Average two interleaved sets of bins to soften quantization flicker.
    result = [0]*33
    for value in plane:
        result[value//16] += 1
        result[16+(value+8)//16] += 1
    return result


def _difference(a, b):
    return sum(abs(x-y) for x, y in zip(a, b))


def _camera_shift(a, b):
    # Broad image translations can look like bursts. Check a sparse grid
    # against nearby positions before treating them as local action.
    grid = range(6, W-6, 5)
    rows = range(6, H-6, 5)
    points = [y*W+x for y in rows for x in grid]
    base = sum(abs(a[k]-b[k]) for k in points)
    if base < len(points)*8:
        return False
    for dx, dy in ((1, 0), (0, 1), (1, 1), (1, -1)):
        for offset in (1, -1, 2, -2, 4, -4, 6, -6):
            shift = (dx+dy*W)*offset
            if sum(abs(a[k]-b[k+shift]) for k in points) < base*.43:
                return True
    return False


def _measure(raw, cancelled):
    events = []
    previous = previous_chroma = histogram = None
    for i in range(len(raw)//SIZE):
        if i % 12 == 0:
            _check(cancelled)
        frame = raw[i*SIZE:(i+1)*SIZE]
        current, chroma = frame[:Y], frame[Y:]
        mean = sum(current)/Y
        dark = mean < 22 and sum(v <= 14 for v in current) > .965*Y
        white = mean > 232 and sum(v >= 238 for v in current) > .965*Y
        event = _Change(i, mean, dark=dark, flash=white)
        if previous is not None:
            difference = [abs(v-u) for v, u in zip(current, previous)]
            event.delta = sum(difference)/Y
            event.area = sum(v > 12 for v in difference)/Y
            event.chroma = _difference(chroma, previous_chroma)/len(chroma)
            if (event.delta <= 1.05 and event.area <= .005 and event.chroma <= 1.1
                    and (dark, white) == (events[-1].dark, events[-1].flash)):
                # Hold against the last distinct drawing to avoid hiding
                # a slow cumulative fade behind a series of near duplicates.
                continue
            bias = round(mean-events[-1].average)
            if abs(bias) > 1:
                difference = [abs(v-u-bias) for v, u in zip(current, previous)]
            tiles = []
            for row in range(0, Y, W*8):
                for x in range(0, W, 8):
                    first = row+x
                    tiles.append(sum(sum(difference[k:k+8]) for k in range(first, first+8*W, W))/64.)
            high = sum(sorted(tiles)[-7:])/7.
            event.energy = .55*high+.45*sum(difference)/Y
            if event.area > .29 and event.delta > 8.:
                event.pan = _camera_shift(previous, current)
        bins = _histogram(current)
        if previous is not None:
            event.color = _difference(histogram, bins)/(4.*Y)
        previous, previous_chroma, histogram = current, chroma, bins
        events.append(event)
    return events


def _ranges(values):
    result = []
    for n in sorted(values):
        if not result or n > result[-1][1]+1:
            result.append([n, n])
        else:
            result[-1][1] = n
    return result


def _separated(peaks, gap, maximum):
    chosen = []
    for strength, frame in sorted(peaks, key=lambda pair: (-pair[0], pair[1])):
        if all(abs(frame-other) >= gap for other, _ in chosen):
            chosen.append((frame, strength))
            if len(chosen) >= maximum:
                break
    return sorted(chosen)


def _transitions(raw, changes, count, fps, cancelled):
    """Remove blank intervals, flashes and likely dissolves before ranking."""
    dark, excluded, holds = set(), set(), []
    for j, e in enumerate(changes):
        end = changes[j+1].frame if j+1 < len(changes) else count
        if e.dark:
            dark.update(range(e.frame, end))
        elif not e.flash and end-e.frame >= max(3, round(fps*.125)):
            holds.append([e.frame, end-1])
        if e.dark or e.flash:
            excluded.update(range(e.frame, min(count, end+1)))

    def picture(event):
        first = event.frame*SIZE
        return raw[first:first+Y]

    dissolve = set()
    for j in range(1, len(changes)-1):
        if j % 16 == 0:
            _check(cancelled)
        left, e, right = changes[j-1:j+2]
        if e.frame in excluded or right.frame in excluded:
            continue
        if min(e.delta, right.delta) < 2.5:
            continue
        if right.frame-e.frame > round(.1*fps):
            continue
        direct = _difference(picture(left), picture(right))/Y
        # A one-drawing exposure spike often has two strong cut scores.
        if (min(e.delta, right.delta) > 20. and min(e.area, right.area) > .42
                and direct < .29*min(e.delta, right.delta)
                and abs(e.average-left.average) > 14.):
            excluded.update(range(e.frame, right.frame+1))
        elif (direct > .94*(e.delta+right.delta)
              and min(e.delta, right.delta) > .4*max(e.delta, right.delta)
              and (max(e.area, right.area) > .35 or abs(right.average-left.average) > 6.)):
            dissolve.add(j)
    for begin, end in _ranges(dissolve):
        if end > begin:
            excluded.update(range(changes[begin].frame, changes[end+1].frame+1))
    return dark, excluded, holds


def _cuts(changes, excluded, fps):
    candidates = []
    for j, e in enumerate(changes[1:], 1):
        if e.frame in excluded or e.pan:
            continue
        neighbors = [x.boundary for x in changes[max(1, j-5):j+6]
                     if x.frame != e.frame and x.frame not in excluded and abs(x.frame-e.frame) <= fps*.28]
        background = median(neighbors) if neighbors else 0.
        # A large silhouette sweeping across a static background may change
        # more luma than a real cut. Look for a change in palette or coverage.
        broad = (e.area > .69 and e.delta > 30. and (e.area > .76 or e.delta > 48.)
                 and (e.color > .21 or e.chroma > 18.))
        different = (e.color > .36 and e.area > .45) or e.chroma > 26.
        rupture = e.boundary > max(28., background*1.55+4.)
        hue = e.chroma > max(24., .95*background+8.)
        composition = e.area > .8 and e.delta > 35. and rupture
        if hue or composition or (broad and (rupture or e.area > .76)) or (different and rupture):
            candidates.append((e.boundary/(18.+background), e.frame))
    return _separated(candidates, max(2, round(fps*.10)), 90)


def _bursts(changes, excluded, cuts, count, fps):
    skip = set(excluded)
    for n, _ in cuts:
        radius = max(1, round(fps*.063))
        skip.update(range(n-radius, n+radius+1))
    boundaries = sorted(skip)
    usable = [e for e in changes[1:] if e.frame not in skip and not e.pan]
    candidates = []
    for j, e in enumerate(usable):
        if e.energy < 4. or e.delta < .75:
            continue
        # Rank local peaks, without treating 30→60 cadence repeats as a
        # second score. Never normalize one shot against a neighboring shot.
        section = bisect_right(boundaries, e.frame)
        nearby = [x.energy for x in usable[max(0, j-7):j+8]
                  if x.frame != e.frame and abs(x.frame-e.frame) <= .28*fps
                  and bisect_right(boundaries, x.frame) == section]
        base = median(nearby) if nearby else 0.
        if e.energy < base*1.15+1.:
            continue
        lift = (e.energy-base)/(e.energy+4.)
        absolute = e.energy/(e.energy+23.)
        strength = .67*absolute+.33*lift
        candidates.append((round(strength, 4), e.frame))
    return _separated(candidates, (fps+4)//5, min(90, (count*4+fps-1)//fps))


def analyze(video, start_ms, duration_ms, fps, ffmpeg, ffprobe, cancelled=lambda: False):
    """Suggest visual timing marks only. No actor, contact or pose inference.

    Raises InterruptedError on cancellation, ValueError on invalid inputs and
    RuntimeError on bounded decoder failure. Frame zero is the requested start.
    """
    raw, requested = _sample(video, start_ms, duration_ms, fps, ffmpeg, ffprobe, cancelled)
    count = len(raw)//SIZE
    changes = _measure(raw, cancelled)
    dark, transitions, holds = _transitions(raw, changes, count, fps, cancelled)
    cuts = _cuts(changes, transitions, fps)
    peaks = _bursts(changes, transitions, cuts, count, fps)
    _check(cancelled)
    warnings = []
    if count < requested:
        warnings.append(f"Only {count} of {requested} requested pictures were available.")
    if any(e.pan for e in changes):
        warnings.append("Broad camera shifts can mask action. Review the suggested timing.")
    if not peaks:
        warnings.append("No distinct motion bursts were found. Choose a more active interval.")
    return {"bursts": [{"frame": i, "strength": score} for i, score in peaks],
            "cuts": [i for i, _ in cuts], "sampled": count, "repeats": count-len(changes),
            "holds": holds, "dark": _ranges(dark), "transitions": _ranges(transitions-dark),
            "warnings": warnings}
