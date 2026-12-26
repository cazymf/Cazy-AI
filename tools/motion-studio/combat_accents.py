"""Baked, optional camera-facing brush strokes for CAI Fight Studio.

The weapon trail follows samples from the solved swing, never a camera spline.
All layers are independent of the rigs. Muting the collection leaves every
contact, pose and cut at the same time.
"""
from math import cos, sin, pi, tau
from random import Random
from mathutils import Vector as V
from combat_stage import Paint, _paint, collection, blend
from combat_camera import ASPECT, SENSOR, _basis, confirmed_impact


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


# Ink drawings use a dark brush shoulder, coloured body and tapered dry edge.
# They are meshes, so the fighters and weapons can occlude marks behind them.
_COLD = ("081D3B", "00C9DD", "DEFFEE")
_WARM = ("2D1233", "FF4C23", "FFF2AD")
_STEEL = ("60172D", "FF7119", "FFF7CC")
_DUST = ("593044", "BD6753", "FFE6A7")


def _brush(paint, points, widths, depth, colors):
    """Offset ribbons with matching topology and a sharp, asymmetric leading edge."""
    last = len(points)-1
    across = [depth.cross(points[min(last, i+1)]-points[max(0, i-1)]).normalized()*w
              for i, w in enumerate(widths)]
    for layer, (left, right) in enumerate(((-1.34, 1.16), (-.84, .88), (-.29, .56))):
        shift = depth*(-.0015*layer)
        for i in range(last):
            a, b = points[i]+shift, points[i+1]+shift
            m, n = across[i], across[i+1]
            paint.poly([a+left*m, b+left*n, b+right*n, a+right*m], colors[layer])


def _quill(paint, start, end, depth, radius, colors, bias):
    """A split nib. The strongest part of the mark sits just behind its shoulder."""
    shoulder = depth.cross(end-start).normalized()*radius*bias
    _brush(paint, [start, start.lerp(end, .17)+shoulder, start.lerp(end, .39)-shoulder*.24,
                   start.lerp(end, .72)+shoulder*.34, end],
           [0., radius, radius*.47, radius*.17, 0.], depth, colors)


def _sickle(paint, origin, major, minor, start, length, width, depth, colors):
    points, widths = [], []
    for i in range(13):
        s = i/12
        a = start + length*s
        points.append(origin+major*cos(a)+minor*sin(a))
        widths.append(width*(sin(pi*s)**.72)*(.53+.95*(1.-s)))
    _brush(paint, points, widths, depth, colors)


def _shard(paint, anchor, direction, depth, width, colors):
    """Two flat facets, no point sprites or glowing overlays."""
    side = depth.cross(direction).normalized()*width
    tip, base = anchor+direction, anchor-direction*.33
    paint.poly([base, anchor+side, tip, anchor-side*.61], colors[0])
    paint.poly([base+direction*.18-depth*.001, anchor+side*.85-depth*.001,
                anchor+direction*.92-depth*.001, anchor-side*.15-depth*.001],
               [colors[1], colors[1], colors[2], colors[2]])


# Surge uses the same solved connection as Ink. Keep the graphic layer in
# world space, behind the fighters. Camera span keeps details readable in
# a wide shot without swallowing the performer on a tight shot.
def _rake(p, root, end, width, normal, depth, colors, bias):
    """Three slivers of ink share one point, with a torn leading shoulder."""
    neck = root.lerp(end, .19)+normal*(width*bias)
    knee = root.lerp(end, .46)-normal*(width*bias*.33)
    _brush(p, [root, neck, knee, end], [0.,width,width*.37,0.], depth, colors)
    p.poly([neck-normal*width*.33, neck-normal*width*1.67,
            neck.lerp(end,.67)-normal*width], colors[0])
    p.poly([neck-normal*width*.33-depth*.002, neck-normal*width*1.29-depth*.002,
            neck.lerp(end,.52)-normal*width-depth*.002], colors[2])


def _pressure(p, at, x, y, start, sweep, w, depth, colors):
    """An uneven pressure contour with a broad shoulder and a split tail."""
    pts = []
    profile = (0., .71, .96, .87, .53, .86, .71, .64, .54, .29, .21, .09, 0.)
    for i in range(len(profile)):
        a = start+sweep*i/(len(profile)-1)
        rr = 1. + .035*sin(3.5*a) + .021*cos(7*a)
        pts.append(at+(x*cos(a)+y*sin(a))*rr)
    _brush(p, pts, [r*w for r in profile], depth, colors)


def _edge_strokes(p, camera, axis, up, f, front, fade, power, colors, seed, pair):
    """Radiating ink at the margins, drawn on a near camera plane.

    All rays pass through the solved contact. Estimate the occupied space
    from the current heads and torsos, so the inward tips leave it open.
    """
    rng = Random(seed)
    r, u, _ = [V(v) for v in _basis(*camera["angles"])]
    eye = V(camera["eye"])
    # Projecting to this plane keeps the lower strokes above the terrace.
    near = .42
    origin = eye+front*near
    width = SENSOR*near/camera["lens"]
    relative = origin-eye
    occupied = []
    for actor in pair:
        for key, radius in (("head", .203), ("chest", .223), ("pelvis", .196)):
            v = V(actor[key])-eye
            gain = near/max(.05, v.dot(f))
            occupied.append((v*gain-relative, radius*gain))
    for sign in (-1, 1):
        for angle, amp in ((-.45, .93), (.17, 1.), (.74, .72)):
            a = angle+rng.uniform(-.12,.12)
            for i, power_i in enumerate((1.,.48,.23)):
                theta = a+(0.,.063,-.046)[i]
                direction = (axis*sign*cos(theta)+up*sin(theta)).normalized()
                normal = f.cross(direction)
                distance = width*2.
                for side, cap in ((r, width*.5), (u,width*.5/ASPECT)):
                    v = direction.dot(side)
                    if abs(v)>1.e-5:
                        bound = cap if v>0 else -cap
                        distance = min(distance, (bound-relative.dot(side))/v)
                reach = min(.234*width, .42*distance)*fade*amp*rng.uniform(.78,1.16)
                extent = reach*(.59+.41*power_i)*power
                weight = min(width*.011, distance*.038)*power_i*amp*fade*power
                for rel, radius in occupied:
                    gap = distance-direction.dot(rel)-radius
                    bypass = max(0.,abs(normal.dot(rel))-radius-weight)
                    extent = min(extent,max(0.,gap)+2.5*bypass)
                edge = origin+direction*(distance+width*.018)
                tip = origin+direction*(distance-extent)
                w = normal*weight
                p.poly([edge-w, edge+w, tip],colors[0])
                if i == 0:
                    q = edge-f*.00025
                    p.poly([q-w*.84, q+w*.22, q.lerp(tip,.84)], colors[1])
                    q = edge-f*.0005
                    p.poly([q-w*.4, q+w*.09, q.lerp(tip,.65)], colors[2])


def _surge(p, camera, event, actors, pair, t, scale, strong, colors, d, up, f, front, span):
    """Emphasize hard contact in a separate graphic plane behind the pose."""
    block = event["response"] == "block"
    blade = event["move"] == "slash"
    power = min(1.22, scale**.72) * (1. if strong or blade else .78)
    center = V(event["actual"])
    depth = max(.1, (center - V(camera["eye"])).dot(f))
    rear = max(.49, max((V(a["head"])-center).dot(f)+.23 for a in pair))
    at = center+front*rear
    width = span*(1. if camera.get("ortho") else (1.+rear/depth))
    snap = 1.-(1.-t)**3
    fade = (1.-t)**1.17
    size = width*.164*power
    thick = width*power*fade
    seed = 327*event["frame"]+29*event["actor"]
    if not camera.get("ortho"):
        _edge_strokes(p, camera, d, up, f, front, (1.-t)**1.79, power, colors, seed, pair)
    first = len(p.verts)
    rng = Random(seed)
    if blade:
        # The split X is aligned with the two projected blade directions.
        for a in actors:
            vector = V(a["tip"])-V(a["grip"])
            flat = vector-front*vector.dot(f)
            v = flat.normalized() if flat.length>.040 else up
            unit = f.cross(v).normalized()
            for side in (-1,1):
                length = size*rng.uniform(.95,1.48)
                start = at+v*side*size*(.05+.74*snap)
                end = start+v*side*length*fade
                _rake(p,start,end,thick*.012,unit*side,f,colors,.41*side)
        for sign in (-1,1):
            orbit = size*(.57+.86*snap)
            x,y = d*orbit,up*(.79*orbit)
            _pressure(p, at, x, y, pi*(.5+.5*sign), 1.57, thick*.009,f,colors)
    elif block:
        # Deflected force pours up and down the defender's guard.
        x = -d*size*(.41+.31*snap)
        y = up*size*(.79+.64*snap)
        _pressure(p, at, x, y, -.54, 2.29, thick*.021, f, colors)
        _pressure(p, at, x*1.2, y*1.2, -.31, -1.34, thick*.013, f, colors)
        for s in (-1,1):
            axis = (up*s-d*(.73+.31*s)).normalized()
            start = at+axis*size*(.14+.44*snap)
            _rake(p,start,start+axis*(size*fade*1.63),thick*.018,d,f,colors,.31*s)
    else:
        # The receiving figure occludes the centre of the outgoing fan.
        for angle, reach in ((.55,1.54),(.21,2.),(-.14,1.63),(-.57,1.77)):
            v = (d*cos(angle)+up*sin(angle))
            a = at+v*size*(.24+.69*snap)
            b = a+v*size*reach*fade
            _rake(p,a,b,thick*.019,f.cross(v),f,colors,.63)
        surge = at+d*size*(.27+.64*snap)
        radius = size*(.69+.57*snap)
        _pressure(p,surge,d*radius*.78,up*radius,.17,2.64,thick*.020,f,colors)
        _pressure(p,surge,d*radius*.78,up*radius,-.14,-2.58,thick*.013,f,colors)
    for i in range(13):
        a = (i+rng.uniform(.18,.82))*tau/13
        v = d*cos(a)+up*sin(a)
        pos = at+v*size*(.64+snap*.96)*rng.uniform(.68,1.32)
        _shard(p,pos,v*thick*rng.uniform(.018,.05),f,thick*rng.uniform(.003,.009),colors)
    # Bend the low points towards the ground. Position and slope agree at the join.
    for v in p.verts[first:]:
        if v.z < .32:
            v.z = .02 + .30/(1.+(.32-v.z)/.30)


def _uproot(p, anchor, camera, t, scale):
    """An outward, ground-anchored shower after measured boot contact."""
    r, _, f = [V(v) for v in _basis(*camera["angles"])]
    x = V((r.x,r.y,0.)).normalized()
    z = V((0.,0.,1.))
    support = V((anchor.x, anchor.y, .017))
    width = min(scale, 1.28)
    travel = .26+.69*(1.-(1.-t)**2)
    ease = (1.-t)**1.47
    for sign in (-1,1):
        side = x*(sign*width)
        for i in range(3):
            root = support+side*travel*(.19+i*.17)+z*.046
            point = root+side*ease*(.33+.08*i)+z*ease*(.34-.105*i)
            _quill(p, root, point, f, width*.029*ease, _DUST, sign*.58)


def _ink(frames, camera, event, t, fps, scale, strong, surge=False, pair=None):
    """Open-centre guard, directed impulse, or sparks aligned to crossed blades."""
    n, who = event["frame"], event["actor"]
    blade, block = event["move"] == "slash", event["response"] == "block"
    leg = "kick" in event["move"]
    side = event["side"]
    actors = frames[n]
    r, u, f = [V(v) for v in _basis(*camera["angles"])]
    actual = V(event["actual"])
    ray = actual - V(camera["eye"])
    depth = max(.01, ray.dot(f))
    span = camera.get("ortho") or SENSOR*depth/camera["lens"]
    # Keep the central gap on the contact in a close perspective shot.
    front = f if camera.get("ortho") else ray/depth
    center = actual-front*(.089 if block else .155)
    size = min(1.30, scale, .29*span)
    colors = _STEEL if blade else _COLD if who == 0 else _WARM
    paint = Paint()
    rng = Random(507*n + 233*who)

    def flat(v):
        return v-front*v.dot(f)

    root = "pelvis" if leg else "shoulder."+side
    tip = "tip" if blade else ("toe." if leg else "hand.")+side
    impulse = flat(actual-V(actors[who][root]))
    previous = frames[max(0, n-max(1, round(.075*fps)))][who]
    momentum = flat(V(actors[who][tip])-V(previous[tip]))
    # A hook should turn across the guard, but a nearly axial thrust may
    # have no readable screen-space velocity. Keep its anatomical direction.
    d = impulse.normalized() if impulse.length > .025 else r*(1-2*who)
    if momentum.length > .045 and momentum.dot(d) >= 0.:
        d = (d+momentum.normalized()*.67).normalized()
    up = d.cross(f).normalized()*(1-2*who)
    release = 1.-(1.-t)**2
    fade = (1.-t)**1.3
    w = size*fade

    # Shift foreground marks behind nearby heads using projected distance.
    heads = [flat(V(a["head"])-actual) for a in actors]

    def behind(start, end):
        delta = flat(end-start)
        start = flat(start-actual)
        distance = 1.
        for head in heads:
            along = max(0., min(1., (head-start).dot(delta)/max(1.e-8, delta.length_squared)))
            distance = min(distance, (head-start-delta*along).length)
        safe = max(0., min(1., (.19-distance)/.092))
        return front*(.45*safe*safe*(3.-2.*safe))

    # The parry runs along the guard. A hit pushes beyond the receiver.
    if not blade:
        if block:
            radius = size*(.305 if strong else .231)*(.84+.79*release)
            y = up*radius
            x = d*radius*.44
            recoil = center-d*(size*(.027+.077*release))
            _sickle(paint, recoil, x, y, 3.22, 1.51-.23*release, w*.023, f, colors)
            _sickle(paint, recoil, x, y, 3.11, -1.75+.38*release, w*.017, f, colors)
            if strong and not surge:
                back = recoil+front*.33
                _sickle(paint, back, x*1.54, y*1.47, 1.26, 1.85, w*.023, f, colors)
                _sickle(paint, back, x*1.55, y*1.55, -1.65, -1.61, w*.017, f, colors)
                _sickle(paint, back, x*1.69, y*1.76, -1.30, -.94, w*.010, f, colors)
                for width, rise, extension in ((.014,.28,.88),(.007,.325,.70),(.012,-.25,.77)):
                    lead = back+size*(up*rise+d*(.12+.35*release))
                    _quill(paint, lead, lead-d*extension*w, f, w*width, colors, -.23)
        elif strong and not surge:
            # Let the streaks expand behind the receiver.
            back = center+front*.52
            for v, reach, stroke in ((.181,1.,.031),(.223,.91,.009),(-.053,.82,.016),
                                      (-.221,.95,.024),(-.262,.84,.007)):
                axis = (d*.89+up*v)*size
                start = back+axis*(.14+.72*release)
                _quill(paint, start, start+axis*(reach*fade), f, w*stroke, colors,
                       .68 if v > 0 else -.52)
            plume = back+d*size*(.28+.42*release)
            x, y = d*(.18*size), up*size*(.28+.19*release)
            _sickle(paint, plume, x, y, .08, 1.76, .019*w, f, colors)
            _sickle(paint, plume, x, y, -.20, -1.31, .010*w, f, colors)
    else:
        # Hot reflected sparks come off the edges in two curved fans.
        for sign in (-1,1):
            at = center-front*.025
            turn = d*sign
            q = size*(.32+.52*release)
            start = at+turn*q*.08+up*.015
            finish = at+turn*q*.81+up*q*.31-u*.12*t
            shift = behind(start,finish)
            _brush(paint, [start+shift, at+shift+turn*q*.20+up*q*.22,
                           at+shift+turn*q*.48+up*q*.40, finish+shift],
                   [w*.001,w*.018,w*.008,0.], f, colors)
            v = (r+u*.19)*sign
            flare = at+v*(.022+.21*release)
            shift = behind(flare, flare+v*.22)
            _quill(paint, flare+shift, flare+shift+v*w*.30, f, w*.019, colors, .04)
    # Strong marks are sparse. Impacts have long forward and short trailing
    # strokes, parries spill along the guard, and steel follows both edges.
    if blade:
        axes = []
        for i in ([who, 1-who] if block else [who]):
            a = actors[i]
            edge = flat(V(a["tip"])-V(a["grip"]))
            along = edge.normalized() if edge.length > .08 else up
            across = along.cross(f).normalized()
            for sign, length in ((1, .51), (-1, .33)):
                axes.append((along*sign+across*.065, length, .034))
        axes.extend([(up+d*.38,.28,.013),(-up-d*.43,.49,.016)])
    elif block:
        axes = [(up-d*.54,.31,.016), (-up-d*.81,.43,.022),
                (up+d*.11,.22,.011), (-up+d*.24,.22,.013)]
    else:
        axes = [(d+up*.37,.51,.036), (d-up*.72,.41,.018),
                (-d+up*.84,.34,.026), (-d-up*.36,.39,.021),
                (up-d*.19,.30,.012), (-up-d*.21,.35,.014)]
    for i, (vector, length, width) in enumerate(axes):
        v = vector.normalized()
        sign = 1 if i%2 else -1
        extent = length*size*rng.uniform(.88, 1.14)
        tail = center+v*((.027 if blade else .058)+extent*release*.88)
        nose = tail+v*(extent*fade)
        shift = behind(tail, nose)
        tail, nose = tail+shift, nose+shift
        _quill(paint, tail, nose, f, w*width*(1.18 if blade else 1.52), colors, .54*sign)
        if strong and i < 3:
            shift = f.cross(v)*size*.035*sign
            _quill(paint, tail+shift+v*(.077*fade), nose+shift+v*(.059*fade), f,
                   w*width*.50, colors, -.45*sign)

    count = 15 if blade else 10 if strong else 5
    for i in range(count):
        a = (i+rng.uniform(.12,.84))*tau/count
        v = (d*cos(a)+up*sin(a)).normalized()
        travel = rng.uniform(.67,1.28)*(.19+.47*release)
        offset = (v*travel-u*(.21*t*t)+f*rng.uniform(-.03,.16))*size
        _shard(paint, center+offset+behind(center+offset,center+offset), (v-u*(.48*t))*w*rng.uniform(.030,.082),
               f, w*rng.uniform(.009,.023), colors)
    if surge:
        _surge(paint, camera, event, actors, pair or actors, t, scale, strong, colors, d, up, f, front, span)
    return paint


def _landing(anchor, camera, n, t, scale, surge=False):
    """Broken contact echo on the ground, then small ballistic flecks."""
    paint = Paint()
    r, _, f = [V(v) for v in _basis(*camera["angles"])]
    z = V((0.,0.,1.))
    x = V((r.x, r.y, 0.)).normalized()
    y = z.cross(x)
    center = V((anchor.x,anchor.y,.009))
    sweep = 1.-(1.-t)**2
    width = min(scale,1.25)*(1.-t)**1.18
    size = (.15+sweep*.43)*min(scale,1.25)
    for a, span in ((-2.89,1.46),(-1.21,.98),(.07,1.18),(1.57,1.44)):
        _sickle(paint, center, x*size, y*size*.80, a, span, width*.035, -z, _DUST)
    # Break the ground plane with two sheets of dirt and chipped stone.
    for sign in (-1,1):
        side = x*sign*size
        root = center+side*.22 + z*.034
        rise = z*width*(.16 if sign > 0 else .105)
        _quill(paint, root, root+side*.94+rise*.47, f, width*.017, _DUST, -.38*sign)
        _quill(paint, root+side*.12, root+side*.62+rise, f, width*.012, _DUST, .31*sign)
        shadow = root+side*.25
        paint.poly([shadow, shadow+side*.23+rise*.36, shadow+side*.25+rise*.23,
                    shadow+side*.65+rise*.72, shadow+side*.39+rise*.22],
                   ["A75149","E79652","FFDA8A","FFF1AE","D78D62"])
    rng = Random(n*277)
    for i in range(14):
        s = 1 if i%2 else -1
        pos = center+x*(s*(.08+sweep*rng.uniform(.20,.48)))*min(scale,1.2)
        pos += y*rng.uniform(-.10,.10) + z*(.041 + rng.uniform(.26,.84)*t*(1.-t))
        axis = (x*s+z*(.38-t))*width*rng.uniform(.019,.057)
        _shard(paint, pos, axis, f, width*rng.uniform(.018,.028), _DUST)
    if surge:
        _uproot(paint, anchor, camera, t, scale)
    return paint


def _skid(boot, approach, camera, t, amount, n):
    """A short directional scuff and flecks thrown by an actual landing boot."""
    p = Paint()
    z = V((0.,0.,1.))
    d = V((approach.x,approach.y,0.)).normalized()
    across = z.cross(d)
    down = -z
    base = V((boot.x,boot.y,.008))
    front = V(_basis(*camera["angles"])[2])
    rng = Random(1163*n+19)
    size = min(1.4,amount)
    pressure = (1.-t)**1.26*size
    sweep = 1.-(1.-t)**2
    # The two tapered edges follow the travel vector on the stone, not the camera.
    for sign in (-1,1):
        edge = base+across*(sign*(.074+.099*size*sweep))
        drag = d*(.17+.31*size)
        _quill(p, edge+drag*(.22-.12*sweep), edge-drag*(.46+sweep), down,
               .045*pressure, _DUST, sign*.9)
        _quill(p, edge+across*(sign*.04), edge-drag*.82+across*(sign*.19), down,
               .019*pressure, _DUST, -sign)
    # Ballistic arcs in metres. No bright sparks on a near miss.
    for j in range(8):
        sign = 1 if j%2 else -1
        start = base+across*(sign*rng.uniform(.05,.10))
        travel = d*rng.uniform(-1.5,.48)+across*(sign*rng.uniform(.16,.68))
        age = .24*t
        h = max(0., age*(rng.uniform(.89,1.20)-4.905*age))
        center = start+(travel*age+z*h)*size
        _shard(p, center, (travel+z*(.85-age*8.))*pressure*.047, front, .022*pressure, _DUST)
    return p


def _step_marks(frames, cameras, event, shot, fps, power, drift, label, group, material):
    first, last = shot["first"], shot["end"]
    who = 1-event["actor"]
    for side,n in event.get("plants", {}).items():
        if not (max(first,1) <= n < last) or drift is not None and not 0. <= drift[n] < 12.:
            continue
        keys = ("heel."+side,"toe."+side)
        foot = frames[n][who]
        if any(not .031 <= foot[k][2] <= .035 for k in keys):
            continue
        start = max(first,event["step_start"],n-round(.10*fps))
        prior = frames[start][who]
        if start >= n or min(prior[k][2] for k in keys) <= .045:
            continue
        anchor = V(foot[keys[0]]).lerp(V(foot[keys[1]]),.5)
        travel = anchor-V(prior[keys[0]]).lerp(V(prior[keys[1]]),.5)
        if travel.xy.length < .05:
            continue
        amount = power*min(1.2,travel.length*fps/(n-start)/1.43)
        length = max(3,round(.24*fps))
        marks = [_skid(anchor, travel, cameras[i], (i-n)/length, amount, n)
                 for i in range(n,min(last,n+length))]
        _bake(label+"Step "+side, group, material, n+1, marks)


def accents(plan, solution, framing, strength, drift=None):
    """Classic keeps the original glints. Off still draws swings and foot dust.

    Ink uses verified contact positions for directional stroke sets. Strong
    attacks add a pressure front. A confirmed air kick may also draw debris
    at the first measured ground touch, within the same camera shot.
    Surge adds heavier marks and short perspective strokes at the edges.
    """
    if not 0 <= strength <= 1.5:
        raise ValueError("Accents outside supported range.")
    style = plan.get("impactStyle", "classic")
    if style not in ("classic", "ink", "surge", "off"):
        raise ValueError("Choose classic, ink, surge or off for impactStyle.")
    if not strength:
        return
    group = collection("Accent drawings   /   mute to check poses")
    material = _paint("Edge paint", False)
    frames, fps = solution["frames"], plan["fps"]
    cameras = framing["cameras"]
    surge = style == "surge"
    contacts = solution["report"]["contacts"]
    for k, event in enumerate(contacts):
        n, move = event["frame"], event["move"]
        shot = next(s for s in framing["shots"] if s["first"] <= n < s["end"])
        beat = next(b for b in plan["beats"] if b["frame"] == n)
        power = strength*beat.get("power",1.)
        label = "%02d   " % (k+1)
        start, end = max(shot["first"], n-round(fps*.13)), min(shot["end"], n+round(fps*.112)+1)
        stroke = [_swing(frames, cameras[i], event, i, fps, power) for i in range(start,end)]
        _bake(label+"Swing", group, material, start+1, stroke)
        offset = drift[n] if drift is not None else 0.
        contact = confirmed_impact(event, offset)
        if style in ("ink", "surge") and event["response"] == "evade":
            _step_marks(frames, cameras, event, shot, fps, power, drift, label, group, material)
        strong = beat.get("power", 1.) >= (.90 if "kick" in move else 1.05)
        if style in ("ink", "surge") and contact:
            duration = .211 if strong or move == "slash" else .145
            length = max(3, round(fps*(duration+.042*surge)))
            # Finish before another beat in a rapid exchange.
            if k+1 < len(contacts):
                length = min(length, contacts[k+1]["frame"]-n)
            sparks = [_ink(frames, cameras[i], event, (i-n)/length, fps, power, strong, surge, frames[i])
                      for i in range(n, min(n+length, shot["end"]))]
            _bake(label+("Surge impact" if surge else "Ink impact"), group, material, n+1, sparks)
        elif style == "classic" and contact:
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
                if (style in ("ink", "surge") and strong and contact and word == "landing" and touch > 0
                        and (drift is None or 0. <= drift[touch] < 12.)):
                    foot = min(("heel."+planted, "toe."+planted), key=lambda k: body[k][2])
                    before = frames[touch-1][event["actor"]]
                    if min(before[k+s][2] for k in ("heel.", "toe.") for s in "LR") > .035:
                        chips = [_landing(V(body[foot]), cameras[i], touch, (i-touch)/length, power, surge)
                                 for i in range(touch, min(touch+length, shot["end"]))]
                        _bake(label+"Landing echo", group, material, touch+1, chips)
        elif move == "kick" or move == "slash" and power > 1.1:
            first, length = max(shot["first"], n-round(.1*fps)), round(.28*fps)
            dust = [_dust(frames, cameras[i], event, (i-first)/length, power)
                    for i in range(first,min(first+length,shot["end"]))]
            _bake(label+"Dust", group, material, first+1, dust)
