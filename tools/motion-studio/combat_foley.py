"""Offline, sample-aligned fight effects. Original filtered noise, no recorded assets.

Contact is gated by the same solved reach/drift check as the on-screen glints.
Motion and cloth follow the actual swing even when a strike is withheld.
"""
from __future__ import annotations

from array import array
from math import cos, dist, exp, isfinite, pi, sin, sqrt
import os
from pathlib import Path
from random import Random
import sys
import tempfile
import wave

from combat_camera import confirmed_impact


RATE = 48000
_IMPACTS = ("body", "block", "metal")
_MOVES = ("jab", "cross", "hook", "kick", "air_kick", "slash")


def _clip(x, low, high):
    return low if x < low else high if x > high else x


def _number(x):
    return type(x) in (float, int) and -1.e6 < x < 1.e6 and isfinite(x)


def _pan(pair, point):
    # The actors can travel far from the stage origin. Follow their shared
    # center instead of dropping a fighter entirely out of one speaker.
    a, b = pair[0]["pelvis"][0], pair[1]["pelvis"][0]
    if not all(isfinite(v) for v in (a, b, point[0])):
        raise ValueError("Expected finite stage coordinates.")
    return _clip((point[0]-.5*(a+b))/max(1.1, abs(a-b)), -.73, .73)


def _movement(frames, fps, e, previous):
    """Locate the speed-weighted center of the attacking limb's outward sweep."""
    n, a, move = e["frame"], e["actor"], e["move"]
    joint = "tip" if move == "slash" else ("toe." if "kick" in move else "hand.") + e["side"]
    span = .19 if move == "slash" else .17 if "kick" in move else .12
    start = max(0, previous+1, n-round(fps*span))
    if start >= n:
        return None
    path = [frames[i][a][joint] for i in range(start, n+1)]
    speeds = [dist(p, q)*fps for p, q in zip(path, path[1:])]
    if not all(isfinite(v) for v in speeds):
        raise ValueError("Non-finite strike path.")
    peak = max(speeds)
    if peak < 1.2:
        return None
    weights = [v*v for v in speeds]
    at = start + sum((i+.5)*w for i, w in enumerate(weights))/sum(weights)
    return at, min(peak, 36.), _pan(frames[start], path[0]), _pan(frames[n], path[-1])


def _scuffs(frames, fps, contacts, drift):
    """Soft boot movement on plant frames clear of both hits and misses."""
    if not contacts:
        return []
    busy = [False]*len(frames)

    def reserve(n, seconds):
        span = int(seconds*fps)
        for i in range(max(0, n-span), min(len(frames), n+span+1)):
            busy[i] = True

    for e in contacts:
        reserve(e["frame"], .132)
        if e["move"] == "air_kick":
            for key in ("launch", "landing"):
                reserve(e[key], .14)

    steps = []
    for actor in (0, 1):
        for side in ("L", "R"):
            toe, heel, ankle = ("toe."+side, "heel."+side, "ankle."+side)
            soles = [min(pair[actor][toe][2], pair[actor][heel][2]) for pair in frames]
            last, peak = None, 0.
            for n, z in enumerate(soles):
                if z > .035:
                    peak = max(z, peak)
                    continue
                start, lift = last, peak-.034
                last, peak = n, 0.
                if (start is None or busy[n] or z < .031 or lift < .023
                        or n+1 == len(frames) or not .031 <= soles[n+1] <= .035):
                    continue
                if drift is not None and not (_number(drift[n]) and 0 <= drift[n] < 12.):
                    continue
                boot = frames[n][actor][ankle]
                reach = dist(boot[:2], frames[start][actor][ankle][:2])
                if reach < .085:
                    continue
                # Avoid doubling two nearly simultaneous re-plants. Prioritize
                # the larger step when both actors land in the same instant.
                weight = min(1., reach/.44)*.65+min(1., lift/.14)*.35
                pan = round(_pan(frames[n], boot), 4)
                steps.append(dict(kind="scuff", move="step", actor=actor, contact=n,
                                  frame=n, sample=n*(RATE//fps), side=side,
                                  gain=round(.042+.078*weight, 5), pan=pan, end_pan=pan))
    chosen = []
    for event in sorted(steps, key=lambda e: -e["gain"]):
        if not busy[event["frame"]]:
            chosen.append(event)
            reserve(event["frame"], .112)
    return chosen


def _events(plan, solution, drift):
    fps, count = plan["fps"], plan["frames"]
    frames, contacts = solution["frames"], solution["report"]["contacts"]
    if (type(fps) is not int or fps not in (24, 30, 60) or type(count) is not int
            or not fps <= count <= fps*30 or len(frames) != count):
        raise ValueError("Expected one to thirty seconds of matching 24/30/60 fps poses.")
    if drift is not None and len(drift) != count:
        raise ValueError("Expected one combined drift measurement per frame.")
    beats = {b["frame"]: b for b in plan["beats"]}
    if len(beats) != len(plan["beats"]) or len(contacts) != len(beats) or len(beats) > 181:
        raise ValueError("Expected one solved contact per beat.")

    events, suppressed = [], []
    previous = -1
    for e in sorted(contacts, key=lambda item: item["frame"]):
        n, actor, move = e["frame"], e["actor"], e["move"]
        beat = beats.get(n)
        if (type(n) is not int or not previous < n < count or not beat
                or type(actor) is not int or actor not in (0, 1) or move not in _MOVES
                or e["response"] not in ("hit", "block", "evade", "dodge")
                or e["side"] not in ("L", "R") or beat.get("side", "R") != e["side"]
                or any(beat[k] != e[k] for k in ("move", "actor", "response"))):
            raise ValueError("The supplied fight plan and solution do not agree.")
        power = beat.get("power", 1.)
        if not _number(power) or not .5 <= power <= 1.5:
            raise ValueError("Invalid strike power.")
        sample = n*(RATE//fps)
        base = dict(actor=actor, move=move, contact=n)

        def schedule(kind, at, gain, pan, end=None):
            events.append(dict(base, kind=kind, frame=round(at*fps/RATE), sample=at,
                               gain=round(gain, 5), pan=round(pan, 4),
                               end_pan=round(end if end is not None else pan, 4)))

        motion = _movement(frames, fps, e, previous)
        previous = n
        speed = motion[1] if motion else 0.
        weight = (.59+.41*power)*_clip(.76+speed*.026, .76, 1.13)
        mm = drift[n] if drift is not None else 0.
        error = e.get("error_mm")
        verified = (_number(error) and error >= 0 and _number(mm)
                    and confirmed_impact(e, mm))
        if verified:
            if move == "slash" and e["response"] == "block":
                kind, gain = "metal", .68
            elif e["response"] == "block":
                kind, gain = "block", .56
            else:
                kind, gain = "body", .74
            if "kick" in move:
                gain *= 1.06
            schedule(kind, sample, gain*weight, _pan(frames[n], e["actual"]))
        elif e["response"] in ("block", "hit"):
            suppressed.append(n)

        if motion:
            at, speed, left, right = motion
            strength = min(1., speed/(17. if move == "slash" else 11.))
            gain = (.05 + .108*strength)*weight*(.86 if e["response"] in ("hit", "block") else 1.16)
            if move == "slash" or "kick" in move:
                gain *= 1.2
            anchor = round(at*RATE/fps)
            schedule("air", anchor, gain, left, right)
            events[-1]["speed_mps"] = round(speed, 3)
            # A softer, shorter fabric stroke as the shoulder/hip loads.
            lead = max(0, round(at)-max(1, round(.108*fps)))
            ending = min(n, lead+max(1, round(.07*fps)))
            region = ("hip." if "kick" in move else "shoulder.") + e["side"]
            start = frames[lead][actor][region]
            travel = dist(start, frames[ending][actor][region])
            if lead and travel > .035:
                schedule("rustle", lead*(RATE//fps), .058*min(1., travel/.16)*weight,
                         _pan(frames[lead], start))
        if move == "air_kick":
            for kind in ("launch", "landing"):
                touch = e[kind]
                flight = touch + (1 if kind == "launch" else -1)
                if not 0 <= touch < count or not 0 <= flight < count:
                    raise ValueError("Airborne event lies outside the take.")
                if drift is not None and not (_number(drift[touch]) and 0 <= drift[touch] < 12.):
                    continue
                body = frames[touch][actor]
                key = min(("toe.L", "toe.R", "heel.L", "heel.R"), key=lambda k: body[k][2])
                lift = frames[flight][actor][key][2]-body[key][2]
                if .031 <= body[key][2] <= .035 and lift > .002:
                    amount = (.235 if kind == "launch" else .49)*weight
                    schedule(kind, touch*(RATE//fps), amount, _pan(frames[touch], body[key]))
    events.extend(_scuffs(frames, fps, contacts, drift))
    return sorted(events, key=lambda item: item["sample"]), suppressed


def _band(out, rng, gain, hz, width, decay, attack, *, delay=0., shift=1., sweep=False):
    """A damped noise band. Times in ms. Both poles stay inside the unit circle."""
    start = round(delay*48)
    stop = len(out) if sweep else min(len(out), start+round(decay*5.3*48))
    x1 = x2 = y1 = y2 = 0.
    sustain = rise = 1.
    release = exp(-1./(48*decay))
    onset = exp(-1./(48*attack))
    noise = rng.random
    variation = rng.uniform(.89, 1.11)
    # Update the filter every 2 ms. The two-sample difference rejects DC and
    # attenuates brittle noise close to Nyquist. No pitched oscillator.
    for begin in range(start, stop, 96):
        progress = (begin-start)/max(1, stop-start)
        if sweep:
            envelope = sin(pi*progress)**2
            pitch = 1.+(shift-1.)*envelope
        else:
            pitch = shift+(1.-shift)*sustain
        frequency = hz*variation*pitch
        r = exp(-pi*width*pitch/RATE)
        feedback, memory = 2*r*cos(2*pi*frequency/RATE), r*r
        feed = gain*sqrt(1.-memory)
        if sweep:
            # Interpolate the dynamic envelope to avoid zipper noise.
            next_env = sin(pi*min(1., progress+96/(stop-start)))**2
            delta = (next_env-envelope)/96
        for i in range(begin, min(begin+96, stop)):
            x = noise()-.5
            y = feed*(x-x2)+feedback*y1-memory*y2
            x1, x2, y1, y2 = x, x1, y, y1
            if sweep:
                out[i] += y*envelope
                envelope += delta
            else:
                out[i] += y*sustain*(1.-rise)
                sustain *= release
                rise *= onset


def _effect(event):
    """Build a bounded mono component. Return the local sample anchor and pressure."""
    kind, move = event["kind"], event["move"]
    layer = ("air", "rustle", "body", "block", "metal", "landing", "launch", "scuff").index(kind)
    # Anchor variation to source time so the same impact survives an FPS change.
    variant = (_MOVES+("step",)).index(move)+11*event["actor"]+23*layer+193*event["sample"]
    rng = Random(variant)
    if kind in ("air", "rustle"):
        blade = move == "slash"
        if kind == "rustle":
            out = [0.]*rng.randint(3200, 5400)
            _band(out, rng, .74, 530., 380., 1., 1., shift=1.35, sweep=True)
            _band(out, rng, .51, 1480., 1050., 1., 1., shift=1.57, sweep=True)
        else:
            speed = event["speed_mps"]
            length = .22 if blade else .184 if "kick" in move else .133
            out = [0.]*round(length*RATE*rng.uniform(.92, 1.07))
            # A blade's narrow leading edge hisses above the wake. A limb
            # displaces more air and has a broader, darker low-frequency peak.
            pitch = _clip(1.24+speed*.056, 1.33, 2.36)
            _band(out, rng, .70 if blade else 1., 167., 135., 1., 1., shift=pitch, sweep=True)
            _band(out, rng, .84 if blade else .56, 570. if blade else 391., 300.,
                  1., 1., shift=pitch, sweep=True)
            _band(out, rng, .38 if blade else .21, 1380., 820., 1., 1., shift=pitch, sweep=True)
        anchor = len(out)//2
    else:
        anchor = 0
        out = [0.]*(14400 if kind == "metal" else 10800)
        if kind == "metal":
            # Inharmonic, differently damped steel modes excited by a short
            # contact burst. A pair of wider scuffs masks any steady whistle.
            _band(out, rng, 1., 2480., 1450., 8., .26)
            _band(out, rng, .83, 545., 277., 13., .5)
            _band(out, rng, .62, 4160., 1780., 17., .47)
            for hz, width, gain, tail in ((879., 79., .56, 40.), (1421., 51., .53, 61.),
                                           (2241., 115., .55, 48.), (3268., 139., .43, 36.),
                                           (4820., 157., .24, 31.)):
                _band(out, rng, gain, hz, width, tail, .7, delay=rng.uniform(.25, 1.9))
        elif kind == "block":
            _band(out, rng, 1.04, 316., 205., 19., .87, shift=.56)
            _band(out, rng, .78, 845., 462., 12., .53)
            _band(out, rng, 1.12, 2540., 1390., 6.3, .25)
            _band(out, rng, .50, 1190., 920., 15., .86, delay=rng.uniform(3., 6.))
        elif kind == "body":
            heavy = "kick" in move
            _band(out, rng, 1.36, 132. if heavy else 165., 102., 41., .88, shift=.58)
            _band(out, rng, .84, 358., 253., 24., 1.12, shift=.59)
            _band(out, rng, .76, 672., 536., 16., .62)
            _band(out, rng, 1.13, 2270., 1470., 5.8, .25)
            _band(out, rng, .33, 1420., 950., 18., .65, delay=rng.uniform(4., 9.))
            if move == "slash":
                _band(out, rng, .49, 3780., 1150., 19., .39)
        elif kind in ("launch", "scuff"):
            # The sole drags across the floor before it releases. Individual
            # grains stagger along the stroke, distinct from a heel strike.
            _band(out, rng, .9, 265., 190., 24., 1.9, shift=.67)
            _band(out, rng, .73, 812., 555., 22., 3.1, shift=1.28)
            _band(out, rng, .54, 1580., 935., 15., 1.3, delay=5.)
            for t in (8., 18., 29., 40.):
                _band(out, rng, .33, 2080., 1190., 5., .52, delay=t+rng.uniform(0., 3.4))
            if kind == "launch":
                _band(out, rng, .75, 186., 123., 33., 2., delay=.7)
        else:
            # A lower heel thud and a lighter, staggered sole scrape.
            _band(out, rng, 1.16, 117., 76., 37., 1.3, shift=.71)
            _band(out, rng, .65, 384., 214., 23., .65)
            _band(out, rng, .52, 1760., 825., 12., .34)
            _band(out, rng, .55, 724., 318., 24., 1.7, delay=rng.uniform(10., 18.))
    return anchor, out


def _place(left, right, event, level=1.):
    anchor, src = _effect(event)
    scale = 1.24 if event["kind"] == "metal" else 1.52
    gain = event["gain"]*scale/max(1.e-8, max(src), -min(src))
    offset = event["sample"]-anchor
    # Linear interpolation between equal-power endpoints. The swing spans
    # the measured pan before the peak, then releases at its final position.
    p, q = event["pan"], event["end_pan"]
    a, b = (p+1.)*pi*.25, (q+1.)*pi*.25
    # Leave encoder headroom without flattening the transient itself.
    # Gain reduction applies to the entire layer, never to the earlier mix.
    level_peak = max(cos(a), sin(a), cos(b), sin(b))*level*event["gain"]*scale
    if level_peak > .51:
        excess = level_peak-.51
        gain *= (.51+.19*excess/(.19+excess))/level_peak
    lg, rg = gain*cos(a), gain*sin(a)
    stop = max(1, round(.78*len(src)))
    dl, dr = (gain*cos(b)-lg)/stop, (gain*sin(b)-rg)/stop
    soft = direct = 0.
    # Low-level asymmetric early reflections give width without delaying
    # the direct transient. Reflections decay before the next contact.
    le, re = 517, 839
    for i, sample in enumerate(src):
        if i < stop:
            lg += dl
            rg += dr
        j = offset+i
        if j < 0:
            continue
        if j >= len(left):
            break
        if i > len(src)-192:
            sample *= (len(src)-1-i)/191
        direct += .65*(sample-direct)
        left[j] += direct*lg
        right[j] += direct*rg
        soft += .27*(direct-soft)
        if j+le < len(left):
            left[j+le] += .095*soft*rg
        if j+re < len(right):
            right[j+re] += .075*soft*lg


def _check(cancelled):
    if cancelled is not None and cancelled():
        raise InterruptedError("Fight sound generation cancelled.")


def _pcm(left, right, level, cancelled=None):
    """Stereo-linked soft knee, edge fades and exact PCM statistics."""
    pcm = array("h", [0])*(2*len(left))
    high = energy = 0
    for i, (x, y) in enumerate(zip(left, right)):
        if i % 8192 == 0:
            _check(cancelled)
        if not (x or y):
            continue
        gain = level
        if i < 96:
            gain *= i/96
        if len(left)-1-i < 384:
            gain *= (len(left)-1-i)/384
        peak = max(abs(x), abs(y))*gain
        if peak > .69:
            excess = peak-.69
            gain *= (.69+.19*excess/(.19+excess))/peak
        a, b = round(x*gain*32767), round(y*gain*32767)
        pcm[i*2], pcm[i*2+1] = a, b
        high = max(high, abs(a), abs(b))
        energy += a*a+b*b
    if sys.byteorder == "big":
        pcm.byteswap()
    return pcm, high/32768, sqrt(energy/len(pcm))/32768


def write_foley(path, plan, solution, drift=None, level=1.0, *, cancelled=None):
    """Write an original 48 kHz stereo PCM16 track next to the rendered take.

    Inputs are an editable plan, its solved frames and optional per-frame
    combined rig drift in millimetres. Level in [0, 2] precedes
    per-layer peak protection and stereo-linked limiting. Zero produces
    a silent file. Returns an event sheet with zero-based frame/sample indices.
    """
    _check(cancelled)
    path = Path(path)
    if path.suffix.lower() != ".wav":
        raise ValueError("Choose a .wav output for fight sounds.")
    if not _number(level) or not 0 <= level <= 2.:
        raise ValueError("Fight sound level must be between zero and two.")
    events, suppressed = _events(plan, solution, drift)
    count = plan["frames"]*(RATE//plan["fps"])
    if level and events:
        left = array("f", [0.])*count
        right = array("f", [0.])*count
        for event in events:
            _check(cancelled)
            _place(left, right, event, level)
        pcm, peak, rms = _pcm(left, right, level, cancelled)
    else:
        pcm, peak, rms = array("h", [0])*(2*count), 0., 0.
        events = []
    path.parent.mkdir(parents=True, exist_ok=True)
    target = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, suffix=".wav", delete=False) as raw:
            target = raw.name
            with wave.open(raw, "wb") as track:
                track.setparams((2, 2, RATE, count, "NONE", "not compressed"))
                track.writeframes(pcm)
        _check(cancelled)
        os.replace(target, path)
        target = None
    finally:
        if target is not None:
            Path(target).unlink(missing_ok=True)
    return dict(sample_rate=RATE, channels=2, samples=count, level=level,
                peak=round(peak, 6), rms=round(rms, 6), events=events,
                impacts=sum(e["kind"] in _IMPACTS for e in events), suppressed=suppressed)
