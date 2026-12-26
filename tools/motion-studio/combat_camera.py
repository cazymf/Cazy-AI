"""Action framing in metres. No Blender dependency and no changes to pose timing.

Project frames are zero based. Shots are half-open and every cut has its own
camera. A fixed two-shot is always available for judging spacing and contact.
"""
from math import cos, sin, radians, sqrt, exp

SHOTS = ("auto", "keep", "wide", "orbit", "low", "close", "high", "follow")
ASPECT = 16 / 9
SENSOR = 36.0


def confirmed_impact(event, drift_mm=0.):
    """Suppress glints on misses, off-body targets and unverified rig reach."""
    error = event.get("error_mm")
    return (event["response"] in ("hit", "block") and error is not None
            and "hit_body_gap_mm" not in event and 0 <= drift_mm < 12. - error)


def _add(a, b):
    return tuple(x + y for x, y in zip(a, b))


def _scale(a, k):
    return tuple(x * k for x in a)


def _dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def _sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def _unit(a):
    return _scale(a, 1.0 / max(1.e-8, sqrt(_dot(a, a))))


def _mix(a, b, x):
    return _add(_scale(a, 1.0 - x), _scale(b, x))


def _smooth(x):
    x = min(1., max(0., x))
    return x * x * (3 - 2 * x)


def _basis(yaw, pitch, roll):
    a, p, r = map(radians, (yaw, pitch, roll))
    right = (cos(a), -sin(a), 0.)
    forward = (sin(a)*cos(p), cos(a)*cos(p), -sin(p))
    up = (sin(a)*sin(p), cos(a)*sin(p), cos(p))
    return (_add(_scale(right, cos(r)), _scale(up, sin(r))),
            _add(_scale(up, cos(r)), _scale(right, -sin(r))), forward)


def project(camera, point):
    """Normalized x, y from bottom-left, and positive depth in front of lens."""
    r, u, f = _basis(*camera["angles"])
    v = _sub(point, camera["eye"])
    z = _dot(f, v)
    size = camera.get("ortho") or SENSOR * max(z, 1.e-5) / camera["lens"]
    return (.5 + _dot(v, r)/size, .5 + ASPECT*_dot(v, u)/size, z)


def _segments(plan, locked):
    """Cut in preparation or recovery, leaving the actual contact intact."""
    n, fps = plan["frames"], plan["fps"]
    beats = sorted(plan["beats"], key=lambda b: b["frame"])
    if not beats or any(b.get("shot", "auto") not in SHOTS for b in beats):
        raise ValueError("Choose a valid shot for each contact.")
    if locked:
        return [dict(first=0, end=n, kind="locked", actor=0, at=0)]
    shots = []
    for i, b in enumerate(beats):
        when, actor = b["frame"], b["actor"]
        mode = b.get("shot", "auto")
        if mode == "keep" and shots:
            continue
        start = 0 if not shots else max((beats[i-1]["frame"] + when + 1)//2,
                                        when - round(.27 * fps))
        if shots and b["move"] == "air_kick":
            start = max(beats[i-1]["frame"] + 1, when - round(.56 * fps))
        if mode in ("auto", "keep"):
            if not shots:
                mode = "wide"
            else:
                prev = shots[-1]
                # Avoid a cut on every jab of a fast combination.
                end_beat = i == len(beats)-1
                emphasis = b["move"] in ("kick","air_kick") or (end_beat and b["response"] == "hit")
                if start - prev["first"] < round((.36 if emphasis else .46)*fps) or n-start < round(.29*fps):
                    continue
                if b["move"] in ("kick","air_kick"):
                    mode = "low"
                elif b["response"] == "hit":
                    mode = "close" if prev["kind"] != "close" else "follow"
                elif b["move"] == "slash":
                    mode = "orbit" if actor == 1 else "low"
                elif b["response"] == "dodge":
                    mode = "high" if not end_beat else "follow"
                else:
                    mode = "follow" if len(shots) % 2 else "orbit"
                if mode == prev["kind"]:
                    mode = "wide" if mode != "wide" else "orbit"
        if shots:
            shots[-1]["end"] = start
        shots.append(dict(first=start, end=n, kind=mode, actor=actor, at=when))
    return shots


def _view(shot, u, punch):
    side = 1 if shot["actor"] == 0 else -1
    # Yaw remains on the audience side of the line of action.
    kind = shot["kind"]
    if kind == "locked":
        return (0, 5, 0), 50., 1.
    if kind == "wide":
        return ((-17 + 16*u)*side, 6 - 5*u, -1.2*side), 43., 1.07 - .07*u
    if kind == "orbit":
        return ((31 - 55*u)*side, 8 - 7*u, (1.8 - 3.0*u)*side), 31., 1.05 - .04*u
    if kind == "low":
        return ((11 - 21*u)*side, -6 + 4*u, (2.8 - 4.5*u)*side), 28., 1.02 + .04*u
    if kind == "high":
        return ((-27 + 14*u)*side, 23 - 14*u, 3.4*side), 40., 1.08 - .08*u
    if kind == "close":
        return ((29 - 12*u)*side, 2 - 7*u, -2.5*side), 51., 1.09 - .065*u - .024*punch
    return ((-29 + 10*u)*side, 1 + 4*u, (2 - 3*u)*side), 36., 1.04 - .03*punch


def _interest(pair, target, full):
    root = _mix(pair[0]["pelvis"], pair[1]["pelvis"], .5)
    head = _mix(pair[0]["head"], pair[1]["head"], .5)
    if full:
        center = (root[0], root[1], .84)
    else:
        center = _mix(root, head, .74)
    return _mix(center, target, .055 if full else .20) if target is not None else center


def _points(pair, target, full, swords):
    # Include the silhouette above the cranium and below the soles, not just
    # the bone pivots. In a waist shot the contact still has to stay visible.
    for actor in pair:
        for axis in ((0, 0, .205), (.14, 0, .13), (-.14, 0, .13)):
            yield _add(actor["head"], axis)
        for key, val in actor.items():
            if (not full and key.startswith(("knee", "hip", "ankle", "heel", "toe", "pelvis", "spine"))):
                continue
            if not swords and key == "tip":
                continue
            yield val
            if key.startswith(("toe", "heel")):
                yield _add(val, (0., 0., -.045))
    if target is not None:
        yield target


def _smoothed(items, radius):
    if radius is None:
        center = [sum(t)/len(t) for t in zip(*items)]
        return [tuple(center)] * len(items)
    result = []
    for i in range(len(items)):
        w, center = 0., (0., 0., 0.)
        for j in range(max(0, i-radius), min(len(items), i+radius+1)):
            weight = (radius+1-abs(i-j))**2
            w += weight
            center = _add(center, _scale(items[j], weight))
        result.append(_scale(center, 1/w))
    return result


def _show_miss(frames, shot, events, centers, turns, fps):
    """Prefer an open sightline past the head on automatic hand misses."""
    samples = []
    start = shot["first"]
    for e in events:
        if e["response"] != "dodge" or e["move"] not in ("jab","cross","hook"):
            continue
        n, a = e["frame"], e["actor"]
        for i in range(max(start,n-round(fps*.067)), min(shot["end"],n+round(fps*.10)+1)):
            h = frames[i][a]["hand."+e["side"]]
            q = frames[i][1-a]["head"]
            samples.append((turns[i-start][0], _sub(h,q), _sub(_mix(h,q,.5),centers[i-start])))
    if not samples:
        return

    def score(change):
        # Approximate the viewing ray through the pair before the exact
        # frustum fit. The same adjustment applies to the entire shot.
        minimum = .235
        for (yaw, pitch, _), delta, offset in samples:
            front = _basis(yaw+change, pitch, 0)[2]
            ray = _unit(_add(_scale(front, 3.8),offset))
            gap = sqrt(max(0., _dot(delta,delta)-_dot(delta,ray)**2))
            minimum = min(minimum, gap)
        return minimum-.0007*abs(change)

    shifts = (0., -12., 12., -24., 24., -38., 38.)
    angle = max((a for a in shifts if all(abs(t[0][0]+a) <= 54. for t in turns)), key=score)
    if angle:
        for i, ((yaw,pitch,roll),lens,scale) in enumerate(turns):
            turns[i] = ((yaw+angle,pitch,roll),lens,scale)


def _cross_step(frames, shot, move, i, fps):
    """Lay the lateral step across the picture, leaving both soles visible."""
    a, n = move["actor"], move["frame"]
    body = frames[n][1-a]
    dy = body["pelvis"][1]-frames[move["step_start"]][1-a]["pelvis"][1]
    # Looking along a slipping punch can make a clean miss look like a hit.
    # Turn towards the open wedge between the glove and the defender.
    gap = _sub(body["head"], move["actual"])
    side = -1 if (gap[1] if abs(gap[1]) > .05 else dy)*(1-2*a) > 0 else 1
    u = _smooth((i-max(shot["first"], move["step_start"]-1))/max(.30*fps, n-move["step_start"]))
    return ((side*(22+16*u), 10+13*u, side*(1.6-3*u)), 40., 1.04-.04*u)


def _finish(frames, event, angles, mult, i, fps):
    """Follow a strong head strike through the receiver's measured turn."""
    n, b = event["frame"], 1-event["actor"]
    face = frames[n][b]["head"]
    line = _sub(event["actual"],face)
    if _dot(line,line) > .18**2:
        return angles, mult, (0.,0.,0.)
    # Favour a profile view when the fist would mask the reaction.
    yaw, pitch, roll = angles
    lost = abs(_dot(line, _basis(yaw,pitch,roll)[2]))
    side = 1-2*b
    yaw += min(1., max(0., (lost-.025)/.04))*side*30.
    # Take a short, smooth rack into the recoil instead of shaking the lens.
    dt = (i-n)/fps
    follow = _smooth((dt+.034)/.19)*(1.-_smooth((dt-.16)/.26))
    after = min(len(frames)-1, n+round(.16*fps))
    travel = _sub(frames[after][b]["head"], face)
    recoil = _scale(travel,min(.37, .110/max(.001,sqrt(_dot(travel,travel))))*follow)
    return (yaw+side*4.8*follow, pitch+2.1*follow, roll-side*1.9*follow), mult*(1.-.061*follow), recoil


def frame_shots(plan, solution, locked=False):
    """A safe 16:9 composition with explicit cut points and projection audit."""
    frames = solution["frames"]
    contacts = solution["report"]["contacts"]
    fps = plan["fps"]
    if len(frames) != plan["frames"] or len(contacts) != len(plan["beats"]):
        raise ValueError("The camera and the motion do not share a clock.")
    shots = _segments(plan, locked)
    beats = {b["frame"]: b for b in plan["beats"]}
    cameras = []
    full_edge = aim_edge = 1.
    for shot in shots:
        a, end = shot["first"], shot["end"]
        events = [c for c in contacts if a <= c["frame"] < end]
        kind = shot["kind"]
        auto = not locked and all(beats[e["frame"]].get("shot","auto") == "auto" for e in events)
        step = next((e for e in events if e["response"] == "evade"), None) if auto else None
        if step:
            shot["kind"] = kind = "high"
        finish = events[-1]
        rack = (auto and kind == "close" and finish["response"] == "hit"
                and beats[finish["frame"]].get("power", 1.) >= 1.05 and confirmed_impact(finish))
        whole = (step is not None or kind in ("wide", "orbit", "low", "locked")
                 or any(e["move"] == "air_kick" for e in events))
        swords = any(e["move"] == "slash" for e in events)
        turns, aim, targets = [], [], []
        for i in range(a, end):
            near = min(events, key=lambda e: abs(e["frame"]-i))
            dt = (i-near["frame"]) / fps
            punch = exp(-((dt+.015)/.095)**2)
            t = (i-a) / max(1, end-a-1)
            angles, lens, mult = _view(shot, .36*t+.64*_smooth(t), punch)
            bias = (0.,0.,0.)
            if step:
                angles, lens, mult = _cross_step(frames, shot, step, i, fps)
            elif rack:
                angles, mult, bias = _finish(frames, finish, angles, mult, i, fps)
            turns.append((angles,lens,mult))
            target = near["actual"]
            targets.append(target)
            aim.append(_add(_interest(frames[i], target, whole),bias))
        centers = _smoothed(aim, None if locked else max(3, round(.22*fps)))
        if auto and not step and not rack:
            _show_miss(frames, shot, contacts, centers, turns, fps)
        # One bound for the entire shot prevents lens pumping when a knee
        # changes direction. Only the deliberate push changes shot size.
        nominal = 2.80 if whole else 1.67
        fit, span = nominal, 0.
        for j, (angles, lens, mult) in enumerate(turns):
            r, up, forward = _basis(*angles)
            for point in _points(frames[a+j], targets[j], whole, swords and whole):
                v = _sub(point, centers[j])
                width = max(abs(_dot(r,v))/.429, ASPECT*abs(_dot(up,v))/.441)
                span = max(width, span)
                fit = max(fit, (width*lens / SENSOR - _dot(v, forward))/mult)
        for j, (angles, lens, mult) in enumerate(turns):
            forward = _basis(*angles)[-1]
            eye = _sub(centers[j], _scale(forward, 12. if locked else fit*mult))
            camera = dict(angles=angles, eye=eye, focus=centers[j], lens=lens,
                          ortho=span if locked else 0.)
            cameras.append(camera)
            if whole:
                for k in _points(frames[a+j], targets[j], True, swords):
                    x, y, z = project(camera, k)
                    full_edge = min(full_edge, x, y, 1-x, 1-y, z)
        for event in events:
            x, y, z = project(cameras[event["frame"]], event["actual"])
            aim_edge = min(aim_edge, x, y, 1-x, 1-y, z)
    if full_edge < .045 or aim_edge < .045:
        raise ValueError("A required silhouette or contact would leave the frame.")
    return {"shots": shots, "cameras": cameras, "min_contact_margin": round(aim_edge, 5),
            "min_full_margin": round(full_edge, 5) if full_edge < 1 else None}
