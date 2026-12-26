"""Build two original adult fighters from solved, world-space combat poses.

Blender 5.3, meters, Z up. The caller owns the scene, camera, stage and
render settings. Meshes, materials, vertex groups, bones and layered actions
remain editable in the resulting blend. No operators import external data.
"""
from collections import defaultdict
from collections.abc import Mapping
from dataclasses import dataclass
from math import atan2, cos, exp, isfinite, pi, sin

import bpy
from mathutils import Matrix, Quaternion, Vector

V = Vector
X, Y, Z = V((1, 0, 0)), V((0, 1, 0)), V((0, 0, 1))
SIDES = (("L", 1), ("R", -1))
ACTORS = ("Renn", "Maia")
JOINTS = ("pelvis", "spine", "chest", "neck", "head", "nose") + tuple(
    f"{joint}.{side}" for side, _ in SIDES
    for joint in ("shoulder", "elbow", "wrist", "hand", "hip", "knee", "ankle", "heel", "toe")
)


def _unit(v, fallback):
    return v.normalized() if v.length_squared > 1.e-10 else fallback.copy()


def _project(v, axis):
    return v - axis * v.dot(axis)


def _orthogonal(v, axis):
    p = _project(v, axis)
    if p.length_squared < 1.e-8:
        p = _project(X if abs(axis.x) < .8 else Z, axis)
    return p.normalized()


def _frame(origin, x, y, z):
    m = Matrix((x, y, z)).transposed().to_4x4()
    m.translation = origin
    return m


@dataclass
class _Bone:
    a: Vector
    b: Vector
    pole: Vector
    parent: str = ""

    @property
    def axis(self):
        return _unit(self.b - self.a, Z)

    @property
    def length(self):
        return (self.b - self.a).length

    @property
    def normal(self):
        return _orthogonal(self.pole, self.axis)

    def matrix(self, length):
        y = self.axis
        x = self.normal
        return _frame(self.a, x, y * (self.length / length), x.cross(y))


def _reference():
    # Anatomical rest frame. X is forward, Y points to the actor's left.
    p = dict(pelvis=Z * .933, spine=Z * 1.113, chest=Z * 1.313, neck=Z * 1.473,
             head=Z * 1.628, nose=Z * 1.628 + X * .106)
    for side, s in SIDES:
        outward = V((0., .48 * s, -.87726849)).normalized()
        p["hip." + side] = V((0, s * .1, .933))
        p["knee." + side] = V((0, s * .1, .507))
        p["ankle." + side] = V((0, s * .1, .089))
        p["heel." + side] = V((-.057, s * .1, .034))
        p["toe." + side] = V((.158, s * .1, .034))
        p["shoulder." + side] = V((0, s * .187, 1.413))
        p["elbow." + side] = p["shoulder." + side] + outward * .306
        p["wrist." + side] = p["elbow." + side] + outward * .263
        p["hand." + side] = p["wrist." + side] + outward * .081
    return p


def _basis(p, level):
    a, b = ("pelvis", "spine") if level == "hip" else ("chest", "neck")
    up = _unit(p[b] - p[a], Z)
    lateral = _orthogonal(p[level + ".L"] - p[level + ".R"], up)
    return lateral.cross(up), lateral, up


def _bones(p, weapon):
    pelvis, spine, chest = p["pelvis"], p["spine"], p["chest"]
    neck, head, nose = p["neck"], p["head"], p["nose"]
    front, lateral, up = _basis(p, "shoulder")
    hips, _, vertical = _basis(p, "hip")
    ground = V((pelvis.x, pelvis.y, 0.))
    bones = {
        "root": _Bone(ground, ground + .11 * Z, hips),
        "pelvis": _Bone(pelvis, spine, hips, "root"),
        "spine": _Bone(spine, chest, _unit(hips + front, front), "pelvis"),
        "chest": _Bone(chest, neck, front, "spine"),
        "neck": _Bone(neck, head, front, "chest"),
        "head": _Bone(head, nose, (nose - head).cross(up), "neck"),
    }
    for side, _ in SIDES:
        def pt(name):
            return p[name + "." + side]
        suffix = "." + side
        bones["clavicle" + suffix] = _Bone(chest, pt("shoulder"), front, "chest")
        bones["upper_arm" + suffix] = _Bone(pt("shoulder"), pt("elbow"), front, "clavicle" + suffix)
        bones["forearm" + suffix] = _Bone(pt("elbow"), pt("wrist"), front, "upper_arm" + suffix)
        bones["hand" + suffix] = _Bone(pt("wrist"), pt("hand"), front, "forearm" + suffix)
        bones["thigh" + suffix] = _Bone(pt("hip"), pt("knee"), hips, "pelvis")
        bones["shin" + suffix] = _Bone(pt("knee"), pt("ankle"), hips, "thigh" + suffix)
        bones["foot" + suffix] = _Bone(pt("heel"), pt("toe"), Z, "shin" + suffix)
    if weapon:
        bones["blade"] = _Bone(p["grip"], p["tip"], up, "hand." + weapon)
        # Finger row runs along hand.axis × hand.normal. Aim this row
        # along the hilt, with each hand's thumb next to the guard.
        hand = bones["hand."+weapon]
        hilt = bones["blade"].axis
        palm = hilt.cross(hand.axis) * (1 if weapon == "R" else -1)
        if palm.length > .2:
            hand.pole = palm.normalized()
    return bones


def _color(rgb):
    srgb = [int(rgb[i:i+2], 16) / 255. for i in (0, 2, 4)]
    return tuple(c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4 for c in srgb)


PALETTE = (
    dict(ink="0E1123", lining="151D33", base="203551", light="385675", pants="17243E",
         boots="132137", sole="0B1223", band="1B807E", trim="46F6CE", bright="B8FFF1",
         metal="F8C265", skin="C67A53", skin_hi="F1AF77", skin_lo="783E32", leather="402739",
         hair="162138", lock="203758", shine="3C6382", streak="41CFC0", eye="21E9B4",
         wrap="D4DDD3", glove="19283C", steel="BBE6F2", blade="42677F", white="FFF2DF"),
    dict(ink="22142B", lining="372137", base="F9E6C6", light="FFF6E5", pants="332237",
         boots="EBD2AD", sole="351B2C", band="C33736", trim="FF593A", bright="FFE08A",
         metal="FFBC52", skin="F0AB80", skin_hi="FFD0A2", skin_lo="AD574A", leather="70303F",
         hair="522038", lock="8E2A3D", shine="C93F49", streak="F99257", eye="FDA236",
         wrap="ECAE88", glove="472439", steel="FFF4D9", blade="DF7847", white="FFF7EC"),
)


def _material(name, rgb, ink, flat):
    base = _color(rgb)
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*base, 1.)
    if not mat.use_nodes:
        mat.use_nodes = True
    nodes = mat.node_tree.nodes
    links = mat.node_tree.links
    nodes.clear()
    def node(kind, x):
        n = nodes.new(kind)
        n.location = (x, 0)
        return n
    out = node("ShaderNodeOutputMaterial", 730)
    emit = node("ShaderNodeEmission", 510)
    emit.inputs["Color"].default_value = (*base, 1.)
    links.new(emit.outputs[0], out.inputs["Surface"])
    if not flat:
        diffuse = node("ShaderNodeBsdfDiffuse", -590)
        diffuse.inputs["Color"].default_value = (1, 1, 1, 1)
        light = node("ShaderNodeShaderToRGB", -375)
        ramp = node("ShaderNodeValToRGB", -100)
        ramp.label = "Ink shadows / base / highlight"
        links.new(diffuse.outputs[0], light.inputs[0])
        links.new(light.outputs["Color"], ramp.inputs[0])
        colors = ramp.color_ramp
        colors.interpolation = "CONSTANT"
        dark, high = colors.elements
        dark.color = tuple(c * s for c, s in zip(base, (.46, .42, .61))) + (1.,)
        high.position = .78
        high.color = tuple(min(1., c * 1.16 + .018) for c in base) + (1.,)
        colors.elements.new(.30).color = (*base, 1.)
        # A soft, view-dependent ink taper. Does not inflate geometry,
        # change contact points, or need a second mesh or postprocess.
        geometry = node("ShaderNodeNewGeometry", -590)
        dot = node("ShaderNodeVectorMath", -375)
        edge = node("ShaderNodeMapRange", -100)
        for item in (geometry, dot, edge):
            item.location.y = -420
        dot.operation = "DOT_PRODUCT"
        edge.label = "Contour taper"
        edge.interpolation_type = "SMOOTHSTEP"
        edge.inputs["From Min"].default_value = .192
        edge.inputs["From Max"].default_value = .32
        links.new(geometry.outputs["Normal"], dot.inputs[0])
        links.new(geometry.outputs["Incoming"], dot.inputs[1])
        links.new(dot.outputs["Value"], edge.inputs[0])
        mix = node("ShaderNodeMixRGB", 280)
        mix.inputs[1].default_value = (*_color(ink), 1.)
        links.new(edge.outputs[0], mix.inputs[0])
        links.new(ramp.outputs["Color"], mix.inputs[2])
        links.new(mix.outputs[0], emit.inputs["Color"])
    return mat


class _Skin:
    """One skin per performer. Rings can carry different bone influences."""

    def __init__(self, index):
        self.index = index
        self.points = []
        self.faces = []
        self.weights = defaultdict(lambda: defaultdict(list))
        self.materials = []
        self.styles = []

    def vertex(self, point, weights):
        i = len(self.points)
        self.points.append(tuple(point))
        if isinstance(weights, str):
            self.weights[weights][1.].append(i)
        else:
            for bone, influence in weights.items():
                if influence:
                    self.weights[bone][influence].append(i)
        return i

    def face(self, ids, color, smooth=True):
        if color not in self.materials:
            self.materials.append(color)
        self.faces.append(tuple(ids))
        self.styles.append((self.materials.index(color), smooth))

    def patch(self, points, group, color):
        self.face([self.vertex(p, group) for p in points], color, False)

    def rings(self, rows, color, smooth=True, cap=True):
        previous = None
        for i, (vertices, weights) in enumerate(rows):
            current = [self.vertex(p, weights) for p in vertices]
            if previous is None:
                if cap:
                    self.face(reversed(current), color[0] if isinstance(color, list) else color, False)
            else:
                color_id = color[i - 1] if isinstance(color, list) else color
                for j in range(len(current)):
                    self.face((previous[j-1], previous[j], current[j], current[j-1]), color_id, smooth)
            previous = current
        if cap:
            self.face(previous, color[-1] if isinstance(color, list) else color, False)

    def loft(self, a, b, pole, rows, group, color, count=18, smooth=True, exponent=1.):
        """Each row supplies longitudinal position, two radii and optional offsets."""
        axis = _unit(b - a, Z)
        u = _orthogonal(pole, axis)
        v = axis.cross(u)
        pairs = [(cos(i*2*pi/count), sin(i*2*pi/count)) for i in range(count)]
        if exponent != 1.:
            pairs = [(x * max(abs(x), 1.e-9) ** (exponent - 1),
                      y * max(abs(y), 1.e-9) ** (exponent - 1)) for x, y in pairs]
        result = []
        for j, row in enumerate(rows):
            t, depth, radius, *offset = row
            center = a.lerp(b, t)
            if offset:
                center += u * offset[0]
            if len(offset) > 1:
                center += v * offset[1]
            points = [center + u * (x * depth) + v * (y * radius) for x, y in pairs]
            result.append((points, group[j] if isinstance(group, list) else group))
        self.rings(result, color, smooth)

    def upright(self, rows, group, color, **kwargs):
        self.loft(V((0, 0, 0)), Z, X, rows, group, color, **kwargs)

    def oval(self, center, size, group, color, axes=(X, Y, Z), n=14):
        u, v, w = axes
        x, y, z = size
        rows = []
        for j in range(9):
            theta = -1.53 + 3.06 * j / 8
            rows.append(([center + w * (sin(theta) * z)
                          + (u * (x*cos(i*2*pi/n)) + v * (y*sin(i*2*pi/n))) * cos(theta)
                          for i in range(n)], group))
        self.rings(rows, color)

    def path(self, pts, radii, group, color, n=8, pole=Z, width=1., smooth=True):
        previous = pole
        rows = []
        for j, pt in enumerate(pts):
            vec = pts[min(j+1, len(pts)-1)] - pts[max(0, j-1)]
            axis = _unit(vec, X)
            u = _orthogonal(previous, axis)
            v = axis.cross(u)
            r = radii[j] if isinstance(radii, (list, tuple)) else radii
            weights = group[j] if isinstance(group, list) else group
            rows.append(([pt + u * (r*cos(i*2*pi/n)) + v * (r*width*sin(i*2*pi/n))
                          for i in range(n)], weights))
            previous = u
        self.rings(rows, color, smooth)

    def finish(self, rig, name=None):
        name = name or ACTORS[self.index]
        mesh = bpy.data.meshes.new(name + " • tailored skin")
        mesh.from_pydata(self.points, [], self.faces)
        mesh.update()
        actor = bpy.data.objects.new(name + " • costume", mesh)
        bpy.context.collection.objects.link(actor)
        actor.parent = rig
        palette = PALETTE[self.index]
        for key in self.materials:
            mesh.materials.append(_material(name + " " + key, palette[key], palette["ink"],
                                           key in {"white", "eye", "ink", "bright", "trim"}))
        for poly, (slot, smooth) in zip(mesh.polygons, self.styles):
            poly.material_index = slot
            poly.use_smooth = smooth
        if rig is None:
            return actor
        for name, groups in self.weights.items():
            if name not in rig.data.bones:
                raise ValueError(f"Missing skin binding {name}")
            vertex_group = actor.vertex_groups.new(name=name)
            for value, ids in groups.items():
                vertex_group.add(ids, value, "REPLACE")
        modifier = actor.modifiers.new("Volume-preserving skin", "ARMATURE")
        modifier.object = rig
        modifier.use_deform_preserve_volume = True
        return actor


def _tails(index):
    # Bone-length-constrained secondary chains. Offsets are in the same
    # canonical meter space as the character so the roots follow the skin.
    if index:
        return [
            ("plume", "head", [(-.061, .01, 1.716), (-.155, .02, 1.761),
                               (-.235, .01, 1.68), (-.273, -.015, 1.528), (-.34, -.052, 1.416)]),
            ("sash", "pelvis", [(-.045, .116, 1.060), (-.195, .132, .973),
                                (-.267, .183, .85), (-.366, .205, .777)]),
        ]
    return [
        ("scarf", "chest", [(-.079, -.034, 1.461), (-.209, -.068, 1.456),
                            (-.366, -.126, 1.414), (-.496, -.163, 1.472)]),
        ("belt", "pelvis", [(-.026, -.135, 1.059), (-.113, -.186, .912), (-.121, -.227, .796)]),
    ]


def _chains(rest, index):
    for label, parent, coords in _tails(index):
        for i in range(len(coords)-1):
            name = f"{label}.{i+1}"
            rest[name] = _Bone(V(coords[i]), V(coords[i+1]), Y, parent)
            parent = name


def _lag(rest, pose, index, last, previous, fps):
    """Bounded follow-through without a simulation cache or hidden drivers."""
    for label, parent, coords in _tails(index):
        frame = pose[parent].matrix(rest[parent].length) @ rest[parent].matrix(rest[parent].length).inverted()
        start = frame @ V(coords[0])
        for i in range(len(coords)-1):
            key = f"{label}.{i+1}"
            source = rest[key]
            direction = _unit(frame.to_3x3() @ source.axis, source.axis)
            tip = start + direction * source.length
            if key in last:
                velocity = last[key].b - previous.get(key, last[key]).b
                inertial = last[key].b + velocity * exp(-11. / fps)
                follow = tip.lerp(inertial, exp(-(21. - 2*i) / fps))
                drift = _project(follow - tip, direction)
                reach = source.length * (.30 + .09*i)
                if drift.length > reach:
                    drift.length = reach
                tip = start + _unit(direction * source.length + drift, direction) * source.length
            pose[key] = _Bone(start, tip, frame.to_3x3() @ Y, source.parent)
            start = tip


def _transport(bone, prior, fps, max_roll=10.):
    # Parallel-transport the last roll through straight punches instead of
    # allowing a degenerate elbow plane to force a 180 degree wrist turn.
    axis = bone.axis
    previous = prior.axis.rotation_difference(axis) @ prior.normal
    desired = _project(bone.pole, axis)
    if desired.length < .08:
        bone.pole = previous
        return
    roll = atan2(axis.dot(previous.cross(desired)), previous.dot(desired))
    limit = max_roll / fps
    bone.pole = Quaternion(axis, min(limit, max(-limit, roll))) @ previous


def _armature(name, rest):
    data = bpy.data.armatures.new(name + " • combat skeleton")
    rig = bpy.data.objects.new(name, data)
    bpy.context.collection.objects.link(rig)
    data.display_type = "STICK"
    data.show_names = False
    active = bpy.context.view_layer.objects
    before = active.active
    selected = tuple(bpy.context.selected_objects)
    for obj in selected:
        obj.select_set(False)
    active.active = rig
    rig.select_set(True)
    try:
        bpy.ops.object.mode_set(mode="EDIT")
        for key, spec in rest.items():
            bone = data.edit_bones.new(key)
            bone.head, bone.tail = spec.a, spec.b
            bone.align_roll(spec.normal.cross(spec.axis))
            if spec.parent:
                bone.parent = data.edit_bones[spec.parent]
            bone.inherit_scale = "NONE"
            bone.use_deform = key != "root"
    finally:
        if rig.mode == "EDIT":
            bpy.ops.object.mode_set(mode="OBJECT")
        rig.select_set(False)
        for obj in selected:
            obj.select_set(True)
        active.active = before
    return rig


def _expressions(samples, opponents, fps):
    """Gaze follows the opponent. Protective blinks require a closing threat.

    These editable performance curves are derived from the supplied poses.
    They are not captured eye movements or collision detection.
    """
    distances, targets = [], []
    for actor, opponent in zip(samples, opponents):
        head = actor["head"]
        targets.append(opponent["head"] - head)
        danger = [opponent[k] for k in ("hand.L", "hand.R", "toe.L", "toe.R")]
        if "grip" in opponent:
            blade = opponent["tip"] - opponent["grip"]
            f = (head-opponent["grip"]).dot(blade) / blade.length_squared
            danger.append(opponent["grip"]+blade*max(0., min(1., f)))
        distances.append(min((p-head).length for p in danger))

    # Detect a local approach minimum, ignoring standing guards. Leave
    # enough recovery time that multiple blows don't flicker the eyelids.
    events = []
    window = max(1, round(.10*fps))
    for i, d in enumerate(distances):
        if i == 0 or d > .29 or (events and i-events[-1][0] < .36*fps):
            continue
        if d > min(distances[max(0, i-1):i+2]) or max(distances[max(0, i-window):i]) - d < .059:
            continue
        events.append((i, min(.985, (.32-d)*7.9)))
    tension, gaze, last = 0., None, 0
    for i, (actor, target) in enumerate(zip(samples, targets)):
        lookahead = min(len(samples), i+1+round(.06*fps))
        near = min(distances[i:lookahead])
        tension = max(tension*exp(-6./fps), min(1., max(0., (.60-near)/.34)))
        while last < len(events) and (i-events[last][0])/fps > .135:
            last += 1
        blink = 0.
        if last < len(events):
            delta = (i-events[last][0])/fps
            duration = .073 if delta < 0 else .135
            if abs(delta) < duration:
                blink = events[last][1] * (.5+.5*cos(pi*delta/duration))
        forward = _unit(actor["nose"]-actor["head"], X)
        left = _orthogonal((actor["neck"]-actor["chest"]).cross(forward), forward)
        up = forward.cross(left)
        aim = _unit(target, forward)
        desired = V((max(-.0048, min(.0048, aim.dot(left)*.024)),
                     max(-.0016, min(.0016, aim.dot(up)*.018)), 0))
        gaze = desired if gaze is None else desired.lerp(gaze, exp(-31./fps))
        yield blink, tension, gaze


def _face_curves(curves, samples, opponents, fps):
    for blink, tension, gaze in _expressions(samples, opponents, fps):
        shut = max(0., min(1., (blink-.68)/.15))
        for side, s in SIDES:
            lid, iris, brow = ("lid."+side, "iris."+side, "brow."+side)
            curves[lid, "scale", 1].append(1.-blink)
            curves[lid, "location", 0].append(-.004*shut)
            curves[iris, "scale", 1].append(1.-blink)
            # Keep an expressive, curved outline even at full closure.
            curves["lash."+side, "scale", 1].append(1.-.61*blink)
            curves["lash."+side, "location", 1].append(-.0055*blink)
            # Curved eyes need a depth correction when the pupil shifts.
            curves[iris, "location", 0].append(-.29*s*gaze.x-.006*shut)
            curves[iris, "location", 1].append(gaze.y*(1.-blink))
            curves[iris, "location", 2].append(-gaze.x)
            tilt = s*(-.085+.15*tension+.028*blink)
            curves[brow, "rotation_quaternion", 0].append(cos(tilt*.5))
            curves[brow, "rotation_quaternion", 1].append(sin(tilt*.5))
            curves[brow, "location", 1].append(.0015-.002*tension-.002*blink)


def _action(rig, index, samples, opponents, rest, weapon, first, fps):
    curves = defaultdict(list)
    bones = rig.data.bones
    last, previous = {}, {}
    quats = {}
    for j, sample in enumerate(samples):
        pose = _bones(sample, weapon)
        if last:
            for key, bone in pose.items():
                if weapon and key == "hand." + weapon:
                    _transport(bone, last[key], fps, 14.)
                elif key.startswith(("upper_arm.", "forearm.", "hand.", "thigh.", "shin.", "blade")):
                    _transport(bone, last[key], fps)
        _lag(rest, pose, index, last, previous, fps)
        transforms = {}
        for key, part in pose.items():
            bone = bones[key]
            target = part.matrix(rest[key].length)
            transforms[key] = target
            if part.parent:
                local = bone.convert_local_to_pose(
                    target, bone.matrix_local, parent_matrix=transforms[part.parent],
                    parent_matrix_local=bones[part.parent].matrix_local, invert=True)
            else:
                local = bone.convert_local_to_pose(target, bone.matrix_local, invert=True)
            loc, rot, scale = local.decompose()
            if key in quats and rot.dot(quats[key]) < 0.:
                rot.negate()
            quats[key] = rot
            for prop, values in (("location", loc), ("rotation_quaternion", rot), ("scale", scale)):
                for c, value in enumerate(values):
                    curves[key, prop, c].append(float(value))
        previous, last = last, pose
    _face_curves(curves, samples, opponents, fps)
    _commit_action(rig, ACTORS[index] + " • fighting technique", curves, first)


def _commit_action(rig, name, curves, first):
    """Bulk-key local transforms, on a bone or on an independent object."""
    action = bpy.data.actions.new(name)
    slot = action.slots.new("OBJECT", rig.name)
    layer = action.layers.new("Body and follow-through")
    bag = layer.strips.new(type="KEYFRAME").channelbag(slot, ensure=True)
    for (key, prop, c), values in curves.items():
        pb = rig.pose.bones[key] if key else rig
        pb.rotation_mode = "QUATERNION"
        if max(values) - min(values) < 1.e-6:
            values = values[:1]
        curve = bag.fcurves.new(pb.path_from_id(prop) if key else prop, index=c, group_name=key or rig.name)
        points = curve.keyframe_points
        points.add(len(values))
        points.foreach_set("co", [x for n, value in enumerate(values) for x in (first+n, value)])
        for point in points:
            point.interpolation = "LINEAR"
        curve.update()
    animation = rig.animation_data_create()
    animation.action = action
    animation.action_slot = slot


def _validate(frames):
    if not isinstance(frames, (list, tuple)) or not frames:
        raise ValueError("No solved combat frames.")
    tracks, weapons = [[], []], [None, None]
    for j, frame in enumerate(frames):
        if not isinstance(frame, (list, tuple)) or len(frame) != 2:
            raise ValueError(f"Frame {j + 1} needs two actors.")
        for i, data in enumerate(frame):
            if not isinstance(data, Mapping):
                raise ValueError(f"Expected joint data on actor {i + 1}, frame {j + 1}.")
            sword = "grip" in data or "tip" in data
            names = JOINTS + (("grip", "tip") if sword else ())
            points = {}
            for name in names:
                xyz = data.get(name)
                try:
                    point = V(xyz)
                except (TypeError, ValueError, OverflowError):
                    point = None
                if point is None or len(point) != 3 or not isfinite(point.length_squared):
                    raise ValueError(f"Missing or invalid {name} on actor {i + 1}, frame {j + 1}.")
                points[name] = point
            if j == 0 and sword:
                weapons[i] = min(("L", "R"), key=lambda s: (points["grip"] - points["hand." + s]).length)
            if sword != bool(weapons[i]):
                raise ValueError("Keep grip and tip available throughout a weapon take.")
            for name, part in _bones(points, weapons[i]).items():
                if part.length < .001:
                    raise ValueError(f"Degenerate {name} on actor {i + 1}, frame {j + 1}.")
            tracks[i].append(points)
    return tracks, weapons


def _blend(a, b, f):
    return {a: 1. - f, b: f}


def _band(skin, bone, group, t, span, x, y, color, bevel=.002):
    lo, hi = t - span/2, t + span/2
    r = min(span * .23, .012)
    skin.loft(bone.a, bone.b, bone.normal,
              [(lo, x-bevel, y-bevel), (lo+r, x, y), (hi-r, x, y), (hi, x-bevel, y-bevel)], group, color)


def _torso(skin, rest):
    maia = skin.index == 1
    w = .92 if maia else 1.
    skin.upright([(.855, .071, .111), (.885, .108, .158, -.015), (.94, .123, .171, -.01),
                  (.997, .112, .153), (1.055, .093, .128)], "pelvis", "pants")
    skin.upright([(1.396, .061, .069), (1.46, .057, .058), (1.53, .047, .048),
                  (1.565, .042, .043, .006)], ["chest", "chest", "neck", "neck"], "skin")
    rows = [(1.012, .105, .145), (1.051, .107, .139), (1.091, .096, .133),
            (1.15, .091, .128), (1.232, .101, .153), (1.305, .111, .171, .009),
            (1.348, .114, .179, .012), (1.392, .103, .192, .006),
            (1.414, .089, .194), (1.438, .074, .143), (1.462, .058, .066)]
    rows = [(z, x*w, y*w, *d) for z, x, y, *d in rows]
    def body(z):
        if z <= 1.059:
            return "pelvis"
        if z < 1.167:
            return _blend("pelvis", "spine", (z-1.059)/.108)
        if z < 1.245:
            return "spine"
        if z < 1.383:
            return _blend("spine", "chest", (z-1.245)/.138)
        return "chest"
    skin.upright(rows, [body(row[0]) for row in rows], "base", count=26)
    # Tailored crossover lapels follow the same ring samples as the jacket.
    def seam(angles, wide, color, lift, first=0):
        for j in range(len(angles)-1):
            ids = []
            for k, s in ((j, -1), (j, 1), (j+1, 1), (j+1, -1)):
                z, dx, dy, *offset = rows[first+k]
                angle = angles[k]+wide*s
                v = V(((dx+lift)*cos(angle)+(offset[0] if offset else 0.),
                       (dy+lift)*sin(angle), z))
                ids.append(skin.vertex(v, body(z)))
            skin.face(ids, color)
    a = [.69, .63, .54, .39, .16, -.06, -.19, -.38, -.53, -.72, -.78] if maia else [
         -.37, -.35, -.32, -.27, -.18, -.02, .14, .34, .55, .70, .77]
    seam(a, .159 if maia else .108, "lining", .006)
    seam(a, .072 if maia else .035, "band", .009)
    seam([v-.075 for v in a], .017, "metal" if maia else "trim", .010)
    if maia:
        seam([.02, .18, .42, .49, .63, .67], .102, "band", .005, 5)
        seam([.04, .2, .44, .51, .65, .69], .021, "metal", .009, 5)
    else:
        seam([-.52, -.65, -.83, -1.0, -1.07, -1.08], .15, "lining", .005, 5)
        seam([-.67, -.8, -.98, -1.15, -1.22, -1.23], .023, "trim", .008, 5)
    for side in (-1, 1):
        seam([side*1.51]*8, .16, "lining", .004)
        seam([side*1.37]*8, .022, "metal" if maia else "band", .006)
    # A high split collar on Renn, a flat wrap and separate neck guard on Maia.
    if maia:
        skin.upright([(1.448, .066, .081), (1.472, .065, .063), (1.505, .059, .059)],
                     "chest", ["lining", "ink"])
        skin.upright([(1.486, .064, .066), (1.496, .064, .065)], "chest", "metal")
    else:
        skin.upright([(1.39, .085, .143), (1.433, .112, .124, -.014), (1.469, .105, .115, -.015),
                      (1.492, .091, .101, -.013), (1.501, .077, .09, -.013)],
                     "chest", ["lining", "band", "lining", "trim"], count=24)
    skin.upright([(1.008, .113, .155), (1.026, .115, .155), (1.065, .112, .147),
                  (1.082, .107, .141), (1.09, .102, .139)],
                 "pelvis", ["lining", "band", "band", "metal" if maia else "trim"], count=24)
    skin.upright([(1.018, .118, .157), (1.023, .12, .16), (1.05, .118, .158), (1.055, .115, .155)],
                 "pelvis", ["ink", "leather", "ink"], count=24)
    center = V((.12, -.016, 1.036))
    skin.loft(center, center+X, Y, [(-.015, .034, .034), (.002, .035, .035), (.004, .026, .026),
              (.007, .016, .016), (.008, .015, .015)], "pelvis",
              ["leather", "metal", "ink", "trim"], count=4, smooth=False)
    # Split coat panels open along the leg seam so high kicks remain clear.
    for side, s in SIDES:
        thigh = "thigh." + side
        length = (.285 if s > 0 else .210) if maia else (.122 if s < 0 else .175)
        bands = [("pelvis", 0., 0.), (_blend("pelvis", thigh, .12), .23, .44),
                 (_blend("pelvis", thigh, .64), .48, .94), (thigh, .72, 1.),
                 (thigh, .91, 1.), (thigh, 1., 1.)]
        strips = []
        for group, u, wrap in bands:
            points = []
            for j in range(13):
                v = j/12
                angle = .81 + 1.76 * v
                theta = .43 + 2.33 * v
                waist = V((.134*cos(angle), s*.162*sin(angle), 0))
                shell = V(((.135 + .012*u)*cos(theta)-.012,
                           s*(.100+(.105+.008*u)*sin(theta)), 0))
                pt = waist.lerp(shell, wrap)
                pt.z = 1.024 - length*u*(.77 + .27*v)
                points.append(pt)
            strips.append((points, group))
        row_ids = [[skin.vertex(p, g) for p in pts] for pts, g in strips]
        for j in range(len(strips)-1):
            for k in range(12):
                ids = [row_ids[a][b] for a, b in ((j, k), (j, k+1), (j+1, k+1), (j+1, k))]
                skin.face(ids if s < 0 else reversed(ids), "band" if j == 4 else "base")
        skin.path([pts[0] for pts, _ in strips], .0045, [g for _, g in strips], "metal" if maia else "trim")


def _legs(skin, rest, side, s):
    maia = skin.index == 1
    upper, lower, foot = ("thigh."+side, "shin."+side, "foot."+side)
    thigh, shin = rest[upper], rest[lower]
    thigh_rows = [(-.095, .077, .078), (.055, .103, .085), (.21, .100, .083, .004),
                  (.38, .092, .079, .008), (.57, .082, .073, .006), (.78, .066, .064),
                  (.94, .056, .054), (1.04, .053, .052)]
    skin.loft(thigh.a, thigh.b, X, thigh_rows,
              [_blend("pelvis", upper, .52), upper, upper, upper, upper, upper,
               _blend(upper, lower, .15), _blend(upper, lower, .45)], "pants")
    if (s < 0) != maia:
        _band(skin, thigh, upper, .42, .087, .103, .083, "leather")
        _band(skin, thigh, upper, .46, .016, .104, .084, "metal")
        _band(skin, thigh, upper, .57, .052, .096, .078, "lining")
        skin.oval(thigh.a.lerp(thigh.b, .50)+Y*(s*.079), (.044, .022, .067), upper, "lining", n=10)
        skin.oval(thigh.a.lerp(thigh.b, .46)+Y*(s*.1), (.020, .009, .018), upper, "metal", n=8)
    leg_rows = [(-.06, .050, .054), (.032, .061, .057), (.145, .059, .055, -.004),
                (.29, .064, .059, -.014), (.425, .059, .054, -.01), (.68, .047, .046, -.008),
                (.88, .043, .044), (1.05, .046, .046)]
    skin.loft(shin.a, shin.b, X, leg_rows, [_blend(upper, lower, .56), _blend(upper, lower, .8)]
              + [lower]*6, "pants")
    skin.oval(shin.a, (.06, .059, .063), _blend(upper, lower, .5), "pants")
    skin.oval(shin.a+X*.035, (.035, .061, .063), lower, "lining", n=12)
    # Separate shin guard, elastic bands, ankle wrap and a fitted bevelled sole.
    skin.loft(shin.a, shin.b, X, [(.22, .071, .063, -.009), (.26, .073, .066, -.009),
               (.47, .066, .058, -.008), (.77, .052, .048, -.006), (.94, .054, .052),
               (1.046, .051, .05)], lower, ["band", "boots", "boots", "lining", "boots"])
    skin.loft(shin.a, shin.b, X, [(.260, .074, .067, -.009), (.264, .075, .068, -.009),
              (.276, .075, .068, -.009), (.280, .074, .067, -.009)], lower, "metal" if maia else "trim")
    _band(skin, shin, lower, .82, .083, .060, .055, "leather")
    _band(skin, shin, lower, .89, .044, .057, .054, "metal" if maia else "band")
    a = shin.a
    skin.patch([a + V((.065, 0, -.112)), a + V((.047, .023*s, -.148)),
                a + V((.05, 0, -.295)), a + V((.054, -.023*s, -.15))], lower, "band")
    for j in range(3):
        lace = []
        for k in range(-4, 5):
            t = .42 + j*.108 - .0045*k
            at = shin.a.lerp(shin.b, t)
            f = (t-.47)/.3
            rx, ry = .066-.014*f, .058-.010*f
            lace.append(at+V((-.008+.002*f+rx*cos(.27*k), s*ry*sin(.27*k), 0)))
        skin.path(lace, .0034, lower, "metal" if maia else "trim", n=6)
    y = s*.10
    skin.upright([(.00018, .116, .048, .045, y), (.010, .129, .056, .046, y), (.033, .13, .055, .046, y),
                  (.041, .128, .056, .045, y)], foot, ["sole", "sole", "band"], exponent=.68)
    skin.upright([(.037, .125, .054, .045, y), (.057, .119, .055, .044, y), (.072, .103, .053, .038, y),
                  (.085, .084, .050, .022, y), (.113, .061, .046, .002, y),
                  (.153, .045, .044, -.004, y)], foot, "boots", exponent=.77)
    for z, center, rx, ry in ((.077, .032, .096, .052), (.091, .018, .079, .049), (.104, .008, .068, .047)):
        lace = [V((center+rx*(1-abs(t)**(2/.77))**.385, y+ry*t, z))
                for t in (-.84, -.63, -.42, -.21, 0, .21, .42, .63, .84)]
        skin.path(lace, .0031, foot, "lining" if maia else "wrap", n=6)
    skin.oval(V((-.020, y+s*.052, .083)), (.016, .008, .016), foot, "metal", n=10)


def _arms(skin, rest, side, s):
    maia = skin.index == 1
    upper, lower, hand = ("upper_arm."+side, "forearm."+side, "hand."+side)
    arm, fore, fist = rest[upper], rest[lower], rest[hand]
    socket = "clavicle." + side
    u, v, w = arm.normal, arm.axis.cross(arm.normal), arm.axis
    skin.oval(arm.a, (.082, .076, .076), _blend(socket, upper, .56), "base")
    skin.loft(arm.a, arm.b, u, [(-.14, .069, .063), (.05, .080, .073), (.25, .067, .063),
                (.42, .062, .055, .004), (.62, .056, .05, .009), (.83, .046, .044),
                (1.05, .037, .036)], [_blend(socket, upper, .4), upper, upper, upper, upper, upper,
                _blend(upper, lower, .32)], "skin")
    long_sleeve = (s == 1) if maia else (s == -1)
    stop = .49 if long_sleeve else .31
    skin.loft(arm.a, arm.b, u,
              [(-.14, .070, .064), (.025, .087, .082), (.19, .082, .076),
               (stop-.05, .075, .070), (stop, .071, .069)], [_blend(socket, upper, .40)]+[upper]*4,
              ["light", "base", "base", "band"])
    _band(skin, arm, upper, stop-.014, .029, .076, .071, "metal" if maia else "trim")
    if long_sleeve:
        # A single guard with a bright angular inset marks the lead side.
        p = arm.a + v * (-.073*s) + w*.049
        skin.oval(p, (.060, .022, .070), upper, "lining", (u, v, w), n=10)
        for step, radius, c in ((-.024, .042, "metal"), (-.026, .031, "band"), (-.028, .015, "bright")):
            skin.patch([p+v*step*s + d*radius for d in (u, w, -u, -w)], upper, c)
    else:
        _band(skin, arm, upper, .66, .071, .065, .055, "band")
    skin.oval(fore.a, (.044, .044, .044), _blend(upper, lower, .5), "skin")
    skin.loft(fore.a, fore.b, u, [(-.035, .039, .038), (.12, .050, .044), (.29, .052, .046),
              (.57, .043, .041), (.88, .032, .032), (1.04, .032, .031)], lower, "skin")
    _band(skin, fore, lower, .24, .112, .055, .049, "lining")
    _band(skin, fore, lower, .30, .026, .055, .048, "metal" if maia else "trim")
    for j in range(6):
        x = .054-j*.0026
        _band(skin, fore, lower, .36+.084*j, .097, x, x*.94, "wrap" if j != 4 else "band", .0016)
    _band(skin, fore, lower, .889, .180, .043, .041, "glove")
    _band(skin, fore, lower, .866, .046, .046, .044, "trim")
    w, u = fist.axis, fist.normal
    v = w.cross(u)
    skin.oval(fist.a, (.039, .038, .038), _blend(lower, hand, .4), "glove")
    c = fist.b
    skin.oval(c-w*.017, (.050, .055, .056), hand, "glove", (u, v, w))
    skin.oval(c+u*.031-w*.012, (.023, .044, .046), hand, "band", (u, v, w))
    skin.patch([c+u*.056-w*.010+d*.024 for d in (v, w, -v, -w)], hand, "metal" if maia else "trim")
    # Curled fingers have individually editable rest joints. Capture
    # supplies a fist center, so the default grip itself stays closed.
    for j in range(4):
        across = (j-1.5)*.024*s
        a = c + u*.028 + v*across + w*.006
        b = c + u*.019 + v*across + w*(.045-.003*abs(j-1))
        d = c - u*.026 + v*across + w*.036
        e = c - u*.040 + v*across + w*.006
        base = f"finger{j+1}." + side
        tip = f"finger{j+1}_tip." + side
        rest[base] = _Bone(a, b, v, hand)
        rest[tip] = _Bone(b, d, v, base)
        skin.path([a, b, d, e], [.015, .015, .014, .011], [base, base, tip, tip],
                  ["glove", "wrap" if j < 2 else "glove", "skin"], pole=v, n=9)
    root = c-u*.016-v*(.039*s)-w*.021
    mid = c-u*.047-v*(.032*s)
    end = c-u*.051+v*(.013*s)+w*.006
    rest["thumb."+side] = _Bone(root, mid, w, hand)
    skin.path([root, mid, end], [.021, .020, .014], "thumb."+side, ["glove", "skin"], pole=w)


def _head(skin, p, rest):
    c = p["head"]
    maia = skin.index
    # Chin, jaw, cheek, brow, crown. Front and sides use the same
    # superellipse, so the facial features wrap around to the profile.
    outline = [(-.112, .044, .002, .016), (-.097, .065, -.010, .042),
               (-.076, .078, -.045, .063), (-.051, .084, -.072, .078),
               (-.026, .089, -.087, .086), (.010, .090, -.093, .088),
               (.048, .088, -.096, .087), (.078, .075, -.086, .076),
               (.103, .046, -.066, .052), (.111, .019, -.035, .028)]
    skin.upright([(c.z+z, (front-back)*.5, width, (front+back)*.5)
                  for z, front, back, width in outline], "head", "skin", count=40, exponent=.8)

    def face(y, z, lift=.002):
        for start, end in zip(outline, outline[1:]):
            if z <= end[0]:
                t = (z - start[0]) / (end[0] - start[0])
                front, back, width = [a + (b-a)*t for a, b in zip(start[1:], end[1:])]
                x = (front + back + (front-back)*max(0, 1-(abs(y)/width)**2.5)**.4) * .5
                return c + V((x + lift, y, z))
        raise ValueError("Facial detail outside the mesh.")

    def mark(path, r, color="ink", h=.003, group="head"):
        skin.path([face(y, z, h) for y, z in path], r, group, color, n=6)

    tip = c + V((.107, 0, -.029))
    ridge = [face(y, z) for y, z in ((-.010, -.034), (0, .004), (.010, -.034), (0, -.042))]
    for j in range(4):
        skin.patch([ridge[j], ridge[j-1], tip], "head", ("skin_lo", "skin", "skin_hi", "skin_lo")[j])
    mark([(-.026, -.064), (-.008, -.058), (.014, -.059), (.022, -.057)],
         [.0005, .0023, .0018, .0004], "ink", .0005)
    mark([(-.012, -.067), (.004, -.068), (.013, -.067)], [.0006, .0015, .0002], "skin_hi", .0003)
    for side, s in SIDES:
        lid, pupil, brow = ("lid."+side, "iris."+side, "brow."+side)
        anchor = c + V((.087, .037*s, -.012))
        rest[lid] = _Bone(anchor, anchor+Z*.024, X, "head")
        rest[pupil] = _Bone(anchor+X*.004, anchor+X*.004+Z*.013, X, "head")
        rest["lash."+side] = _Bone(anchor+X*.007, anchor+X*.007+Z*.019, X, "head")
        pivot = c + V((.082, .052*s, .019))
        rest[brow] = _Bone(pivot, pivot+Z*.013, X, "head")
        ear = c + V((-.007, .086*s, -.026))
        skin.oval(ear, (.016, .013, .027), "head", "skin")
        skin.oval(ear + Y*.009*s, (.009, .006, .015), "head", "skin_lo")
        stud = ear + V((.004, .006*s, -.019))
        skin.oval(stud, (.006, .007, .006), "head", "metal", n=8)
        if maia or s < 0:
            skin.path([stud, stud-Z*.017, stud-Z*.030, stud-Z*.044],
                      [.002, .002, .008, .0004], "head", ["metal", "trim", "bright"], n=5)
        # Whites, colored iris, pupil, catchlight and a pointed lash.
        upper = [(.013, -.006), (.024, -.001), (.042, .005), (.058, .006), (.070, .004)]
        lower = [(.013, -.006), (.024, -.015), (.042, -.018), (.058, -.011), (.070, .004)]
        if maia:
            upper = [(y, z+add) for (y, z), add in zip(upper, (0, .003, .006, .005, .002))]
        for k in range(len(upper)-1):
            section = [lower[k], lower[k+1], upper[k+1], upper[k]]
            skin.patch([face(y*s, z) for y, z in dict.fromkeys(section)], lid, "white")
        def iris(y, z, rx, rz, color, lift):
            center = face(y*s, z, lift)
            loop = [face((y+rx*cos(i*pi/8))*s, z+rz*sin(i*pi/8), lift) for i in range(16)]
            for i in range(16):
                skin.patch([center, loop[i-1], loop[i]], pupil, color)
        rz = .0125 if maia else .0103
        iris(.037, -.005, .012, rz, "ink", .0035)
        iris(.037, -.006, .010, rz*.85, "eye", .004)
        iris(.037, -.004, .0058, rz*.68, "ink", .0045)
        iris(.033, .000, .0033, .003, "white", .005)
        iris(.041, -.011, .002, .0014, "bright", .005)
        mark([(y*s, z) for y, z in upper+[(.079, .012)]],
             [.0007, .0028, .0038, .0042, .003, .0003], "ink", .005, "lash."+side)
        mark([(y*s, z) for y, z in lower[1:]], [.0003, .0009, .0014, .001], "skin_lo", .003, lid)
        mark([(s*y, z) for y, z in ((.009, .006), (.028, .014), (.058, .023), (.074, .021))],
             [.0005, .0049, .0034, .0004], "hair", .003, brow)
        if not maia and s == -1:
            mark([(-.056, -.014), (-.061, -.032), (-.065, -.043)],
                 [.0004, .0025, .0003], "skin_lo")
    _hair(skin, c)


def _hair(skin, c):
    maia = skin.index
    cap = [(-.079, .032, .040, -.048), (-.061, .055, .072, -.047),
           (-.014, .067, .095, -.039), (.031, .101, .099, -.009),
           (.073, .101, .094, -.005), (.098, .078, .081, -.010),
           (.121, .048, .048, -.012), (.126, .018, .021, -.016)]
    skin.upright([(c.z+z, x, y, dx) for z, x, y, dx in cap], "head", "hair", count=24)

    def tuft(coords, radii, color, pole, thick=.53):
        skin.path([c+V(q)*.001 for q in coords], [r*.001 for r in radii], "head", color,
                  n=7, pole=pole, width=thick, smooth=False)

    # Distinct asymmetric silhouettes. A swept crest and short layered
    # undercut for Renn, a high bound ponytail and long bangs for Maia.
    for _, s in SIDES:
        for i in range(4):
            y = (88-7*i)*s
            x = 37-32*i
            tuft([(x, y*.66, 76), (x-17, y, 41), (x-28, y*1.08, 16-i*8),
                  (x-76, y*1.04, -44-i*9 if maia else -19-i*8)],
                 [18, 24, 19, 1], "lock" if i%2==0 else "hair", X)
        if maia:
            tuft([(56, 47*s, 91), (69, 77*s, 45), (43, 89*s, -20), (20, 91*s, -75), (51, 78*s, -140)],
                 [16, 27, 18, 12, 1], "lock", X)
            tuft([(84, 35*s, 88), (90, 63*s, 56), (79, 78*s, 20), (56, 91*s, -44)],
                 [14, 20, 13, 1], "shine" if s>0 else "lock", Y)
        else:
            tuft([(57, 57*s, 86), (54, 81*s, 40), (39, 86*s, 12), (23, 94*s, -35)],
                 [12, 23, 15, 1], "lock", X)
            tuft([(83, 46*s, 74), (55, 88*s, 60), (6, 106*s, 71), (-72, 112*s, 109)],
                 [15, 29, 23, 1], "shine" if s<0 else "lock", Z)
    for j in range(-2, 3):
        y = j * 33
        if maia:
            tuft([(88, y*.7, 57), (63, y, 95), (11, y, 112), (-62, y*.6, 108), (-89, 10, 90)],
                 [14, 22, 22, 17, 1], "lock" if j%2 else "hair", Y)
        else:
            tuft([(92, y*.68, 60), (70, y, 102), (18, y, 130-abs(j)*9),
                  (-74+8*j, y*1.3, 166-abs(j)*19)], [17, 30, 26, 1],
                 "shine" if j == -1 else "lock" if j%2==0 else "hair", Y, .77)
            tuft([(40, y, 99), (1, y, 115), (-53, y*1.13, 104), (-133, y*1.18, 129-abs(j)*19)],
                 [13, 29, 28, 1], "lock" if j%2 else "hair", Y, .76)
    if maia:
        tuft([(20, -11, 118), (76, -20, 92), (97, -14, 58), (101, 10, 6)],
             [12, 27, 21, 1], "lock", Y)
        tuft([(18, -43, 100), (60, -69, 85), (87, -58, 56), (100, -33, 18)],
             [14, 19, 19, 1], "streak", Y, .39)
        tuft([(42, 21, 111), (88, 31, 80), (99, 54, 45), (72, 85, -6)],
             [17, 24, 18, 1], "shine", Y)
        tuft([(-52, 9, 95), (-86, 10, 115), (-117, 10, 127)],
             [37, 40, 39], "metal", Y, .95)
    else:
        tuft([(47, 11, 116), (86, 25, 83), (103, 16, 49), (99, -4, -2)],
             [12, 22, 19, 1], "hair", Y)
        tuft([(40, -15, 130), (88, -29, 96), (104, -37, 61), (99, -52, 8)],
             [13, 22, 19, 1], "streak", Y)
        tuft([(42, -34, 124), (84, -55, 90), (93, -76, 48), (65, -87, -2)],
             [12, 18, 13, 1], "lock", Y)



def _ribbon_samples(control, radii, names, steps=5):
    """Catmull-Rom centerline with skin weights shared across each joint."""
    points, sizes, weights = [], [], []
    for i, name in enumerate(names):
        a, b = control[i:i+2]
        start = (b-control[i-1])*.5 if i else b-a
        end = (control[i+2]-a)*.5 if i+2 < len(control) else b-a
        for k in range(steps):
            t = k/steps
            pt = a*(1-t*t*(3-2*t)) + b*(t*t*(3-2*t)) + (start*(1-t)-end*t)*t*(1-t)
            points.append(pt)
            sizes.append(radii[i]*(1-t) + radii[i+1]*t)
            if t < .5 and i:
                weights.append(_blend(names[i-1], name, t+.5))
            elif t > .5 and i+1 < len(names):
                weights.append(_blend(name, names[i+1], t-.5))
            else:
                weights.append(name)
    return points+[control[-1]], sizes+[radii[-1]], weights+[names[-1]]


def _secondary(skin):
    for label, _, coords in _tails(skin.index):
        points = list(map(V, coords))
        names = [f"{label}.{j+1}" for j in range(len(points)-1)]
        if label == "plume":
            skin.path(*_ribbon_samples(points, [.031, .057, .059, .041, .002], names),
                      ["hair"]*4+["lock"]*7+["hair"]*6+["lock"]*3, n=10, pole=Y, width=.91)
            for s in (-1, 1):
                strand = [p+Y*r*s+X*x for p, r, x in zip(points, (0, .035, .043, .029, .052),
                                                         (0, 0, -.012, -.033, -.079))]
                skin.path(*_ribbon_samples(strand, [.015, .025, .029, .026, .001], names),
                          ["hair"]*4+["shine"]*6+["lock"]*6+["streak"]*4,
                          n=7, pole=Y, width=1.1, smooth=False)
        else:
            pole = X if label == "belt" else Z
            radius = (.048 if label == "scarf" else .031)
            sizes = [radius*(1.-.3*j/len(names)) for j in range(len(points))]
            points, sizes, weights = _ribbon_samples(points, sizes, names)
            skin.path(points, sizes, weights, "band", pole=pole, n=8, width=.16)
            edges = [[], []]
            for j, p in enumerate(points):
                axis = _unit(points[min(j+1, len(points)-1)]-points[max(0, j-1)], X)
                pole = _orthogonal(pole, axis)
                edges[0].append(p+pole*sizes[j])
                edges[1].append(p-pole*sizes[j])
            skin.path(edges[0], .0032, weights, "metal", n=6)
            skin.path(edges[1], .0032, weights, "trim", n=6)


def _blade(skin, bone):
    a, g = bone.a, "blade"
    # One-handed hilt clears the rolled sleeve in a folded high parry.
    skin.loft(a, a+X, Z, [(-.104, .014, .014), (-.099, .018, .018), (-.093, .018, .018),
                            (-.087, .014, .014), (.078, .013, .013), (.09, .019, .019)], g,
              ["ink", "metal", "ink", "leather", "metal"], count=12)
    for at in (-.083, -.064, .065):
        skin.path([a+X*at, a+X*(at+.008)], .015, g, "trim", n=10)
    skin.loft(a, a+X, Z, [(.081, .063, .031), (.085, .070, .035), (.098, .070, .035),
                            (.106, .047, .026), (.127, .022, .010)], g,
              ["metal", "ink", "metal", "band"], count=8, smooth=False)
    # Beveled spine with independent polished edges. Rest grip and point
    # coincide with the blade bone even when its world direction changes.
    profile = [(.108, .022), (.174, .020), (.642, .016), (.759, .013), (.820, .00015)]
    for s in (-1, 1):
        rows = []
        for x, width in profile:
            mid = a+X*x
            rows.append([mid+Z*(h*width)+Y*(q*s*width)
                         for h, q in ((-1., 0.), (-.69, .15), (.13, .31), (.81, .12), (1., 0.))])
        for row, nxt in zip(rows, rows[1:]):
            for i, color in enumerate(("white", "steel", "blade", "bright")):
                vertices = [row[i], row[i+1], nxt[i+1], nxt[i]]
                skin.patch(vertices if s>0 else reversed(vertices), g, color)


def _prepare(frames, first_frame, fps):
    if bpy.context.mode != "OBJECT":
        raise ValueError("Build the cast in Object Mode.")
    if (type(first_frame) is not int or type(fps) not in (float, int)
            or not isfinite(fps) or fps <= 0):
        raise ValueError("Expected an integer first frame and a positive frame rate.")
    return _validate(frames)


def _build_actor(index, tracks, weapon, first_frame, fps):
    p = _reference()
    if weapon:
        p["grip"] = p["hand."+weapon]
        p["tip"] = p["grip"] + X*.82
    rest = _bones(p, weapon)
    _chains(rest, index)
    skin = _Skin(index)
    _torso(skin, rest)
    for side, s in SIDES:
        _legs(skin, rest, side, s)
        _arms(skin, rest, side, s)
    _head(skin, p, rest)
    _secondary(skin)
    if weapon:
        _blade(skin, rest["blade"])
    rig = _armature(ACTORS[index], rest)
    skin.finish(rig)
    _action(rig, index, tracks[index], tracks[1-index], rest, weapon, first_frame, fps)
    return rig


def build_cast(frames, *, first_frame=1, fps=30):
    """Create Renn and Maia and return their two keyed armature objects.

    Each solved frame supplies two maps of JOINTS to xyz triples in meters.
    A sword wielder also supplies grip and tip in every frame. Inputs and
    existing objects stay untouched. Scene playback rate is caller-owned.
    """
    tracks, weapons = _prepare(frames, first_frame, fps)
    rigs = [_build_actor(i, tracks, weapons[i], first_frame, fps) for i in range(2)]
    bpy.context.view_layer.update()
    return rigs
