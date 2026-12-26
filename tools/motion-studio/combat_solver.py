"""Two-actor timing, contact choreography and articulated landmarks.

The public input and output are JSON values, in Blender's world axes and metres.
There is no scene or file access here. The renderer owns the actor geometry.
"""
from __future__ import annotations

from dataclasses import dataclass, replace
from math import acos, asin, atan2, cos, dist, exp, hypot, isfinite, pi, sin, sqrt

Z = (0., 0., 1.)
ZERO = (0., 0., 0.)
SIDES = {"L": 1, "R": -1}
UPPER_ARM, LOWER_ARM, FIST = .306, .263, .081
THIGH, SHIN = .426, .418
ANKLE_HEIGHT, SHOE = .089, .034
BLADE = .82
GLOVE = .062
GUARD = .058  # Compact glove front in a closed guard.

_HANDS = (
    (11, 0, "jab", "block", "L", .85),
    (18, 0, "cross", "dodge", "R", 1.1),
    (27, 1, "hook", "block", "L", 1.05),
    (37, 1, "cross", "hit", "R", 1.1),
    (53, 0, "kick", "block", "R", 1.25),
    (64, 1, "jab", "dodge", "L", .9),
    (75, 0, "hook", "hit", "R", 1.35),
)
_SWORD = (
    (12, 0, "slash", "block", "R", .88),
    (27, 1, "slash", "dodge", "R", 1.05),
    (44, 1, "slash", "block", "R", 1.15),
    (59, 0, "slash", "block", "R", 1.2),
    (76, 1, "slash", "hit", "R", 1.3),
)


_RUSH = (
    (26, 0, "air_kick", "block", "R", 1.25),
    (48, 1, "cross", "dodge", "R", 1.1),
    (57, 0, "hook", "block", "L", .93),
    (66, 1, "jab", "hit", "L", .86),
    (77, 0, "cross", "hit", "R", 1.3),
)


def default_plan(style="hands"):
    """Return a fresh three-second editable exchange at 30 fps."""
    if style not in ("hands", "sword", "rush"):
        raise ValueError("Expected hands, sword or rush.")
    rows = {"hands": _HANDS, "sword": _SWORD, "rush": _RUSH}[style]
    return {"fps": 30, "frames": 90, "beats": [
        dict(frame=f, actor=a, move=m, response=r, side=s, power=p)
        for f, a, m, r, s, p in rows]}


def add(a, b):
    return a[0]+b[0], a[1]+b[1], a[2]+b[2]


def sub(a, b):
    return a[0]-b[0], a[1]-b[1], a[2]-b[2]


def mul(a, k):
    return a[0]*k, a[1]*k, a[2]*k


def dot(a, b):
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]


def cross(a, b):
    return a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]


def unit(a, fallback=Z):
    n = hypot(*a)
    return mul(a, 1./n) if n > 1.e-9 else fallback


def mix(a, b, t):
    return add(a, mul(sub(b, a), t))


def rotate(p, angle):
    c, s = cos(angle), sin(angle)
    return p[0]*c-p[1]*s, p[0]*s+p[1]*c, p[2]


def swing(start, end, amount):
    # Constant arc speed, including the recovery from a low to a high guard.
    u, v = unit(start), unit(end)
    angle = acos(clamp(dot(u, v), -1., 1.))
    if angle < 1.e-4:
        return unit(mix(u, v, amount))
    axis = unit(sub(v, mul(u, cos(angle))), unit(cross(u, Z)))
    return unit(add(mul(u, cos(angle*amount)), mul(axis, sin(angle*amount))))


def clamp(x, lo=0., hi=1.):
    return min(max(x, lo), hi)


def ease(x):
    p = clamp(x)
    return p*p*(3-2*p)


def pulse(t, a, b, c, d):
    return ease((t-a)/(b-a)) * ease((d-t)/(d-c))


def axes(actor):
    f = (1.-2.*actor, 0., 0.)
    return f, cross(Z, f)


def offset(point, actor, forward=0., left=0., up=0.):
    sign = 1.-2.*actor
    return point[0]+sign*forward, point[1]+sign*left, point[2]+up


def heading(actor, yaw):
    return offset(ZERO, actor, cos(yaw), sin(yaw))


def joint(root, goal, pole, upper, lower):
    """Two circles in a bend plane, with fixed links and a small flex reserve."""
    ray = sub(goal, root)
    length = clamp(hypot(*ray), abs(upper-lower)+.012, upper+lower-.002)
    along = unit(ray)
    radial = sub(pole, mul(along, dot(pole, along)))
    if dot(radial, radial) < 1.e-10:
        radial = cross(along, Z if abs(along[2]) < .95 else (1., 0., 0.))
    d = (upper*upper - lower*lower + length*length) / (2*length)
    elbow = add(add(root, mul(along, d)), mul(unit(radial), sqrt(max(0., upper*upper-d*d))))
    return elbow, add(root, mul(along, length))


def nearest_pair(a, b, c, d):
    """Closest points on two closed, possibly parallel segments."""
    u, v, w = sub(b, a), sub(d, c), sub(a, c)
    uu, vv, uw, vw, uv = dot(u, u), dot(v, v), dot(u, w), dot(v, w), dot(u, v)
    t = clamp((uv*vw-vv*uw)/max(1.e-12, uu*vv-uv*uv))
    s = clamp((uv*t+vw)/max(1.e-12, vv))
    t = clamp((uv*s-uw)/max(1.e-12, uu))
    return mix(a, b, t), mix(c, d, s)


def torso_capsules(body):
    return ((body["pelvis"], body["spine"], .109), (body["spine"], body["neck"], .114),
            (body["neck"], body["head"], .086))


def swivel(body, shoulder, elbow, hand):
    # Preserve the reach and the bend angle. The elbow can still travel
    # around their common circle to clear the chest during a recovery.
    axis = unit(sub(hand, shoulder))
    centre = add(shoulder, mul(axis, dot(axis, sub(elbow, shoulder))))
    radius = dist(elbow, centre)
    for _ in range(4):
        depth, obstacle, surface = .00025, None, None
        for lo, hi, thickness in torso_capsules(body):
            a, b = nearest_pair(elbow, hand, lo, hi)
            overlap = thickness+.049-dist(a, b)
            if overlap > depth:
                depth, obstacle, surface = overlap, a, b
        if obstacle is None:
            break
        radial = unit(sub(elbow, centre))
        tangent = cross(axis, radial)
        rate = dot(tangent, unit(sub(obstacle, surface)))
        lever = radius*dist(hand, obstacle)/(LOWER_ARM+FIST)
        if abs(rate)*lever < .004:
            break
        angle = clamp(depth / (rate*lever), -.247, .247)
        elbow = add(centre, mul(add(mul(radial, cos(angle)), mul(tangent, sin(angle))), radius))
    return elbow


def arm(body, actor, side, goal, flare=0.):
    f, l = axes(actor)
    shoulder = body["shoulder."+side]
    for lo, hi, thickness in torso_capsules(body):
        axis = closest(lo, hi, goal)
        if dist(axis, goal) < thickness+GLOVE:
            goal = add(axis, mul(unit(sub(goal, axis), f), thickness+GLOVE))
    reach = sub(goal, shoulder)
    # Do not fold a wrist through its shoulder as a hand returns to guard.
    # Move the pole with the reach ray so a descending arm still bends
    # backwards at the elbow rather than flipping through a fixed pole.
    radius = hypot(*reach)
    if radius < .183:
        reach = mul(unit(add(reach, mul(f, .183-radius)), f), .183)
        goal = add(shoulder, reach)
    direction = unit(reach)
    sweep = add(cross(l, direction), mul(l, SIDES[side]*(.29+1.71*flare)))
    pole = add(sweep, mul(Z, -.32))
    elbow, hand = joint(shoulder, goal, pole, UPPER_ARM, LOWER_ARM+FIST)
    elbow = swivel(body, shoulder, elbow, hand)
    body["elbow."+side] = elbow
    body["wrist."+side] = mix(elbow, hand, LOWER_ARM/(LOWER_ARM+FIST))
    body["hand."+side] = hand


def shoe_offset(actor, yaw, pitch, along):
    forward = heading(actor, yaw)
    extension = along*cos(pitch) + (ANKLE_HEIGHT-SHOE)*sin(pitch)
    rise = along*sin(pitch) - (ANKLE_HEIGHT-SHOE)*cos(pitch)
    return add(mul(forward, extension), mul(Z, rise))


def leg(body, actor, side, ankle, yaw, pitch):
    _, l = axes(actor)
    hip = body["hip."+side]
    ray = unit(sub(ankle, hip))
    pole = add(cross(ray, l), mul(l, SIDES[side]*.28))
    knee, ankle = joint(hip, ankle, pole, THIGH, SHIN)
    body["knee."+side] = knee
    body["ankle."+side] = ankle
    body["toe."+side] = add(ankle, shoe_offset(actor, yaw, pitch, .158))
    body["heel."+side] = add(ankle, shoe_offset(actor, yaw, pitch, -.057))


@dataclass
class Action:
    shift: float = 0.
    side: float = 0.
    lift: float = 0.
    lean: float = .13
    roll: float = 0.
    yaw: float = -.27
    hip: float = -.2
    tilt: float = 0.
    chin: float = -.12
    turn: float = 0.


def torso(actor, anchor, feet, act):
    position = offset(anchor, actor, act.shift, act.side)
    lower = cross(Z, heading(actor, act.hip))
    # A short edited step between very different ranges can place the
    # interpolated pelvis too far from a planted ankle. Shift towards the
    # supporting leg before lowering the pelvis. This keeps a useful minimum
    # crouch height through rapid changes of range.
    for _ in range(3):
        needs_shift = False
        for key, (ankle, _, _) in feet.items():
            hip = add(position, mul(lower, .10*SIDES[key]))
            delta = hip[0]-ankle[0], hip[1]-ankle[1], 0.
            radius = sqrt(max(.01, (THIGH+SHIN-.006)**2-(.58-ankle[2])**2))
            reach = hypot(*delta)
            if reach > radius:
                position = add(position, mul(delta, (radius-reach)/reach))
                needs_shift = True
        if not needs_shift:
            break
    height = .824 + act.lift
    if height < .644:
        height = .582 + .062*exp((height-.644)/.062)
    # Both supporting legs must reach the ground. A kicking leg stays free.
    for label, sign in SIDES.items():
        if label not in feet:
            continue
        pos = add(position, mul(lower, .10*sign))
        ankle = feet[label][0]
        xy = (pos[0]-ankle[0])**2 + (pos[1]-ankle[1])**2
        height = min(height, ankle[2]+sqrt(max(.001, (THIGH+SHIN-.006)**2-xy)))
    pelvis = add(position, mul(Z, height))
    rise = offset(ZERO, actor, sin(act.lean), sin(act.roll), cos(act.lean)*cos(act.roll))
    rise = unit(rise)
    back = add(pelvis, mul(unit(mix(Z, rise, .62)), .180))
    chest = add(back, mul(rise, .20))
    neck = add(chest, mul(rise, .16))
    gaze = heading(actor, act.turn)
    head = add(neck, mul(unit(add(mix(Z, rise, .53), mul(gaze, .18+sin(-act.chin)*.3))), .155))
    nose = add(head, mul(add(mul(gaze, cos(act.chin)), mul(Z, sin(act.chin))), .106))
    body = dict(pelvis=pelvis, spine=back, chest=chest, neck=neck, head=head, nose=nose)
    lateral = unit(add(cross(rise, heading(actor, act.yaw)), mul(rise, act.tilt)))
    shoulders = add(chest, mul(rise, .106))
    for key, sign in SIDES.items():
        body["hip."+key] = add(pelvis, mul(lower, .10*sign))
        body["shoulder."+key] = add(shoulders, mul(lateral, sign*.187))
    return body


def guard(body, actor, side):
    lead = side == ("L" if actor == 0 else "R")
    return offset(body["neck"], actor, .323 if lead else .175, SIDES[side]*.145, -.049 if lead else .049)




@dataclass(frozen=True)
class Beat:
    frame: int
    actor: int
    move: str
    response: str
    side: str
    power: float
    adjust: tuple
    pressure: float = 0.
    stance: float = 1.
    windup: float = 1.
    counter: bool = False
    airborne: bool = False
    evasion: float = 0.

    @property
    def sign(self):
        return SIDES[self.side]

    @property
    def radius(self):
        # With the boot pitched up for a front kick, the sole tip extends
        # only a short way in front of the toe marker.
        if self.move == "kick":
            return .019
        return GUARD if self.response == "block" else GLOVE

    @property
    def length(self):
        return {"jab": 7., "cross": 8., "hook": 9., "kick": 12., "slash": 13.}[self.move]


def number(x):
    return type(x) in (int, float) and -1.e6 < x < 1.e6 and isfinite(x)


def air_margins(fps):
    return (4*fps+4)//5, (3*fps+4)//5


def parse(plan):
    if not isinstance(plan, dict):
        raise ValueError("Expected a combat plan.")
    fps = plan.get("fps")
    count = plan.get("frames")
    rows = plan.get("beats")
    if type(fps) is not int or fps not in (24, 30, 60):
        raise ValueError("Choose 24, 30 or 60 fps.")
    if type(count) is not int or not fps <= count <= 30*fps:
        raise ValueError("Duration must be 1–30 seconds.")
    if not isinstance(rows, list) or not 1 <= len(rows) <= 181:
        raise ValueError("Add one or more contact beats (up to 181).")
    beats, weapon = [], {}
    for i, row in enumerate(rows):
        if not isinstance(row, dict):
            raise ValueError(f"Beat {i+1} must be an object.")
        frame, actor = row.get("frame"), row.get("actor")
        move, response = row.get("move"), row.get("response")
        side, power, adjust = row.get("side", "R"), row.get("power", 1.), row.get("adjust", ZERO)
        if type(frame) is not int or not 0 <= frame < count:
            raise ValueError(f"Beat {i+1} falls outside this sequence.")
        if type(actor) is not int or actor not in (0, 1):
            raise ValueError(f"Beat {i+1} needs an actor, 0 or 1.")
        if move not in ("jab", "cross", "hook", "kick", "slash", "air_kick"):
            raise ValueError(f"Beat {i+1} has an unknown move.")
        if response not in ("block", "dodge", "hit", "evade") or side not in ("L", "R"):
            raise ValueError(f"Beat {i+1} has an unknown response or side.")
        if not number(power) or not .5 <= power <= 1.5:
            raise ValueError(f"Beat {i+1} needs power from 0.5 to 1.5.")
        if not isinstance(adjust, (tuple, list)) or len(adjust) != 3 or any(
                not number(v) or abs(v) > .4 for v in adjust):
            raise ValueError(f"Beat {i+1} needs three offsets within ±0.4 metres.")
        if move == "slash" and weapon.setdefault(actor, side) != side:
            raise ValueError("Keep each blade in one hand for the sequence.")
        pressure, stance, windup = row.get("pressure", 0.), row.get("stance", 1.), row.get("windup", 1.)
        for name, value, low, high in (("pressure", pressure, -1., 1.), ("stance", stance, .8, 1.2),
                                      ("windup", windup, .75, 1.25)):
            if not number(value) or not low <= value <= high:
                raise ValueError(f"Beat {i+1} needs {name} from {low:g} to {high:g}.")
        evasion = 0.
        if response == "evade":
            if frame < (fps+4)//5:
                raise ValueError(f"Evade at {frame} needs at least {(fps+4)//5} approach frames.")
            response, evasion = "dodge", SIDES[side]
        airborne = move == "air_kick"
        if airborne:
            lead, tail = air_margins(fps)
            if frame < lead or frame + tail >= count:
                raise ValueError(f"Air kick at {frame} needs {lead} frames before and {tail} after it.")
            move = "kick"
        beats.append(Beat(frame, actor, move, response, side, power, tuple(adjust),
                          pressure, stance, windup, airborne=airborne, evasion=evasion))
    beats.sort(key=lambda b: b.frame)
    for prev, cur in zip(beats, beats[1:]):
        lead, tail = air_margins(fps)
        spacing = (tail if prev.airborne else 0) + (lead if cur.airborne else 0)
        if cur.frame-prev.frame < spacing:
            raise ValueError(f"Contacts at {prev.frame} and {cur.frame} need {spacing} frames apart for the air kick.")
        if (prev.evasion or cur.evasion) and 5*(cur.frame-prev.frame) < fps:
            raise ValueError(f"Evade near {prev.frame} and {cur.frame} needs at least {(fps+4)//5} frames apart.")
        if 6*(cur.frame - prev.frame) < fps:
            raise ValueError(f"Contacts at {prev.frame} and {cur.frame} need at least 1/6 second apart.")
    if weapon:
        for actor in (0, 1):
            weapon.setdefault(actor, "R")
    for i in range(1, len(beats)):
        b, previous = beats[i], beats[i-1]
        if previous.response == "dodge" and previous.actor != b.actor and (b.frame-previous.frame)*30 < 17*fps:
            beats[i] = replace(b, counter=True)
    for i, b in enumerate(beats):
        if b.evasion:
            # Exit on the attacker's outside. Alternate on a repeated attack
            # from the same side, and shorten the step at compressed tempos.
            side = b.sign
            if i and beats[i-1].actor == b.actor and beats[i-1].evasion*side > 0.:
                side *= -1.
            # If the defender is coming out of a kick, receive that foot on
            # its own side of the stance rather than crossing the planted ankle.
            if i and beats[i-1].actor != b.actor and beats[i-1].move == "kick":
                side = beats[i-1].sign
            elif i+1 < len(beats) and beats[i+1].actor != b.actor and beats[i+1].move == "kick":
                side = beats[i+1].sign
            before = b.frame - (beats[i-1].frame if i else 0)
            after = beats[i+1].frame-b.frame if i+1 < len(beats) else fps
            room = min(before, after)*30./fps
            bound = .344 if b.move == "kick" and not b.airborne else .292
            beats[i] = replace(b, evasion=side*(bound+.115*ease((room-6.)/6.)))
    return fps, count, beats, weapon


@dataclass
class Stance:
    tick: float
    angle: float
    anchors: tuple
    plants: tuple
    beat: Beat | None
    nominal: tuple
    chamber: Beat | None = None


def stop(tick, angle, anchors, beat, closing=False):
    # Cache plants in WORLD space. Rotating a stance in the fighters' basis
    # after solving a lock makes the supporting foot orbit the origin.
    plants = []
    nominal = anchors
    if beat and beat.evasion and not closing:
        # Work in the current line of action. The target stays at the
        # original stance while the defender steps diagonally off that line.
        d = 1-beat.actor
        retreat = (.125 if beat.move == "kick" and not beat.airborne else .064)+.11*abs(beat.evasion)
        anchors = tuple(offset(p, d, -retreat, beat.evasion) if i == d else p
                        for i, p in enumerate(anchors))
    for i, center in enumerate(anchors):
        feet = {}
        attack = beat and i == beat.actor
        strong = beat and beat.move in ("kick", "slash", "cross")
        lead = 1 if i == 0 else -1
        reach = .214 if not attack else .252 if strong else .226
        if attack:
            reach *= beat.stance
        if closing:
            reach = .284 if not attack else .195
        for side, sign in SIDES.items():
            front = lead*sign
            spread = .149 if not attack else .183*beat.stance
            if closing and not attack:
                spread = .224
            yaw = (.088 if front > 0 else .61)*sign
            if beat and beat.move == "kick" and attack and beat.side != side:
                yaw = sign*.78
            shift = 0.
            if beat and beat.evasion and not attack and not closing:
                shift = sign*beat.evasion*.205
                spread = .19
                yaw -= beat.evasion*.656
            foot = offset(center, i, front*reach+shift, sign*spread, ANKLE_HEIGHT)
            feet[side] = (rotate(foot, angle), yaw+angle)
        plants.append(feet)
    return Stance(tick, angle, anchors, tuple(plants), None if closing else beat, nominal)


def strike_distance(b, tick, angle):
    """Solve centre spacing from the pose and the working radius of the limb.

    At an authored contact the support position and the skeleton are local to
    each fighter. Translating the two centres only changes the longitudinal
    reach. An artist's additional world offset stays independent of spacing.
    """
    if b.move == "slash" and b.response == "block":
        return 2.03
    base = 1.76 if b.move == "slash" else 1.2
    actors = tuple(offset(ZERO, i, -.5*base) for i in (0, 1))
    s = stop(tick, angle, actors, b)
    body = []
    for actor in (0, 1):
        anchor, feet = support((s, s, 0., angle), actor)
        if b.move == "kick" and b.actor == actor:
            feet.pop(b.side)
        body.append(torso(actor, anchor, feet, gesture(actor, tick, [(b, 0.)])))
    mark, direction = mark_for(b, body, actors, angle)
    mark = sub(mark, rotate(b.adjust, -angle))
    arm_base = body[b.actor]["shoulder."+b.side]
    if b.move == "kick":
        root = body[b.actor]["hip."+b.side]
        target = sub(sub(mark, mul(direction, b.radius)), strike_toe(b.actor))
        reach = (THIGH+SHIN)*.956
    elif b.move == "slash":
        root = arm_base
        target = sub(mark, mul(cut_direction(b), BLADE))
        reach = (UPPER_ARM+LOWER_ARM+FIST)*.78
    else:
        root = arm_base
        target = add(mark, mul(direction, -b.radius))
        if b.response == "dodge":
            target = offset(target, b.actor, .058, -b.sign*.073)
        fraction = .95 if b.move != "hook" else .73
        reach = (UPPER_ARM+LOWER_ARM+FIST)*fraction
    x, y, z = sub(target, root)
    goal = sqrt(max(0., reach**2-y*y-z*z))
    return clamp(base+goal-(1-2*b.actor)*x, 1.00, 2.16)


def choreography(beats, fps, count):
    """Set the line of action, the distance for each strike and the step order."""
    stops = []
    centre = ZERO
    turn = -.186
    for i, event in enumerate(beats):
        if i:
            last = beats[i-1]
            gap = (event.frame-last.frame)*30./fps
            # Advance behind a combination. An answered strike yields space
            # to the counter instead of forcing both roots back to centre.
            chain = last.actor == event.actor
            carry = .184 if last.response == "hit" else .126 if chain else .064
            drive = min(1., gap/10.)
            centre = offset(centre, last.actor, carry*drive*last.power, .026*last.sign)
            if last.evasion:
                centre = offset(centre, last.actor, .0, -.34*last.evasion)
            centre = clamp(centre[0], -.72, .72), clamp(centre[1], -.23, .23), 0.
            step_angle = (.26 if last.evasion else .21)*drive
            turn += clamp(.221*sin(i*1.15-1.1)-turn-.63*last.evasion, -step_angle, step_angle)
        space = strike_distance(event, event.frame*30./fps, turn)
        axis = offset(centre, event.actor, .14*event.pressure)
        anchors = tuple(offset(axis, a, -.5*space) for a in (0, 1))
        stops.append(stop(event.frame*30./fps, turn, anchors, event))
    first = stops[0]
    if first.tick > 4.:
        compact = beats[0].move == "kick" and first.tick <= 12.
        start_back = 1.46 if beats[0].airborne else .047 if compact else .236
        # A short edit can start in the middle of a step. Show only the
        # remaining approach instead of squeezing the full stride into it.
        run = 1. if beats[0].move == "kick" else clamp((first.tick-4.)/6.)
        approach = tuple(offset(p, a, run*(-start_back if a == beats[0].actor else -.047), -.043*run)
                         for a, p in enumerate(first.nominal))
        initial_step = 24. if beats[0].airborne else 13.5 if beats[0].move == "kick" else 11.
        angle = first.angle-(.028 if beats[0].evasion else .095)*run
        entry = stop(max(0., first.tick-initial_step), angle, approach, None)
        if compact:
            # A tight opening kick needs its pivot planted from frame zero.
            # Waiting for an extra shuffle forces the boot to drop and rise
            # again within a handful of samples as the strike starts.
            a, leg = beats[0].actor, support_side(beats[0].side)
            entry.plants[a][leg] = first.plants[a][leg]
            entry = replace(entry, chamber=beats[0])
        stops.insert(0, entry)
    last = stops[-1]
    tail = (count-1)*30./fps
    if tail - last.tick > 6.:
        step = .335 if beats[-1].response == "hit" else .128
        end = tuple(offset(p, a, .019 if a == beats[-1].actor else -step, .061)
                    for a, p in enumerate(last.anchors))
        stops.append(stop(min(tail, last.tick+14.), last.angle+.138, end, beats[-1], True))
    return stops


def step_at(stops, tick):
    land = stops[-1]
    if tick <= stops[0].tick:
        return stops[0], stops[0], 0., stops[0].angle
    for i in range(1, len(stops)):
        land = stops[i]
        if tick <= land.tick:
            push = stops[i-1]
            start = max(push.tick, land.tick-15.)
            u = clamp((tick-start-1.25)/(land.tick-start-2.50))
            angle = push.angle+(land.angle-push.angle)*ease(u)
            return push, land, u, angle
    return land, land, 0., land.angle


def support(stage, actor):
    a, b, t, angle = stage
    origin, destination = a.anchors[actor], b.anchors[actor]
    advancing = (destination[0]-origin[0])*(1-2*actor) >= 0
    lead = "L" if (actor == 0) == advancing else "R"
    before = a.beat if a.beat and a.beat.actor == actor and a.beat.move == "kick" else None
    after = b.beat if b.beat and b.beat.actor == actor and b.beat.move == "kick" else None
    # The standing leg lands before chamber and only releases on the way out.
    if before:
        lead = before.side
    elif after:
        lead = "L" if after.side == "R" else "R"
    elif b.beat and b.beat.evasion and b.beat.actor != actor:
        lead = "L" if b.beat.evasion > 0. else "R"
    elif a.beat and a.beat.evasion and a.beat.actor != actor:
        lead = "R" if a.beat.evasion > 0. else "L"
    root = mix(origin, destination, ease(t))
    feet = {}
    for side in SIDES:
        first = side == lead
        if before and after and before.side == after.side:
            # Plant the returning leg in time for the other foot to shift
            # between same-side kicks. Only then lift the kicking leg again.
            u = clamp(t/.31 if first else (t-.31)/.38)
        elif before and after:
            u = clamp(t/.5 if first else (t-.5)/.5)
        else:
            split_in = .406 if after else .5
            split_out = .594 if before else .5
            u = clamp(t/split_in if first else (t-split_out)/(1.-split_out))
        start, from_yaw = a.plants[actor][side]
        end, to_yaw = b.plants[actor][side]
        step = dist(start, end)
        arc = sin(pi*u)**2
        lift = arc * min(.087, step*.42)
        # On a shuffle, transfer via the ball of the foot, then swing the toe
        # up for landing. Avoid pitching an elevated toe below the ground.
        # Start the tilt after toe clearance. On a short step the old
        # pitch cancelled most of the initial lift while the foot moved.
        pitch = clamp((u-.514)*2., -1., 1.)*lift*4.7*ease(lift/.016)
        foot = add(mix(start, end, ease(u)), mul(Z, lift))
        yaw = from_yaw + (to_yaw-from_yaw)*ease(u)
        if not first and u == 0. and not before and not after:
            # Peel the heel during push-off. The toe stays planted in world
            # space until the ankle actually swings into the next stance.
            pitch = -.292*pulse(t, .0, .189, .264, .475)
            toe = add(foot, shoe_offset(actor, yaw, 0., .158))
            foot = sub(toe, shoe_offset(actor, yaw, pitch, .158))
        feet[side] = rotate(foot, -angle), yaw-angle, pitch
        if step > .06:
            # Counterbalance the swinging side on the planted leg.
            root = offset(root, actor, 0., -SIDES[side]*arc*min(.044, step*.206))
    return root, feet


def phases(beats, frame, fps):
    # Local time is in thirtieths of a second at every output cadence.
    times = []
    for i, b in enumerate(beats):
        dt = (frame-b.frame)*30./fps
        duration = b.length*(b.windup if dt < 0 else 1.)
        if abs(dt) > duration:
            continue
        adjacent = i-1 if dt < 0 else i+1
        if 0 <= adjacent < len(beats):
            gap = abs(beats[adjacent].frame-b.frame)*30./fps
            duration = min(duration, gap)
        dt = dt*b.length/duration
        if abs(dt) < b.length:
            times.append((b, dt))
    return times


def gesture(actor, tick, times):
    phase = tick*.37 + actor*2.3
    p = Action(shift=.019*sin(phase), side=.012*sin(phase*.7),
               lift=.014*cos(phase*1.16), lean=.142+.018*sin(phase),
               yaw=-.24+.069*sin(phase*.77), hip=-.18+.045*sin(phase*.84),
               chin=-.105+.022*sin(phase*.63))
    if actor:
        p.yaw += .346
        p.hip += .388
        p.lift -= .028
        p.lean += .049
        p.roll += .072
    p.tilt += .096*sin(.43*tick+1.32*actor)
    for b, dt in times:
        t = dt/b.length
        coil = pulse(t, -1., -.62, -.53, -.1)
        press = pulse(t, -.66, -.113, .086, .88)
        follow = pulse(t, -.13, .23, .29, .96)
        sign, power = b.sign, b.power
        if b.actor == actor:
            jab, hook = b.move == "jab", b.move == "hook"
            kick, slash = b.move == "kick", b.move == "slash"
            effort = .72+.28*power
            p.shift += (-.067*coil + (.159 if kick else .11)*press + .035*follow)*effort
            p.lift += -.060*coil + (.028 if kick else .011)*press - .034*follow
            if actor:
                p.yaw -= .346*press
                p.hip -= .388*press
            p.yaw += sign*(.406*coil - (.54 if jab else .84)*press - .31*follow)*effort
            p.hip += sign*(.28*coil - (.56 if kick else .28)*press - .16*follow)
            p.lean += .017*coil + (-.39 if kick else .165 if not hook else .089)*press
            p.side += sign*(.045*coil - (.128 if kick else .02)*press)
            p.roll += sign*(.053*coil - (.18 if kick else .042)*press -.09*follow)
            p.tilt += sign*(.15*press + (.14 if slash else -.065)*coil)
            p.turn += sign*(.125*coil - .089*press - .211*follow)
            p.chin -= .07*press + .127*coil - .094*follow
            if b.counter:
                p.lift -= .08*coil
                p.roll += sign*(.126*coil - .102*press)
                p.lean += .096*press
                p.tilt -= sign*.224*press
                p.chin += .096*coil
        elif b.evasion:
            plant = pulse(t, -.925, -.16, .093, .91)
            line = b.evasion*plant
            p.lift -= .12*plant
            p.shift -= .026*plant
            p.side += .123*line
            p.lean += .113*plant
            p.roll += (.14 if b.move == "kick" else -.067)*line
            p.yaw -= 1.07*line
            p.hip -= .67*line
            p.turn -= .982*line
            p.chin += .049*plant
            p.tilt += .3*line
        elif b.response == "dodge":
            slip = pulse(t, -.74, -.06, .10, .87)
            # Roll under a hand arc and let the fist pass the far cheek before
            # returning. Pull the chin back rather than crouching straight down.
            if b.move in ("jab","cross","hook") and b.adjust == ZERO:
                turn = pulse(t, -.68, -.08, .17, .84)
                p.lean -= .122*turn
                p.shift -= .031*turn
                p.roll += sign*.054*turn
                p.lift -= .04*turn
            p.lift -= (.07 if b.move == "kick" else .178)*slip
            p.shift -= .113*slip
            p.side += sign*.081*slip
            p.lean += (-.29 if b.move == "kick" else .185)*slip
            p.roll += sign*.31*slip
            p.turn -= sign*.27*slip
            p.yaw += sign*.48*slip
            p.hip += sign*.21*slip
            p.chin += .21*slip
        elif b.response == "hit":
            # Let the shoulders take a quick punch over a slightly longer
            # interval than the head snap. Keep the blade and leg arcs intact.
            deep = b.move in ("kick", "cross", "slash")
            recoil = pulse(t, 0., .31, .37, 1.) if deep else pulse(t, 0., .38, .42, 1.)
            snap = pulse(t, 0., .2, .28, .76)
            p.shift -= .117*recoil*power
            p.yaw += sign*.64*recoil
            p.hip += sign*.28*recoil
            p.lift -= .085*recoil
            p.lean += (.21 if deep else -.33)*recoil
            p.roll += sign*.15*recoil
            p.turn += sign*(.47 if deep else .89)*snap
            p.chin += (-.36 if deep else .4)*snap
        else:
            brace = pulse(t, -.68, -.12, .07, .79)
            recoil = pulse(t, 0., .23, .27, .87)
            p.shift -= .024*brace + .052*recoil*power
            p.lift -= .046*brace + .033*recoil
            p.yaw += sign*(.27*brace+.20*recoil)
            p.roll += sign*.08*brace
            p.lean += .07*brace-.17*recoil
            p.chin -= .08*brace
    return p


def recovery(beats, frame, fps):
    """Carry momentum through the space between contacts, including the exit."""
    for i in range(len(beats)-1, -1, -1):
        previous = beats[i]
        if previous.frame > frame:
            continue
        t = (frame-previous.frame)*30./fps
        if i+1 == len(beats):
            return previous, pulse(t, .5, 5., 16., 27.), True
        end = min((beats[i+1].frame-previous.frame)*30./fps, 17.)
        return previous, pulse(t, .2, .36*end, .56*end, end), False
    return None, 0., False


def momentum(p, actor, carry):
    b, weight, ending = carry
    if not weight:
        return
    sign = b.sign
    if b.actor == actor:
        p.roll -= sign*.074*weight
        p.hip -= sign*.166*weight
        p.yaw -= sign*.234*weight
        p.shift += (.043 if ending else .011)*weight
        p.lift -= .034*weight
        p.chin -= .117*weight
        p.tilt -= sign*.12*weight
    elif b.response == "hit":
        p.lift -= (.141 if ending else .079)*weight
        p.shift -= (.073 if ending else .021)*weight
        p.roll += sign*.178*weight
        p.lean += (.342 if ending else .188)*weight
        p.chin -= (.34 if ending else .175)*weight
        p.turn += sign*.283*weight
        p.yaw += sign*.628*weight
        p.hip += sign*.243*weight
        p.tilt += sign*.19*weight
    elif b.evasion:
        p.lift -= .082*weight
        p.turn -= .56*b.evasion*weight
        p.yaw -= .43*b.evasion*weight
        p.lean += .128*weight
        p.roll -= .167*b.evasion*weight
    elif b.response == "dodge":
        p.lift -= .083*weight
        p.side += sign*.043*weight
        p.roll += sign*.145*weight
        p.lean += .086*weight
        p.chin += .093*weight
    else:
        p.yaw += sign*.24*weight
        p.roll -= sign*.11*weight
        p.chin -= .14*weight


def trailing_guard(pose, actor, carry, tick):
    targets = {}
    b, mix_in, ending = carry
    for side, sign in SIDES.items():
        rhythm = .37*tick + .6*sign + actor*pi
        hand = offset(guard(pose, actor, side), actor, .033*sin(rhythm), sign*.027*cos(rhythm*.628),
                      .065*sin(.8*rhythm+.53*actor))
        if b is not None and mix_in:
            shoulder = pose["shoulder."+side]
            if b.actor == actor:
                if side == b.side:
                    follow = offset(shoulder, actor, .342, sign*.112, -.119)
                else:
                    follow = offset(shoulder, actor, .198, sign*.015, .081)
            elif b.response == "hit":
                reach = .369 if sign == b.sign else .147
                follow = offset(shoulder, actor, reach, .21*sign, -.283 if ending else -.18)
            elif b.response == "dodge":
                follow = offset(shoulder, actor, .229, .192*sign, -.231 if sign != b.sign else .078)
            else:
                follow = offset(shoulder, actor, .19, .164*sign, -.139 if sign == b.sign else .127)
            hand = mix(hand, follow, mix_in)
        targets[side] = hand
    return targets


def mark_for(b, body, anchors, angle):
    """Plan the two contact surfaces in one space before solving either arm."""
    a, s = b.actor, b.sign
    defender = body[1-a]
    sword = b.move == "slash"
    kick = b.move == "kick"
    hook = b.move == "hook"
    direction = unit(offset(ZERO, a, 1., -s*(.9 if hook else .12), .08 if kick else 0.))
    if b.response == "dodge":
        # Commit to the pre-slip position rather than homing onto the head.
        mark = offset(anchors[1-a], a, -.19, -.014*s, 1.46 if b.airborne else 1.2 if kick else 1.433)
    elif b.response == "block":
        if sword:
            mark = add(mix(body[a]["neck"], defender["neck"], .57), offset(ZERO, a, 0., -.055*s, .128))
        else:
            mark = offset(defender["chest"], a, -.359 if not kick or b.airborne else -.26,
                          s*(.103 if hook else .074), .14 if b.airborne else -.078 if kick else .055 if b.counter else .153)
    elif b.move in ("cross", "kick", "slash"):
        mark = offset(defender["chest"], a, -.135 if sword else -.126, s*.021, .07 if b.airborne else -.048 if kick else .01)
    else:
        mark = add(defender["head"], mul(direction, -.103))
        mark = add(mark, mul(Z, -.033))
    return add(mark, rotate(b.adjust, -angle)), direction


def attack(t, start, hold, end):
    # Maintain speed into the downbeat. Ease out only during recovery.
    if t < 0.:
        u = clamp((t-start)/-start)
        return u*u*(1.7-.7*u)
    return ease((end-t)/(end-hold))


def action_arms(b, dt, mark, direction, body, targets, flare, weapon):
    a, s, side = b.actor, b.sign, b.side
    d = 1-a
    t = dt/b.length
    hook = b.move == "hook"
    kick = b.move == "kick"
    coil = pulse(t, -.965, -.52, -.40, 0.)
    press = attack(t, -.57 if hook else -.50, .033, .65)
    follow = pulse(t, 0., .19, .25, .75)
    rear = "L" if side == "R" else "R"
    if not kick:
        prep = offset(body[a]["neck"], a, .08, s*(.33 if hook else .218), -.12 if hook else -.064)
        path = mix(targets[a][side], prep, coil)
        goal = add(mark, mul(direction, -b.radius))
        if b.response == "dodge":
            goal = offset(goal, a, .058, -s*.073, 0.)
        path = mix(path, goal, press)
        # A hook travels around the guard. The rebound crosses the centreline
        # and the other hand protects the cheek instead of dropping to rest.
        arc = sin(pi*clamp((t+.45)/.45))**2
        rise = .088 if hook else -.039
        if b.counter:
            # The vertical arc accelerates as height / duration squared.
            # Keep a full hook's rise, but shorten it on a faster counter.
            rise = .176*min(1., (b.length*b.windup/9.)**2)
        path = offset(path, a, -.044*follow, s*((.215 if hook else .052)*arc - .091*follow),
                      rise*arc-.057*follow)
        targets[a][side] = path
        flare[a][side] = (.92 if hook else .34)*pulse(t, -.88, -.32, .18, .8)
    counter = offset(body[a]["shoulder."+rear], a, .219, -s*.165, -.09) if kick else offset(
        body[a]["neck"], a, .103, -s*.149, .036)
    if not kick and weapon.get(a) == rear:
        # A folded blade has 104 mm of grip behind the knuckles. Leave room
        # for it when raising the free arm beside the cheek.
        counter = offset(body[a]["neck"], a, .134, -s*.218, .036)
    targets[a][rear] = mix(targets[a][rear], counter, pulse(t, -.62, -.04, .15, .94))
    if kick:
        targets[a][side] = mix(targets[a][side], offset(body[a]["shoulder."+side], a, .052, s*.337, -.302),
                               pulse(t, -.53, -.08, .14, .84))
    if b.evasion:
        avoid = pulse(t, -.9, -.21, .16, .91)
        for key, sign in SIDES.items():
            # Keep the closest arm close to the ribs to clear the missed
            # strike. Cock the far arm instead of relaxing into a low dodge.
            close = sign*b.evasion < 0.
            target = offset(body[d]["shoulder."+key], d, .17 if close else .12,
                            sign*(.078 if close else .152), .024 if close else .152)
            if close and kick:
                lateral = .079 if weapon.get(d) == key else -.014
                target = offset(body[d]["shoulder."+key], d, .119, lateral*sign, .202)
                flare[d][key] = -.127*avoid
            targets[d][key] = mix(targets[d][key], target, avoid)
    elif b.response == "dodge":
        # Slip behind the near glove. Draw it toward the ribs in chest
        # space and turn the elbow out to keep the forearm off the torso.
        slip = pulse(t, -.73, -.10, .22, .84)
        inside = offset(body[d]["chest"], d, .212, -s*.238, .021)
        targets[d][rear] = mix(targets[d][rear], inside, slip)
        flare[d][rear] = .83*slip
    if b.response == "block":
        guard_side = rear
        brace = pulse(t, -.77, -.105, .05, .78)
        guard_target = add(mark, mul(direction, GUARD))
        targets[d][guard_side] = mix(targets[d][guard_side], guard_target, brace)
        flare[d][guard_side] = .47*brace
    if b.response == "hit":
        opening = pulse(t, -.58, -.077, .04, .53)
        if hook or b.move == "cross":
            broken = offset(body[d]["shoulder."+rear], d, .218, -s*.219, -.173)
            targets[d][rear] = mix(targets[d][rear], broken, opening)
        recoil = pulse(t, 0., .36, .41, 1.)
        for key, sign in SIDES.items():
            response = offset(body[d]["shoulder."+key], d, .199, sign*(.171+.085*b.power), -.148)
            targets[d][key] = mix(targets[d][key], response, recoil)


def strike_toe(actor):
    return shoe_offset(actor, 0., .63, .158)


def cut_direction(b):
    if b.response == "dodge":
        return heading(b.actor, 0.)
    return unit(offset(ZERO, b.actor, .984, -b.sign*.113, .213))


def kick_window(b, stage):
    # A chamber never lifts against an airborne supporting foot. The
    # synchronized step reaches its support mark first, even at edited tempos.
    push, land, u, _ = stage
    if push.chamber is b:
        return 1.
    if push is not land:
        if all(s.beat and s.beat.move == "kick" and s.beat.actor == b.actor for s in (land, push)):
            limit = .31 if push.beat.side == land.beat.side else .5
            position = u if push.beat is b else 1.-u
            return ease((limit-position)/(limit*.85))
        if land.beat is b:
            weight = ease((u-.406)/.405)
        elif push.beat is b:
            weight = ease((.594-u)/.563)
        else:
            weight = 1.
        return weight
    return float(push.beat is b)


def leg_arc(hip, source, goal, amount):
    """Swing around the hip, avoiding an over-folded knee near the groin."""
    a, b = sub(source, hip), sub(goal, hip)
    radius = (1.-amount)*hypot(*a) + amount*hypot(*b)
    return add(hip, mul(swing(a, b, amount), radius))


def kicking_foot(b, dt, mark, direction, body, planted, stage):
    t = dt/b.length
    a, s = b.actor, b.sign
    ankle, yaw, pitch = planted
    raise_leg = pulse(t, -.81, -.418, .253, .81)
    thrust = attack(t, -.41, .013, .367)
    weight = kick_window(b, stage)
    raise_leg = min(raise_leg, weight)
    thrust = min(thrust, weight)
    hip = body[a]["hip."+b.side]
    gather = offset(hip, a, .342+.043*t, s*(.13-.067*t), -.176-.164*max(0.,t))
    ankle = leg_arc(hip, ankle, gather, raise_leg)
    yaw *= 1.-raise_leg
    pitch = pitch*(1.-raise_leg)-.20*raise_leg
    # The front of the shoe (near the toe) is a rigid offset from the ankle.
    point = add(mark, mul(direction, -b.radius))
    ankle = leg_arc(hip, ankle, sub(point, strike_toe(a)), thrust)
    pitch += thrust*(.63-pitch)
    floor = SHOE-min(shoe_offset(a, yaw, pitch, k)[2] for k in (-.057, .158))
    # Lift off with the chamber. Squaring the eased phase delayed the
    # foot's rise and dragged a low toe sideways at the end of the kick.
    floor += .048*sin(pi*raise_leg)
    ankle = ankle[0], ankle[1], max(floor, ankle[2])
    return ankle, yaw, pitch


def swords(b, dt, mark, body, targets, flare, blades, weapon):
    t = dt/b.length
    a, d = b.actor, 1-b.actor
    s, side = b.sign, b.side
    coil = pulse(t, -.94, -.57, -.435, -.028)
    reach = attack(t, -.46, .018, .72)
    follow = pulse(t, 0., .22, .29, .68)
    # A light rising cut and a heavy overhead cut share one measured
    # crossing but have different paths in and through the bind.
    rising = ease((1.15-b.power)/.29)
    prep = offset(body[a]["neck"], a, .058+.19*rising, (.328+.08*rising)*s, .243-.51*rising)
    hand = mix(targets[a][side], prep, coil)
    if b.response == "block":
        goal = offset(body[a]["chest"], a, .544-.085*rising, s*(.198-.068*rising), .018+.194*rising)
    else:
        goal = sub(mark, mul(cut_direction(b), BLADE))
    hand = mix(hand, goal, reach)
    trailing_side = .064*s if b.evasion else -.191*s
    hand = offset(hand, a, (.015-.035*rising)*follow, trailing_side*follow, (-.136+.33*rising)*follow)
    # Leave enough bend for the wrist to wrap around the hilt on release.
    # At the contact itself follow is zero and the blade still hits its mark.
    if follow > 0.:
        shoulder = body[a]["shoulder."+side]
        ray = sub(hand, shoulder)
        span = hypot(*ray)
        excess = span-(UPPER_ARM+LOWER_ARM+.03)
        if excess > 0.:
            reserve = excess-.018*(1.-exp(-excess/.018))
            hand = add(shoulder, mul(ray, 1.-follow*reserve/span))
    targets[a][side] = hand
    flare[a][side] = .6*pulse(t, -.85, -.45, .08, .7)
    up = unit(offset(ZERO, a, -.38+.67*rising, .47*s, 1.-1.76*rising))
    line = swing(blades[a], up, coil)
    line = swing(line, sub(mark, hand), reach)
    if b.response == "block":
        bevel = pulse(t, -.33, -.176, -.109, 0.)
        line = unit(offset(line, a, 0., s*.196*bevel, 0.))
    finish = unit(offset(ZERO, a, .86, -.58*s, -.26+.96*rising))
    if b.evasion:
        # Cut through the vacated line and recover on the outside. A
        # follow-through into the escape lane can catch the raised guard.
        finish = unit(offset(ZERO, a, .781, .96*b.evasion, -.37+.834*rising))
    blades[a] = swing(line, finish, follow)
    if b.response != "block":
        duck = pulse(t, -.76, -.20, .42, .99)
        lower = unit(offset(ZERO, d, .064, SIDES[weapon[d]]*.79, -.53))
        blades[d] = swing(blades[d], lower, duck)
    if b.response == "block":
        key = weapon[d]
        guard = pulse(t, -.66, -.044, .078, .73)
        grip = offset(body[d]["chest"], d, .413, .226*SIDES[key], .074)
        targets[d][key] = mix(targets[d][key], grip, guard)
        blades[d] = swing(blades[d], sub(mark, grip), guard)
        flare[d][key] = .56*guard


def blade_guard(beats, frame):
    """Keep weapons in the same hands, angled out on unarmed beats."""
    prev = None
    for b in beats:
        if frame < b.frame:
            left = float((prev or b).move != "slash")
            right = float(b.move != "slash")
            if prev is None or left == right:
                return right
            along = (frame-prev.frame)/(b.frame-prev.frame)
            # Begin clearing early for a punch. Recover an armed guard well
            # before the next attack starts.
            u = ease((along-.27)/.49)
            return (1-u)*left+u*right
        prev = b
    return float(prev.move != "slash")


def guard_grip(body, goal, blade, side, times):
    """Keep the end of the hilt clear on the way in and out of a high guard."""
    # A sword behind the fingers can catch the face even when the fist is
    # clear. Leave the actual contact untouched and ease into the correction
    # only when the pommel enters the face or shoulder envelope.
    def reserve(depth):
        return depth-.014*(1.-exp(-depth/.014)) if depth > 0. else 0.

    freedom = min((ease(abs(dt)/(.26*b.length)) for b, dt in times), default=1.)
    # A parry release and the next wind-up can line the reach up with
    # the shaft. Leave room for the wrist cone without changing the
    # blade direction or moving the contact itself.
    reach = dot(sub(goal, body["shoulder."+side]), blade)
    limit = UPPER_ARM + .80*LOWER_ARM + .529*FIST
    if reach > limit-.024:
        goal = sub(goal, mul(blade, freedom*reserve(reach-limit+.024)))
    shaft = mul(blade, .104)
    axis, face = nearest_pair(goal, sub(goal, shaft), body["head"], body["neck"])
    clear = reserve(.145-dist(axis, face))
    if clear:
        goal = add(goal, mul(unit(sub(axis, face), blade), freedom*clear))
    ray = sub(goal, body["shoulder."+side])
    extend = reserve(.146-hypot(*sub(ray, shaft)))
    return add(goal, mul(unit(ray), freedom*extend)) if extend else goal


def sample(frame, fps, beats, stops, weapon):
    tick = frame*30./fps
    times = phases(beats, frame, fps)
    carry = recovery(beats, frame, fps)
    stage = step_at(stops, tick)
    angle = stage[-1]
    body, feet, anchors = [], [], []
    stow = blade_guard(beats, frame) if weapon else 0.
    # Keep the wind-up and parry clear. Let the tip settle into a low
    # guard only outside the .72 release window used by swords().
    drop = 0.
    if stow:
        settle = min((ease((abs(dt)/b.length-.72)/.28) for b, dt in times
                      if b.move == "slash"), default=1.)
        drop = .31 * settle * stow**4
    targets, flare, blades = [], [], []
    for actor in (0, 1):
        anchor, plant = support(stage, actor)
        free = {b.side for b, dt in times if b.actor == actor and b.move == "kick" and abs(dt/b.length) < .81 and kick_window(b, stage) > 0.}
        act = gesture(actor, tick, times)
        momentum(act, actor, carry)
        pose = torso(actor, anchor, {k: v for k, v in plant.items() if k not in free}, act)
        body.append(pose)
        feet.append(plant)
        anchors.append(anchor)
        targets.append(trailing_guard(pose, actor, carry, tick))
        flare.append({s: 0. for s in SIDES})
        if weapon:
            key = weapon[actor]
            sign = SIDES[key]
            targets[actor][key] = offset(pose["chest"], actor, .326, .172*sign, -.024)
            upright = offset(ZERO, actor, .72, -.112*sign, .69)
            folded = offset(ZERO, actor, -.083, .925*sign, -.387-drop)
            blades.append(swing(upright, folded, stow))
    contact = None
    for b, dt in times:
        if b.evasion:
            hold = next(s for s in stops if s.beat is b)
            mark, direction = mark_for(b, body, hold.nominal, hold.angle)
            mark = rotate(mark, hold.angle-angle)
            direction = rotate(direction, hold.angle-angle)
        else:
            mark, direction = mark_for(b, body, anchors, angle)
        if b.frame == frame:
            contact = b, rotate(mark, angle), rotate(direction, angle)
        if b.move == "slash":
            swords(b, dt, mark, body, targets, flare, blades, weapon)
        else:
            action_arms(b, dt, mark, direction, body, targets, flare, weapon)
            if b.move == "kick":
                a, side = b.actor, b.side
                feet[a][side] = kicking_foot(b, dt, mark, direction, body, feet[a][side], stage)
    for i in (0, 1):
        for side in SIDES:
            goal = targets[i][side]
            if weapon.get(i) == side:
                goal = guard_grip(body[i], goal, blades[i], side, times)
            arm(body[i], i, side, goal, flare[i][side])
            leg(body[i], i, side, *feet[i][side])
        if weapon:
            h = body[i]["hand."+weapon[i]]
            body[i]["grip"] = h
            body[i]["tip"] = add(h, mul(blades[i], BLADE))
        body[i] = {k: rotate(v, angle) for k, v in body[i].items()}
    return body, contact


def support_side(attack):
    return "L" if attack == "R" else "R"


def mass_center(body):
    """An approximate mass distribution for the paired cast, in metres."""
    mass = ZERO
    for part, weight in (("head", .08), ("chest", .23), ("spine", .08), ("pelvis", .23)):
        mass = add(mass, mul(body[part], weight))
    for side in SIDES:
        for part, weight in (("hip", .047), ("knee", .067), ("ankle", .028),
                             ("shoulder", .014), ("elbow", .020), ("wrist", .014)):
            mass = add(mass, mul(body[part+"."+side], weight))
    return mass


def in_space(body, yaw=0., translation=ZERO):
    return {key: add(rotate(v, yaw), translation) for key, v in body.items()}


def flying_pose(b, t, height, strike):
    """Pose at normalized launch (-1), contact (0) or landing (+1)."""
    a, sign = b.actor, b.sign
    incoming = ease(.5+.5*t)
    load = pulse(t, -1., -.52, -.12, .98)
    twist = pulse(t, -.84, 0., .16, 1.)
    extend = attack(t, -.73, .02, .89)
    release = ease(t)
    p = Action(lean=.09+.26*incoming-.64*twist,
               roll=sign*(.078-.39*load), yaw=sign*(-.35+.86*twist-.14*incoming),
               hip=sign*(.16-.91*twist+.10*incoming), tilt=sign*(.09-.226*load),
               turn=-sign*(.08+.123*incoming-.17*load), chin=-.08-.117*load-.15*release)
    pose = torso(a, (0., 0., height-.824), {}, p)
    other = support_side(b.side)
    # Drive the leading knee, extend through the intended mark, retract the
    # boot before the supporting leg lands. Arc around the hip, not the floor.
    hip = pose["hip."+b.side]
    chamber = offset(hip, a, .291+.111*load-.506*release, sign*(.135+.057*load),
                     -.465+.278*load-.046*release)
    ankle = leg_arc(hip, chamber, add(hip, strike), extend)
    pitch = -.665-.106*release
    pitch += (.63-pitch)*extend
    leg(pose, a, b.side, ankle, sign*.193*(1.-extend), pitch)
    # Lift and tuck the other leg, retaining a firm toe pivot at both ends.
    pole = pose["hip."+other]
    arc = (1.-t*t)**2
    pitch = -.46+.191*incoming-.621*arc
    yaw = -sign*(.22+.223*arc)
    anchor = offset(pole, a, -.137+.254*incoming-.472*arc, -sign*(.081+.039*arc))
    floor = SHOE-shoe_offset(a, yaw, pitch, .158)[2]
    ankle = anchor[0], anchor[1], floor+arc*(pole[2]-.326-floor)
    leg(pose, a, other, ankle, yaw, pitch)
    # The striking-side arm sweeps behind the trunk. The other forearm
    # crosses the jaw line, leading the landing and subsequent counter.
    rear = offset(pose["shoulder."+b.side], a, .084-.408*twist+.13*release,
                  sign*(.239+.12*twist), -.146-.077*incoming)
    guard_target = offset(pose["neck"], a, .293+.063*load, -sign*(.143-.055*twist),
                          .10-.15*twist-.193*release)
    arm(pose, a, b.side, rear, .62*twist)
    arm(pose, a, other, guard_target, .2*twist)
    return pose


def ballistic_poses(b, mark, direction, fps, half):
    """Prescribe a projectile arc to the mass proxy and preserve the toe mark.

    Endpoint poses are supported, so fix their vertical positions first.
    Adapt the hip height and launch distance to the actual opponent. A
    requested offset is applied afterwards to stay inside the reach bounds.
    """
    h = half/fps
    a, s = b.actor, b.sign
    zero = (.743, .0, .12)
    start = flying_pose(b, -1., .921, zero)
    end = flying_pose(b, 1., .866, zero)
    src, dst = mass_center(start), mass_center(end)
    apex = .5*(src[2]+dst[2]) + .5*9.81*h*h
    target = sub(mark, mul(direction, b.radius))
    base = sub(sub(target, b.adjust), strike_toe(a))
    height = 1.1
    for _ in range(6):
        rise = clamp(base[2]-height, -.376, .412)
        lateral = -.081*s*b.stance
        reach = .954*(THIGH+SHIN)
        forward = sqrt(reach**2-rise**2-lateral**2)
        strike = offset(ZERO, a, forward, lateral, rise)
        pose = flying_pose(b, 0., height, strike)
        center = mass_center(pose)
        height += apex-center[2]
    contact_pose = pose
    toe = pose["toe."+b.side]
    place = add(center, sub(sub(target, b.adjust), toe))
    place = place[0], place[1], apex
    velocity = offset(ZERO, a, 1.44+.38*(b.power-1.)+.137*b.pressure, -.119*s,
                      (dst[2]-src[2])/(2*h))
    poses = []
    for k in range(-half, half+1):
        t = k/half
        sec = k/fps
        want = add(add(place, mul(velocity, sec)), mul(Z, -.5*9.81*sec*sec))
        y = .921+.5*(t+1.)*(.866-.921)+(1.-t*t)*(height-.8935)
        pose = flying_pose(b, t, y, strike)
        # The trailing arm is free. Interpolate the authored launch, sweep
        # and landing directions with FK to avoid an overhead IK pole flip.
        first, last = (start, contact_pose) if t < 0. else (contact_pose, end)
        for root, tip, length in (("shoulder", "elbow", UPPER_ARM),
                                  ("elbow", "wrist", LOWER_ARM), ("wrist", "hand", FIST)):
            src, dst = root+"."+b.side, tip+"."+b.side
            axis = swing(sub(first[dst], first[src]), sub(last[dst], last[src]),
                         ease(t+1. if t < 0. else t))
            pose[dst] = add(pose[src], mul(axis, length))
        pose = in_space(pose, translation=sub(want, mass_center(pose)))
        # Alternate translation and two-link IK for offset marks. Large
        # edits outside reach stay short of the target and get a QA warning.
        if b.adjust != ZERO and abs(t) < .73:
            weight = pulse(t, -.73, 0., 0., .73)
            ankle = add(pose["ankle."+b.side], mul(b.adjust, weight))
            thrust = attack(t, -.73, .02, .89)
            pitch = -.665-.106*ease(t)
            pitch += (.63-pitch)*thrust
            for _ in range(5):
                leg(pose, a, b.side, ankle, s*.193*(1.-thrust), pitch)
                pose = in_space(pose, translation=sub(want, mass_center(pose)))
        poses.append(pose)
    return poses


def shoe(pose, actor, side):
    toe = pose["toe."+side]
    axis = unit(sub(toe, pose["heel."+side]))
    yaw = atan2(axis[1]*(1-2*actor), axis[0]*(1-2*actor))
    return toe, yaw, asin(clamp(axis[2], -1., 1.))


def step_to(actor, start, end, t, lift):
    """Interpolate a toe hold or a step between two full boot poses."""
    toe, yaw, pitch = start
    dst, end_yaw, end_pitch = end
    u = ease(t)
    # Use elapsed step time for height. Easing it twice left the sole
    # dragging along the floor at the start and end of a running stride.
    arc = sin(pi*clamp(t))**2
    yaw += (end_yaw-yaw)*u
    pitch += (end_pitch-pitch)*u-(.248*arc if lift else 0.)
    toe = mix(toe, dst, u)
    toe = toe[0], toe[1], max(SHOE+.215*max(0., sin(pitch)), toe[2]+lift*arc)
    return sub(toe, shoe_offset(actor, yaw, pitch, .158)), yaw, pitch


def run_feet(left, right, b, u, approach):
    result = {}
    a, s = b.actor, b.sign
    other = support_side(b.side)
    entering = min(left[part+other][2] for part in ("heel.", "toe.")) > SHOE+.0001
    leaving = min(right[part+b.side][2] for part in ("heel.", "toe.")) > SHOE+.0001
    for side in SIDES:
        first = shoe(left, a, side)
        last = shoe(right, a, side)
        if approach and entering:
            # A preceding kick can leave the future push-off leg in the air.
            # Recover that side while anchoring the opposite toe first.
            if side == b.side:
                result[side] = step_to(a, first, last, (u-.616)/.384, .057)
            else:
                flat = (last[0], last[1], 0.)
                if u < .616:
                    result[side] = step_to(a, first, flat, u/.616, .046)
                else:
                    result[side] = step_to(a, flat, last, (u-.616)/.384, 0.)
        elif not approach and leaving:
            if side == b.side:
                point = offset(right["pelvis"], a, -.107, .173*s)
                tread = ((point[0], point[1], SHOE), s*.15, 0.)
                if u < .56:
                    result[side] = step_to(a, first, tread, u/.356, .045)
                else:
                    result[side] = step_to(a, tread, last, (u-.735)/.265, .036)
            else:
                flat = (first[0], first[1], 0.)
                if u < .356:
                    result[side] = step_to(a, first, flat, u/.356, 0.)
                else:
                    result[side] = step_to(a, flat, last, (u-.356)/.379, .063)
        elif approach:
            if side == b.side:
                point = offset(mix(left["pelvis"], right["pelvis"], .504), a, .134, s*.163)
                tread = ((point[0], point[1], SHOE), s*.09, 0.)
                if u < .5:
                    result[side] = step_to(a, first, tread, u/.33, .142)
                else:
                    result[side] = step_to(a, tread, last, (u-.695)/.305, .065)
            else:
                # A toe pivot through push-off retains a firm stationary
                # support mark while the heel rises and the knee extends.
                flat = (last[0], last[1], 0.)
                if u < .695:
                    result[side] = step_to(a, first, flat, (u-.33)/.365, .166)
                else:
                    result[side] = step_to(a, flat, last, (u-.695)/.305, 0.)
        elif side == b.side:
            result[side] = step_to(a, first, last, u/.427, .042)
        else:
            flat = (first[0], first[1], 0.)
            if u < .427:
                result[side] = step_to(a, first, flat, u/.33, 0.)
            else:
                result[side] = step_to(a, flat, last, (u-.427)/.573, .096)
    return result

def ground_bridge(left, right, b, t, approach, velocity):
    """Hermite approach or recovery with sequential, reach-limited steps."""
    a, s = b.actor, b.sign
    u = ease(t)
    feet = run_feet(left, right, b, t, approach)
    amount = t*t*(t-1.) if approach else t*(t-1.)**2
    root = add(mix(left["pelvis"], right["pelvis"], u), mul(velocity, amount))
    start = clamp(.94-.94*b.windup, 0., .24)
    load = pulse(t, start, .54/b.windup, .746, 1.) if approach else pulse(t, 0., .28, .47, 1.)
    stride = sin(2*pi*t)*sin(pi*t)**2 if approach else 0.
    root = offset(root, a, .042*load, s*.053*stride, -.114*load*(.7+.3*b.power) if approach else -.121*load)

    def link(start, end):
        return swing(sub(left[end], left[start]), sub(right[end], right[start]), u)

    twist = -.34*s*stride
    lower = rotate(link("hip.R", "hip.L"), twist)
    # The pelvis may travel only as far as both prescribed boot marks allow.
    for _ in range(3):
        for side, sign in SIDES.items():
            hip = add(root, mul(lower, sign*.1))
            delta = sub(hip, feet[side][0])
            if hypot(*delta) > THIGH+SHIN-.004:
                xy = hypot(*delta[:2])
                limit = sqrt(max(.01, (THIGH+SHIN-.004)**2-(.565-feet[side][0][2])**2))
                if xy > limit:
                    root = add(root, mul((delta[0], delta[1], 0.), limit/xy-1.))
                    xy = limit
                height = feet[side][0][2]+sqrt(max(.001, (THIGH+SHIN-.004)**2-xy*xy))
                root = root[0], root[1], min(root[2], height)
    body = {"pelvis": root}
    for name, key, length, lean in (("pelvis", "spine", .18, .14),
                                    ("spine", "chest", .20, .29),
                                    ("chest", "neck", .16, .29),
                                    ("neck", "head", .155, .143),
                                    ("head", "nose", .106, 0.)):
        axis = unit(offset(link(name, key), a, lean*load*(1.76 if approach else 1.), .32*lean*stride))
        body[key] = add(body[name], mul(axis, length))
    rise = unit(sub(body["neck"], body["chest"]))
    shoulders = add(body["chest"], mul(rise, .106))
    upper = rotate(link("shoulder.R", "shoulder.L"), -twist*1.25)
    for side, sign in SIDES.items():
        body["hip."+side] = add(root, mul(lower, .10*sign))
        leg(body, a, side, *feet[side])
        body["shoulder."+side] = add(shoulders, mul(upper, .187*sign))
        origin = body["shoulder."+side]
        reach = mix(sub(left["hand."+side], left["shoulder."+side]),
                    sub(right["hand."+side], right["shoulder."+side]), u)
        hand = offset(add(origin, reach), a, sign*s*.217*stride, sign*.11*load, -.153*load)
        arm(body, a, side, hand, load*.43)
    return body


def jumping_kick(frames, event, yaw, fps, weapon, beats, index):
    b, mark, direction = event
    n, a = b.frame, b.actor
    lead, tail = air_margins(fps)
    half = round(7*fps/30.)
    start, rising, land, end = n-lead, n-half, n+half, n+tail
    # Keep the adjoining beat's existing near-contact hold and, in the case
    # of another air kick, never consume its takeoff or recovery window.
    overlap = round(4*fps/30.)
    if index:
        start = max(start, beats[index-1].frame+overlap)
    if index+1 < len(beats):
        end = min(end, beats[index+1].frame-overlap)
    local = replace(b, adjust=rotate(b.adjust, -yaw))
    flight = ballistic_poses(local, rotate(mark, -yaw), rotate(direction, -yaw), fps, half)
    poses = {rising+j: p for j, p in enumerate(flight)}
    for approach, first, last in ((True, start, rising), (False, land, end)):
        left = in_space(frames[first][a], -yaw) if approach else flight[-1]
        right = flight[0] if approach else in_space(frames[last][a], -yaw)
        p, q = flight[:2] if approach else flight[-2:]
        speed = mul(sub(q["pelvis"], p["pelvis"]), last-first)
        for f in range(first+1, last):
            poses[f] = ground_bridge(left, right, b, (f-first)/(last-first), approach, speed)
    for k, pose in poses.items():
        world = in_space(pose, yaw)
        if weapon:
            original = frames[k][a]
            shaft = sub(original["tip"], original["grip"])
            world["grip"] = world["hand."+weapon[a]]
            world["tip"] = add(world["grip"], shaft)
        frames[k][a] = {key: point(val) for key, val in world.items()}
    out = contact_event(frames[n], event)
    out.update(move="air_kick", approach=start, launch=rising, landing=land, recovery=end,
               support_side=support_side(b.side))
    return out


def flight_check(frames, event, yaw, fps, armed):
    """Measure the actual flight and, after wrist IK, restore its mass arc."""
    b, _, _ = event
    n, a = b.frame, b.actor
    half = round(7*fps/30.)
    takeoff, landing = n-half, n+half
    start = mass_center(frames[takeoff][a])
    end = mass_center(frames[landing][a])
    previous = (takeoff-1, takeoff)
    after = (landing, landing+1)
    planted = "toe."+support_side(b.side)
    slip = max(dist(frames[l][a][planted], frames[r][a][planted]) for l, r in (previous, after))
    low, error = [], 0.
    for f in range(takeoff+1, landing):
        u = (f-takeoff)/(2*half)
        rise = .5*9.81*(f-takeoff)*(landing-f)/fps**2
        target = add(mix(start, end, u), mul(Z, rise))
        pose = frames[f][a]
        if armed:
            # The post-pass for the pommel can rotate an elbow. Project
            # back to the mass path with both grip and sword intact while
            # maintaining the intended ankle target through the impact.
            local = in_space(pose, -yaw)
            ankle = local["ankle."+b.side]
            _, toe_yaw, pitch = shoe(local, a, b.side)
            for _ in range(5):
                pose = in_space(pose, translation=sub(target, mass_center(pose)))
                if f != n:
                    break
                local = in_space(pose, -yaw)
                leg(local, a, b.side, ankle, toe_yaw, pitch)
                pose = in_space(local, yaw)
            frames[f][a] = pose = {name: point(v) for name, v in pose.items()}
        error = max(error, dist(target, mass_center(pose)))
        depth = min(pose[tag][2] for tag in ("toe.L", "heel.L", "toe.R", "heel.R"))-SHOE
        low.append((depth, f))
    peak, apex = max(low)
    return dict(apex=apex, boot_clearance_mm=round(peak*1000, 2),
                min_flight_clearance_mm=round(min(low)[0]*1000, 2),
                mass_arc_error_mm=round(error*1000, 4), pivot_drift_mm=round(slip*1000, 3))


def closest(start, end, point):
    d = sub(end, start)
    return add(start, mul(d, clamp(dot(sub(point, start), d)/max(1.e-12, dot(d, d)))))


def point(p):
    return [round(v, 7) for v in p]


def contact_event(body, contact):
    b, target, direction = contact
    actor, enemy = body[b.actor], body[1-b.actor]
    response_point = target
    if b.move == "slash":
        actual = closest(actor["grip"], actor["tip"], target)
        if b.response == "block":
            response_point = closest(enemy["grip"], enemy["tip"], target)
        nearest = closest(actor["grip"], actor["tip"], enemy["head"])
        miss = dist(nearest, enemy["head"])-.122
    else:
        joint_name = ("toe." if b.move == "kick" else "hand.")+b.side
        center = actor[joint_name]
        actual = add(center, mul(direction, b.radius))
        if b.response == "block":
            guard_name = "hand."+("R" if b.side == "L" else "L")
            response_point = sub(enemy[guard_name], mul(direction, GUARD))
        miss = min(dist(center, enemy["head"])-.112,
                   dist(center, closest(enemy["pelvis"], enemy["neck"], center))-.13)-b.radius
    error = max(dist(actual, target), dist(response_point, target), dist(actual, response_point))
    return dict(frame=b.frame, actor=b.actor, move=b.move, response="evade" if b.evasion else b.response, side=b.side,
                target=point(target), actual=point(actual), guard=point(response_point) if b.response == "block" else None,
                error_mm=round(error*1000., 3) if b.response != "dodge" else None,
                clearance_mm=round(miss*1000., 3) if b.response == "dodge" else None)


def hit_body_gap(body, point):
    """Approximate distance from an applied hit mark to the opponent.

    The artist can move a reachable target away from the character. Include
    shoulders, hands and legs so an intentional limb hit remains valid.
    """
    parts = [("neck", "head", .106), ("spine", "neck", .134),
             ("pelvis", "spine", .113), ("shoulder.L", "shoulder.R", .083),
             ("hip.L", "hip.R", .096)]
    for side in (".L", ".R"):
        for a, b, radius in (("shoulder", "elbow", .067), ("elbow", "wrist", .056),
                             ("wrist", "hand", .062), ("hip", "knee", .085),
                             ("knee", "ankle", .064), ("heel", "toe", .055)):
            parts.append((a+side, b+side, radius))
    return min(dist(point, closest(body[a], body[b], point))-r for a, b, r in parts)


def guard_gap(attacker, defender, beat):
    """Approximate surface gap for the active strike and the other guard."""
    suffix = "."+beat.side
    if beat.move == "slash":
        strike = [("grip", "tip", .012)]
    elif beat.move == "kick":
        strike = [("heel"+suffix, "toe"+suffix, .034)]
    else:
        strike = [("elbow"+suffix, "wrist"+suffix, .053),
                  ("wrist"+suffix, "hand"+suffix, .059)]
    guard = [("spine", "neck", .13), ("neck", "head", .105), ("pelvis", "spine", .105)]
    for side in (".L", ".R"):
        guard.extend([("shoulder"+side, "elbow"+side, .062),
                      ("elbow"+side, "wrist"+side, .05), ("wrist"+side, "hand"+side, .06)])
    return min(dist(*nearest_pair(attacker[p], attacker[q], defender[u], defender[v]))-r-s
               for p, q, r in strike for u, v, s in guard)


def step_check(frames, beat, stops, fps):
    """Measure actual paired steps and the sweep around the marked miss."""
    n, a = beat.frame, beat.actor
    index = next(i for i, stop in enumerate(stops) if stop.beat is beat)
    stance = stops[index]
    start = max(stops[index-1].tick, stance.tick-15.)
    first = int((start+1.25)*fps/30.)
    enter, exit_pose = frames[first][1-a], frames[n][1-a]
    _, axis = axes(1-a)
    lateral = rotate(axis, stance.angle)
    delta = sub(mass_center(exit_pose), mass_center(enter))
    settled = {}
    for side in SIDES:
        planted = n
        for j in range(n-1, first-1, -1):
            if any(dist(frames[j][1-a][part+side], exit_pose[part+side]) > .0001
                   for part in ("toe.", "heel.")):
                break
            planted = j
        settled[side] = planted
    span = max(1, round(fps*.1))
    gap, at = min((guard_gap(frames[j][a], frames[j][1-a], beat), j)
                  for j in range(max(0, n-span), min(len(frames), n+span+1)))
    return dict(step_start=first, step_side="L" if beat.evasion > 0 else "R", plants=settled,
                lateral_shift_mm=round(dot(delta, lateral)*1000., 2),
                path_clearance_mm=round(1000.*gap, 2), clearance_frame=at)


def anatomy(weapon):
    links = [("pelvis", "spine", .18), ("spine", "chest", .20),
             ("chest", "neck", .16), ("neck", "head", .155), ("head", "nose", .106),
             ("shoulder.L", "shoulder.R", .374), ("hip.L", "hip.R", .2)]
    for s in (".L", ".R"):
        links += [(a+s, b+s, length) for a, b, length in (
            ("shoulder", "elbow", UPPER_ARM), ("elbow", "wrist", LOWER_ARM),
            ("wrist", "hand", FIST), ("hip", "knee", THIGH), ("knee", "ankle", SHIN),
            ("heel", "toe", .215))]
    if weapon:
        links.append(("grip", "tip", BLADE))
    return links


def fast_intervals(frames, fps):
    """Mark sustained or isolated speed spikes without resampling the take.

    Editorial review cutoffs in metres/second, not biomechanical limits.
    Report the largest relative outlier per contiguous interval and actor.
    """
    limits = {"pelvis": 6.5, "elbow.L": 14., "elbow.R": 14.,
              "ankle.L": 15., "ankle.R": 15., "hand.L": 16., "hand.R": 16.}
    intervals = []
    for actor in (0, 1):
        active = None
        peak = 0.
        for i in range(1, len(frames)):
            prev = frames[i-1][actor]
            pose = frames[i][actor]
            ratio, bone = max((dist(prev[name], pose[name])*fps/limit, name)
                              for name, limit in limits.items())
            if ratio <= 1.:
                active = None
                continue
            if active is None:
                active = {"actor": actor, "start": i-1}
                intervals.append(active)
                peak = 0.
            active["end"] = i
            if ratio > peak:
                peak = ratio
                active.update(frame=i, joint=bone, speed_mps=round(peak*limits[bone], 2))
    return sorted(intervals, key=lambda r: r["start"])


def evaluate(frames, events, weapon, fps):
    stretch, drift, floor, peak = 0., 0., 0., 0.
    links = anatomy(weapon)
    warnings = []
    flights = [e for e in events if e["move"] == "air_kick"]
    floating = 0.
    grip_exceptions = []
    for n, pair in enumerate(frames):
        for i, body in enumerate(pair):
            stretch = max(stretch, max(abs(dist(body[a], body[b])-length) for a, b, length in links))
            low = min(body[tag][2] for tag in ("heel.L", "heel.R", "toe.L", "toe.R"))
            floor = max(floor, SHOE-low)
            if not any(e["actor"] == i and e["launch"] < n < e["landing"] for e in flights):
                floating = max(floating, low-SHOE)
            if i in weapon:
                side = weapon[i]
                shaft = unit(sub(body["tip"], body["grip"]))
                wrist = body["wrist."+side]
                palm = unit(sub(body["grip"], wrist))
                fore = unit(sub(wrist, body["elbow."+side]))
                if not (-.31 <= dot(palm, shaft) <= .574 and -.5 <= dot(fore, shaft) <= .8192):
                    grip_exceptions.append({"actor": i, "frame": n})
            if n:
                previous = frames[n-1][i]
                peak = max(peak, max(dist(body["elbow."+s], previous["elbow."+s])*fps for s in SIDES))
    for e in events:
        index = e["frame"]
        if e["move"] == "air_kick":
            if e["min_flight_clearance_mm"] < 1. or e["mass_arc_error_mm"] > 1.:
                warnings.append(f'Frame {index}: check arc and boot clearance in flight.')
            drift = max(drift, e["pivot_drift_mm"]*.001)
        radius = max(1, fps//30)
        for i in (0, 1):
            if i == e["actor"] and e["move"] == "air_kick":
                continue
            for side in SIDES:
                if i == e["actor"] and e["move"] == "kick" and e["side"] == side:
                    continue
                for part in ("heel.", "toe."):
                    key = part + side
                    for fr in range(max(0, index-radius), min(len(frames), index+radius+1)):
                        drift = max(drift, dist(frames[fr][i][key], frames[index][i][key]))
        if (e["error_mm"] or 0) >= 12.:
            warnings.append(f'Frame {index}: contact misses the requested mark by {e["error_mm"]:.1f} mm.')
        elif e["response"] == "hit":
            gap = hit_body_gap(frames[index][1-e["actor"]], e["actual"])
            if gap > .045:
                e["hit_body_gap_mm"] = round(gap*1000., 2)
                warnings.append(f'Frame {index}: the hit mark is about {gap*1000:.0f} mm off the other '
                                'fighter. Check the offset or choose a miss.')
        if e["response"] == "evade":
            if e["path_clearance_mm"] < 15. or e["clearance_mm"] < 20.:
                warnings.append(f'Frame {e["clearance_frame"]}: check clearance along the evasive step.')
            if abs(e["lateral_shift_mm"]) < 100.:
                warnings.append(f'Frame {index}: little room for lateral movement. Spread the adjacent contacts.')
        elif e["clearance_mm"] is not None and e["clearance_mm"] < 20.:
            warnings.append(f'Frame {index}: the intended dodge needs more clearance.')
    if drift > .002:
        warnings.append(f"Supporting foot moved {drift*1000:.1f} mm near a contact.")
    if floating > .002:
        warnings.append(f"Support gap of {floating*1000:.1f} mm. Give adjacent contacts more time.")
    if floor > .001:
        warnings.append(f"Foot below floor by {floor*1000:.1f} mm.")
    fast = fast_intervals(frames, fps)
    if fast:
        best = max(fast, key=lambda r: r["speed_mps"])
        warnings.append(f'Frame {best["frame"]}: actor {best["actor"]} moves {best["joint"]} at '
                        f'{best["speed_mps"]:.1f} m/s. Review spacing near the {len(fast)} fast interval(s).')
    if grip_exceptions:
        first = grip_exceptions[0]
        warnings.append(f'Check blade clearance at frame {first["frame"]} for actor {first["actor"]}.')
    return dict(contacts=events, warnings=warnings, fast_intervals=fast, grip_exceptions=grip_exceptions,
                max_contact_error_mm=max(e["error_mm"] or 0. for e in events),
                max_plant_drift_mm=round(drift*1000., 3), max_stretch_mm=round(stretch*1000., 4),
                support_gap_mm=round(floating*1000., 3), ground_penetration_mm=round(floor*1000., 3), peak_elbow_speed_mps=round(peak, 3))


def grip_candidates(body, side):
    """Resolve the remaining wrist DOF while preserving grip and blade targets.

    The wrist lies on a small cone about the shaft. For each orientation the
    elbow is on the circle shared by the upper-arm and forearm spheres. A
    bounded swivel clears the pommel without teleporting the fighter's fist.
    """
    shoulder = body["shoulder."+side]
    hand = body["grip"]
    original = body["elbow."+side]
    blade = unit(sub(body["tip"], hand))
    fore = unit(sub(hand, original))
    up = unit(cross(blade, Z), (1., 0., 0.))
    normal = unit(sub(fore, mul(blade, dot(fore, blade))), up)
    tangent = cross(blade, normal)
    candidates = []
    for sample in range(14):
        spin = 2*pi*sample/14.
        across = add(mul(normal, cos(spin)), mul(tangent, sin(spin)))
        best = {}
        for along in (.529, .185, -.244):
            palm = add(mul(blade, along), mul(across, sqrt(1.-along*along)))
            wrist = sub(hand, mul(palm, FIST))
            ray = sub(wrist, shoulder)
            reach = hypot(*ray)
            if not abs(UPPER_ARM-LOWER_ARM)+.006 < reach < UPPER_ARM+LOWER_ARM-.001:
                continue
            axis = mul(ray, 1./reach)
            distance = (UPPER_ARM**2-LOWER_ARM**2+reach**2)/(2.*reach)
            center = add(shoulder, mul(axis, distance))
            radius = sqrt(max(0., UPPER_ARM**2-distance**2))
            ideal = sub(wrist, mul(palm, LOWER_ARM))
            desired = sub(mix(original, ideal, .42), center)
            radial = unit(sub(desired, mul(axis, dot(desired, axis))), unit(cross(axis, Z)))
            lateral = sub(blade, mul(axis, dot(blade, axis)))
            scale = hypot(*lateral)
            radial_choices = [radial]
            if scale > .0001:
                # Clamp only the elbow swivel, without changing either link.
                side_dir = mul(lateral, 1./scale)
                other = cross(axis, side_dir)
                projected = dot(blade, sub(wrist, center))
                low = (projected-.80*LOWER_ARM)/(radius*scale)
                high = (projected+.465*LOWER_ARM)/(radius*scale)
                phase = clamp(clamp(dot(radial, side_dir), low, high), -1., 1.)
                if abs(phase-dot(radial, side_dir)) > .0001:
                    radial_choices += [add(mul(side_dir, phase), mul(other, k*sqrt(max(0., 1.-phase*phase))))
                                       for k in (1., -1.)]
            for choice, radial in enumerate(radial_choices):
                elbow = add(center, mul(radial, radius))
                forearm = unit(sub(wrist, elbow))
                shaft_cos = dot(forearm, blade)
                bend = dot(forearm, palm)
                cost = (.70*dist(original, elbow)**2 + .132*(1.-bend)
                        + 1.8*max(0., .755-bend)**2 + 16.*max(0., .38-bend)**2
                        + 138.*max(0., shaft_cos-.808, -.49-shaft_cos)**2)
                if cost >= best.get(choice, (float("inf"),))[0]:
                    continue
                for a, b, section in torso_capsules(body):
                    depth = section+.05-dist(*nearest_pair(elbow, wrist, a, b))
                    if depth > 0:
                        cost += 47.*depth*depth
                if cost < best.get(choice, (float("inf"),))[0]:
                    best[choice] = cost, elbow, wrist, palm
        candidates.extend(best.values())
    # Reach singularities may leave a single orientation outside the preferred
    # cone. Preserve the original arm lengths and flag the pose for review.
    if not candidates:
        return [(0., original, body["wrist."+side], fore)]
    feasible = [c for c in candidates if -.499 <= dot(unit(sub(c[2], c[1])), blade) <= .819]
    return sorted(feasible or candidates)[:20]


def grip_ik(frames, actor, side, fps):
    """Find the least disruptive continuous path through both elbow branches."""
    history = []
    prior = []
    tempo = fps/30.
    for pair in frames:
        choices = grip_candidates(pair[actor], side)
        current = []
        for local, elbow, wrist, palm in choices:
            total, predecessor = float("inf"), -1
            fore = unit(sub(wrist, elbow))
            bend = sub(palm, fore)
            for i, (cost, prev, _, last, past, prev_bend, _) in enumerate(prior):
                step = dist(prev, elbow)*tempo
                spin = dist(last, palm)*tempo
                tilt = dist(fore, past)*tempo
                # Opposing changes to hand and forearm add up in the wrist's
                # local basis, even when both world swings appear modest.
                flex = dist(bend, prev_bend)*tempo
                path = (cost + 1.9*step*step + .085*spin*spin + .28*tilt*tilt +
                        1.2*max(0., flex-.65)**2 + 1.2*max(0., tilt-.78)**2 +
                        17.*max(0., step-.169)**2 + .22*max(0., spin-.78)**2)
                if path < total:
                    total, predecessor = path, i
            current.append((local+(total if prior else 0.), elbow, wrist, palm, fore, bend, predecessor))
        prior = current
        history.append(current)
    chosen = min(range(len(prior)), key=lambda i: prior[i][0])
    for pair, candidates in zip(reversed(frames), reversed(history)):
        _, elbow, wrist, _, _, _, chosen = candidates[chosen]
        pair[actor]["elbow."+side] = point(elbow)
        pair[actor]["wrist."+side] = point(wrist)


def _parry_window(fps):
    return max(1, round(fps*.05))


def _blades_close(a, b):
    return dist(*nearest_pair(a["grip"], a["tip"], b["grip"], b["tip"])) < .015


def _review_paths(frames, fps, beats, weapon):
    """Review missed guards and blade crossings over the approach and release."""
    count = len(frames)
    radius=max(1,round(fps*.10))
    warnings=[]
    for b in beats:
        if b.response!="dodge" or b.evasion:
            continue
        gap,mark=min((guard_gap(frames[n][b.actor],frames[n][1-b.actor],b),n)
                     for n in range(max(0,b.frame-radius),min(count,b.frame+radius+1)))
        if gap<-.015:
            warnings.append(f"Frame {mark}: check whether the dodge clears the guard.")
    if weapon:
        for b in beats:
            if b.move in ("jab", "cross", "hook") and b.side == weapon[b.actor]:
                warnings.append(f"Frame {b.frame}: the punching hand holds a blade. Try the other hand.")
            if b.move != "slash" and b.response == "block" and b.side != weapon[1-b.actor]:
                warnings.append(f"Frame {b.frame}: the blocking hand holds a blade. Review the grip.")
        parries=[b.frame for b in beats if b.move=="slash" and b.response=="block"]
        window = _parry_window(fps)
        for n, (a, b) in enumerate(frames):
            if any(abs(n-k) <= window for k in parries):
                continue
            if _blades_close(a, b):
                warnings.append(f"Frame {n}: review blade proximity between exchanges.")
                break
    return warnings


def solve(plan):
    """Solve synchronized paired world landmarks for each output picture."""
    fps, count, beats, weapon = parse(plan)
    stops = choreography(beats, fps, count)
    frames, events, jumps = [], [], []
    for frame in range(count):
        poses, event = sample(frame, fps, beats, stops, weapon)
        if event:
            if event[0].airborne:
                jumps.append((len(events), event, step_at(stops, frame*30./fps)[-1]))
            events.append(contact_event(poses, event))
        frames.append([{k: point(v) for k, v in pose.items()} for pose in poses])
    for index, event, yaw in jumps:
        events[index] = jumping_kick(frames, event, yaw, fps, weapon, beats, index)
    for actor, side in weapon.items():
        grip_ik(frames, actor, side, fps)
    for index, event, yaw in jumps:
        data = flight_check(frames, event, yaw, fps, weapon)
        if weapon:
            pose = contact_event(frames[event[0].frame], event)
            events[index].update(pose, move="air_kick")
        events[index].update(data)
    for beat, event in zip(beats, events):
        if beat.evasion:
            event.update(step_check(frames, beat, stops, fps))
    report = evaluate(frames, events, weapon, fps)
    report["warnings"].extend(_review_paths(frames, fps, beats, weapon))
    return {"frames": frames, "report": report}


def apply_hit_stops(plan, data, frames):
    """Hold connected grounded poses without moving a single action mark.

    Reclaim time from the lowest-motion parts of the recovery. Only choose
    existing solved poses, and reject a skip that makes the intervening
    motion too fast. The next beat, evasive footwork and flights keep their
    original time. The camera and accent animation remain free to move.
    """
    from combat_camera import confirmed_impact
    if type(frames) is not int or not 0 <= frames <= 4:
        raise ValueError("Choose a hold of zero to four frames.")
    if not frames:
        return
    fps, count, beats, weapon = parse(plan)
    motion, report = data["frames"], data["report"]
    events = report["contacts"]
    if len(motion) != count or "holds" in report or len(beats) != len(events):
        raise ValueError("Hold timing requires an original solved take.")
    for beat, event in zip(beats, events):
        if (beat.frame != event["frame"] or beat.actor != event["actor"] or beat.side != event["side"]
                or ("air_kick" if beat.airborne else beat.move) != event["move"]
                or ("evade" if beat.evasion else beat.response) != event["response"]):
            raise ValueError("Solve the edited beats again before applying holds.")
    protected = max(1, round(fps * .10))
    selected = []
    mapping = list(range(count))
    for i, event in enumerate(events):
        if not confirmed_impact(event) or event["move"] == "air_kick":
            continue
        mark = event["frame"]
        # The first pose of an approach or a side step is also an action
        # mark. Retiming that pose changes the measured travel and plants.
        end = min(count - 1, mark + round(fps * .44))
        if i + 1 < len(events):
            following = events[i+1]
            end = min(end, following["frame"] - protected,
                      following.get("approach", count), following.get("step_start", count))
        allowance = frames
        if event["move"] == "slash" and event["response"] == "block":
            # Count close blade pairs during the original release against
            # the same parry window as _review_paths. A held parry must
            # separate on time, even at higher sampling rates.
            window = _parry_window(fps)
            allowance = min(allowance, window)
            for k in range(mark+1, min(count, mark+window+1)):
                a, b = motion[k]
                if _blades_close(a, b):
                    allowance = min(allowance, window-(k-mark))
            if not allowance:
                continue
        candidates = []
        for k in range(mark + 1, end):
            # Compare both actors, including toes, sword tips and the
            # off-hand. An otherwise quiet pelvis can conceal a fast wrist.
            a, b = motion[k-1], motion[k+1]
            if fast_intervals((a,b), fps):
                continue
            travel = max(dist(body[key], nxt[key]) for body, nxt in zip(a,b) for key in body)
            if travel * fps > 18.:
                continue
            # A quick hand may cover this distance in a single drawing,
            # but dropping the hips along with it creates a body pop. Never
            # compress the weight transfer at the start of a second strike.
            if any(abs(x["pelvis"][2]-y["pelvis"][2])*fps > 2.1
                   or dist(x["pelvis"],y["pelvis"])*fps > 3.2
                   or dist(x["head"],y["head"])*fps > 5.4 for x,y in zip(a,b)):
                continue
            bend = max(dist(mid[key], mul(add(body[key], nxt[key]),.5))
                       for body,mid,nxt in zip(a,motion[k],b) for key in body)
            candidates.append((travel + 2*bend, k))
        omit = []
        for _, k in sorted(candidates):
            if all(abs(k - other) >= 2 for other in omit):
                omit.append(k)
            if len(omit) >= allowance:
                break
        if not omit:
            continue
        # The duration and every subsequent contact remain absolute.
        mapping[mark+1:end] = [mark] * len(omit) + [k for k in range(mark+1,end) if k not in omit]
        selected.append(dict(frame=mark, frames=len(omit), actor=event["actor"]))
    if selected:
        output = [motion[k] for k in mapping]
        for hold in selected:
            # Do not alias the strike or the other held frames. A later
            # single-frame correction must leave the authored contact alone.
            n = hold["frame"]
            for i in range(n+1, n+1+hold["frames"]):
                output[i] = [{k: xyz[:] for k, xyz in actor.items()} for actor in motion[n]]
        # Compare final paths, not only the input solve. The existing
        # position and contact metrics still refer to the same marks.
        metrics = evaluate(output, events, weapon, fps)
        metrics["warnings"].extend(_review_paths(output, fps, beats, weapon))
        data.update(frames=output, report=metrics)
    data["report"]["holds"] = selected
