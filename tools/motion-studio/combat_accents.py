"""Baked, optional camera-facing brush strokes for CAI Fight Studio.

The weapon trail follows samples from the solved swing, never a camera spline.
All layers are independent of the rigs. Muting the collection leaves every
contact, pose and cut at the same time.
"""
from math import cos, sin, pi, tau, sqrt
from random import Random
from mathutils import Vector as V
from combat_stage import Paint, _paint, collection, blend, rgb
from combat_camera import _basis


def _bake(name, parent, material, first, samples):
    """One short shape track per gesture. No Python drivers on playback."""
    if not samples:
        return
    mesh = samples[0]
    obj = mesh.close(name, parent, material)
    obj.visible_shadow = False
    obj.shape_key_add(name="Stroke", from_mix=False)
    keys = obj.data.shape_keys
    keys.use_relative = False
    keys.eval_time = 0.
    keys.keyframe_insert("eval_time", frame=first)
    for offset, sample in enumerate(samples[1:], start=1):
        if len(mesh.verts) != len(sample.verts):
            raise ValueError("Brush stroke topology changed during animation.")
        drawing = obj.shape_key_add(name="F%04d" % (first+offset), from_mix=False)
        drawing.interpolation = 'KEY_LINEAR'
        drawing.data.foreach_set("co", [x for pt in sample.verts for x in pt])
        keys.eval_time = drawing.frame
        keys.keyframe_insert("eval_time", frame=first+offset)
    for frame, hide in ((first-1, True), (first, False), (first+len(samples), True)):
        obj.hide_render = obj.hide_viewport = hide
        obj.keyframe_insert(data_path="hide_render", frame=frame)
        obj.keyframe_insert(data_path="hide_viewport", frame=frame)


def _path(frames, time, index, tag):
    time = min(max(time, 0.), len(frames)-1)
    a = int(time)
    b = min(len(frames)-1, a+1)
    # Cubic sampling only between measured positions, with bounded tangents.
    # Joint positions on the actual frame remain exact. A reversal stops
    # the brush instead of carrying it through the new direction.
    p = V(frames[a][index][tag])
    q = V(frames[b][index][tag])
    ab = q-p
    if ab.length < 1.e-6:
        return p
    def tangent(adjacent):
        if adjacent.dot(ab) <= 0.:
            return V((0.,0.,0.))
        return (adjacent + ab).normalized() * min(ab.length, adjacent.length)
    m = tangent(p - V(frames[max(0, a-1)][index][tag]))
    n = tangent(V(frames[min(len(frames)-1, b+1)][index][tag])-q)
    t = time-a
    return p + ab*(t*t*(3-2*t)) + (m*(1.-t)-n*t)*(t*(1.-t))


def _swing(frames, camera, event, when, fps, strength):
    who, side, move = event["actor"], event["side"], event["move"]
    blade = move == "slash"
    kick = "kick" in move
    key = "tip" if blade else ("toe." if kick else "hand.") + side
    path = lambda time, tag: _path(frames, time, who, tag)
    result = Paint()
    inc = fps * (.114 if blade else .067)
    if blade and event["response"] == "block" and when > event["frame"]:
        inc = min(inc, when - event["frame"])
    parts = 20 if blade else 10
    line = [path(when-i*inc/parts, key) for i in range(parts+1)]
    distance = .0
    for i,(p,q) in enumerate(zip(line, line[1:]), 1):
        distance += (p-q).length
        if distance > (1.06 if blade else .60):
            inc *= i/parts
            line = [path(when-j*inc/parts, key) for j in range(parts+1)]
            break
    speed = sum((p-q).length for p,q in zip(line, line[1:]))
    amount = min(1., speed/.43)*strength
    decay = max(.06, 1 - abs(when-event["frame"]+.02*fps)/(.205*fps))
    cold = who == 0
    shade, edge = (("00B2BD", "BBFFF5") if cold else ("FF793E", "FFF5B0"))
    right, up, f = [V(t) for t in _basis(*camera["angles"])]
    paths = []
    for i, point in enumerate(line):
        prev, nxt = line[max(0,i-1)], line[min(parts, i+1)]
        t = i/parts
        # Keep the sword edge fixed to blade length during the arc.
        tangent = (prev-nxt).normalized()
        if blade:
            normal = (path(when-i*inc/parts, "grip")-point).normalized()
            # Discard tangential motion along a blade. An axial thrust
            # should not paint a second bright blade leading the thrust.
            normal *= (1. - abs(tangent.dot(normal))**2)**.5 if abs(tangent.dot(normal)) < 1. else 0.
            point = point + normal * .025
        else:
            normal = tangent.cross(f).normalized()
            point = point - tangent * .065
        w = (1 - t**.88)*amount*decay*(.087 if blade else .044)
        if speed < .065:
            w *= .05
        paths.append((point, normal, w))
    for left, hi, color, drift in (
            ((.1 if blade else -.66), .68, shade, .0),
            ((.06 if blade else -.28), .45, edge, .002),
            ((.01 if blade else -.11), .19, "FFFFFC", .004),
            ((1.42 if blade else -.98), (1.55 if blade else -.86), edge, .001)):
        def sample(k, sign):
            p, d, w = paths[k]
            return p + d*(w*sign) - f*drift
        for i in range(1, parts+1):
            c1 = blend(color,shade, .6*((i-1)/parts)**2)
            c2 = blend(color,shade, .6*(i/parts)**2)
            result.poly([sample(i-1,left),sample(i,left),sample(i,hi),sample(i-1,hi)], [c1,c2,c2,c1])
    return result


def _strike(camera, event, t, amount, count=10):
    """Ink burst and short travelling glints on verified connections only."""
    r, u, f = [V(x) for x in _basis(*camera["angles"])]
    center = V(event["actual"]) - f*.087
    rng = Random(event["frame"]*17 + 373*event["actor"])
    blade = event["move"] == "slash"
    parry = event["response"] == "block"
    if not blade:
        amount *= .78
    if parry and not blade:
        amount *= .7
    p = Paint()
    cool = event["actor"] == 0
    accent = ("4DDBEF" if cool else "FF7643") if not blade else "FFB043"
    core = "FFFBD8"
    for i in range(count):
        a = (i + rng.uniform(-.17,.17)) * tau/count + .21
        d = r*cos(a) + u*sin(a)
        normal = r*sin(a) - u*cos(a)
        speed = rng.uniform(.55,1.18)
        to = amount * (.13+speed*.18+t*.52) * (.75 if i%2 else 1.)
        start = max(.0, to - amount*(.21+.125*speed)*(1.-t)**1.8)
        width = amount*(.013 if i%2 else .026)*(1-t)**1.4
        tip = center + d*to - u*(.104*t*t)
        base = center + d*start - u*(.094*t*t)
        side = base.lerp(tip, .21)
        p.poly([base,side+normal*width,tip,side-normal*width], [core,accent,accent,accent])
        p.poly([base-f*.002,side-f*.002+normal*(width*.63),
                base.lerp(tip,.79)-f*.002, side-f*.002-normal*(width*.48)], core)
    # A slotted ellipse leaves the centre and silhouettes legible.
    for i in range(34):
        ra = .07 + t*.28
        a = i*tau/34
        def edge(angle, inside):
            rr = amount*(ra - (1.-t)**2 * (.012+.006*sin(5.*angle)) * inside)
            return center + rr*(r*.81*cos(angle) + u*sin(angle)) - f*.003
        gap = tau/34*(.23+.77*abs(sin(3*a)))
        p.poly([edge(a,0),edge(a+gap,0),edge(a+gap,1),edge(a,1)],core)
    return p


def _dust(frames, camera, event, t, strength):
    """A few grounded wedges depart from the planted support foot."""
    r, up, f = [V(x) for x in _basis(*camera["angles"])]
    who = event["actor"]
    support = "R" if event["side"] == "L" else "L"
    anchor = V(frames[event["frame"]][who]["heel."+support])
    anchor.z = .008
    drop = (1 - t)**1.45
    p = Paint()
    rng = Random(907*event["frame"] + 13)
    for _ in range(9):
        sign = 1 - 2*who
        d = r*(-sign*rng.uniform(.11,.45)) + up*rng.uniform(.035,.15)
        pos = anchor + d*(t**.65)+ V((0,0,.028*sin(t*pi)))
        k = rng.uniform(.4,1.)*drop*strength
        p.poly([pos-up*.013*k, pos-r*.065*k, pos+up*.022*k, pos+r*.065*k],
               ["E8AD7D","FFE5A8","FFF2CB","EED0A1"])
    return p


def accents(plan, solution, framing, strength, drift=None):
    if not 0 <= strength <= 1.5:
        raise ValueError("Accents outside supported range.")
    group = collection("Accent drawings   /   mute to check poses")
    material = _paint("Edge paint", False)
    frames, fps = solution["frames"], plan["fps"]
    cameras = framing["cameras"]
    for k, event in enumerate(solution["report"]["contacts"]):
        n, move = event["frame"], event["move"]
        shot = next(s for s in framing["shots"] if s["first"] <= n < s["end"])
        beat = next(b for b in plan["beats"] if b["frame"] == n)
        power = strength*beat.get("power",1.)
        label = "%02d   " % (k+1)
        start, end = max(shot["first"], n-round(fps*.13)), min(shot["end"], n+round(fps*.112)+1)
        stroke = [_swing(frames, cameras[i], event, i, fps, power) for i in range(start,end)]
        _bake(label+"Swing", group, material, start+1, stroke)
        offset = drift[n] if drift is not None else 0.
        if event["response"] in ("hit", "block") and event["error_mm"] is not None and event["error_mm"] + offset < 12.:
            length = round(fps * (.17 if move == "slash" else .137))
            sparks = [_strike(cameras[i], event, (i-n)/length, power) for i in range(n,min(n+length,shot["end"]))]
            _bake(label+"Glints", group, material, n+1, sparks)
        if move == "air_kick":
            for word in ("launch", "landing"):
                touch = event[word]
                if not (shot["first"] <= touch < shot["end"]):
                    continue
                # Take the lower boot at the actual ground event. Never make a
                # ground puff under an airborne heel at the contact frame.
                body = frames[touch][event["actor"]]
                planted = min("LR", key=lambda s: min(body[k+s][2] for k in ("heel.", "toe.")))
                if min(body[k+planted][2] for k in ("heel.", "toe.")) > .035:
                    continue
                at = dict(event, frame=touch, side="R" if planted == "L" else "L")
                length = max(3, round(.24*fps))
                dust = [_dust(frames, cameras[i], at, (i-touch)/length, power)
                        for i in range(touch, min(touch+length, shot["end"]))]
                _bake(label+word.title()+" dust", group, material, touch+1, dust)
        elif move == "kick" or move == "slash" and power > 1.1:
            first, length = max(shot["first"], n-round(.1*fps)), round(.28*fps)
            dust = [_dust(frames, cameras[i], event, (i-first)/length, power)
                    for i in range(first,min(first+length,shot["end"]))]
            _bake(label+"Dust", group, material, first+1, dust)
