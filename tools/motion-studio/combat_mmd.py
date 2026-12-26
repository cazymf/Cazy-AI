"""Opt-in retargeting of solved Fight Studio poses onto local PMX / PMD models.

Runs in the worker's private Blender scene with the installed CAI MMD Tools
package. No downloads, global registration preferences, external scripts or
writes to the source model. The caller supplies a separate path per slot.
"""
from collections import defaultdict
from hashlib import sha256
import importlib.util
from math import isfinite, sqrt
from pathlib import Path
import stat
import sys
import tomllib
import unicodedata

import bpy
from mathutils import Matrix, Vector

import combat_cast as cast

_ADDON = "mmd-4.5.14"
_ARCHIVE = "ed3b78184ae9862be0df04e2e147803d011ad067edd8c31029c92fb719e19a6f"
# Pinned mmd_job.install_addon tree (release and expanded OpenCC wheel).
# The ready marker alone doesn't catch edits after installation.
_PACKAGES = ("opencc", "mmd_tools")
_CONTENT = "b455c16850403af6c6190de0f27f38f318797ed46642d59438548ff3ccc7a84b"
_registered = None


def _redirected(path):
    # Blender 4.5 can use Python 3.11, before Path.is_junction was added.
    try:
        item = path.lstat()
    except FileNotFoundError:
        return False
    return (stat.S_ISLNK(item.st_mode) or
            bool(getattr(item, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT))


def _local(value, label):
    path = Path(value)
    if not path.is_absolute() or path.drive.startswith(("\\", "/")) or ":" in str(path)[2:]:
        raise ValueError(f"{label} must be an absolute path on a local drive.")
    for item in (*reversed(path.parents), path):
        if _redirected(item):
            raise ValueError(f"{label} must be a local file or folder without redirected links.")
    return path.resolve()


def register(addon_folder):
    """Load CAI's pinned installation only, never the selected model folder."""
    global _registered
    process = sys.argv[:sys.argv.index("--")] if "--" in sys.argv else sys.argv
    if (not bpy.app.background or "--factory-startup" not in process
            or "--disable-autoexec" not in process or "--enable-autoexec" in process):
        raise ValueError("Use CAI's factory-startup background worker with auto-execution disabled.")
    root = _local(addon_folder, "MMD Tools")
    if _registered is not None:
        if root != _registered:
            raise ValueError("MMD Tools is already loaded from a different installation.")
        return
    if root.name != _ADDON or not (root / "ready").is_file():
        raise ValueError("Install the pinned MMD Tools 4.5.14 in CAI MMD Studio first.")
    if (root / "ready").read_text("ascii").strip() != _ARCHIVE:
        raise ValueError("The MMD Tools package does not match CAI's pinned release.")
    files = []
    for name in _PACKAGES:
        folder = _local(root / name, name)
        for path in folder.rglob("*"):
            if "__pycache__" in path.parts:
                continue
            if _redirected(path):
                raise ValueError("Linked files in the MMD Tools package are unsupported.")
            if path.is_file():
                files.append(path.relative_to(root).as_posix())
    digest = sha256()
    for relative in sorted(files):
        digest.update(relative.encode("utf8") + b"\0" + sha256((root / relative).read_bytes()).digest())
    if digest.hexdigest() != _CONTENT:
        raise ValueError("MMD Tools files changed since installation. Repair CAI's pinned package.")
    manifest = tomllib.loads((root / "mmd_tools" / "blender_manifest.toml").read_text("utf8"))
    if manifest.get("version") != "4.5.14" or manifest.get("id") != "mmd_tools":
        raise ValueError("Unexpected MMD Tools version.")
    if any(name.split(".")[0] in _PACKAGES for name in sys.modules):
        raise ValueError("Use a fresh, factory-startup Blender process for MMD combat.")
    # Load only explicitly selected packages. No model or plug-in directory
    # is added to Python's module search path. Ignore existing bytecode.
    prefix, skip = sys.pycache_prefix, sys.dont_write_bytecode
    try:
        sys.dont_write_bytecode = True
        sys.pycache_prefix = str(root / "ready")  # verified regular file, never a cache directory
        for name in _PACKAGES:
            spec = importlib.util.spec_from_file_location(name, root / name / "__init__.py")
            module = importlib.util.module_from_spec(spec)
            sys.modules[name] = module
            spec.loader.exec_module(module)
        sys.modules["mmd_tools"].register()
        _registered = root
    finally:
        sys.pycache_prefix, sys.dont_write_bytecode = prefix, skip


def preflight(models):
    """Resolve two explicit selections. Empty slots opt into the original cast."""
    if not isinstance(models, (tuple, list)) or len(models) != 2:
        raise ValueError("Choose a model or an original fighter for each of two actor slots.")
    result = []
    for i, value in enumerate(models, 1):
        if value in ("", None):
            result.append(None)
            continue
        if _registered is None:
            raise ValueError("MMD actors require the installed MMD Tools 4.5.14 runtime.")
        path = _local(value, f"Actor {i}")
        suffix = path.suffix.lower()
        if suffix not in (".pmx", ".pmd") or not path.is_file():
            raise ValueError(f"Actor {i} needs a readable, extracted PMX or PMD file.")
        with path.open("rb") as stream:
            header = stream.read(4)
        if not (header == b"PMX " if suffix == ".pmx" else header[:3] == b"Pmd"):
            raise ValueError(f"Actor {i} has an invalid {suffix[1:].upper()} header.")
        result.append(path)
    return result


def _load(path, warnings):
    from mmd_tools.core import pmx
    from mmd_tools.core.pmx.importer import PMXImporter
    from mmd_tools.core.pmd.importer import import_pmd_to_pmx

    if path.suffix.lower() == ".pmx":
        # The convenience loader can return a partial model on truncation.
        with pmx.FileReadStream(str(path)) as stream:
            header = pmx.Header()
            header.load(stream)
            stream.setHeader(header)
            model = pmx.Model()
            model.load(stream)
    else:
        model = import_pmd_to_pmx(str(path))
    if not (model.bones and model.faces and model.materials and model.vertices):
        raise ValueError("The selected file has no complete skinned body.")
    if not all(all(isfinite(c) for c in bone.location) for bone in model.bones):
        raise ValueError("The selected rig contains invalid bone positions.")
    missing = 0
    used = set()
    for material in model.materials:
        used.update((material.texture, material.sphere_texture))
        if not material.is_shared_toon_texture:
            used.add(material.toon_texture)
    for index, texture in enumerate(model.textures):
        if not texture.path:
            missing += index in used
            continue
        image = _local(texture.path, "MMD texture")
        if not image.is_relative_to(path.parent):
            raise ValueError("Keep all textures inside the selected model's folder.")
        if index in used and not image.is_file():
            missing += 1
    if missing:
        raise ValueError(f"Extract the complete model folder. Missing texture files: {missing}.")
    if model.rigids or model.joints:
        warnings.append("Hair and accessory rigid-body physics are omitted in Fight Studio.")
    existing = set(bpy.data.objects)
    # With manual registration Blender has no preferences entry, so MMD
    # Tools resolves shared toon ramps in the working directory instead.
    # Expose its bundled defaults only for this import and restore exactly.
    addons = bpy.context.preferences.addons
    if addons.get("mmd_tools") is not None:
        raise ValueError("Use CAI's isolated Blender worker to load MMD actors.")
    transient = addons.new()
    try:
        transient.module = "mmd_tools"
        ramps = _registered / "mmd_tools" / "externals" / "MikuMikuDance"
        if Path(transient.preferences.shared_toon_folder) != ramps:
            raise ValueError("The pinned MMD Tools shared toon ramps could not be resolved.")
        PMXImporter().execute(pmx=model, filepath=str(path), types={"MESH", "ARMATURE", "MORPHS"},
                              scale=.08, rename_LR_bones=False, clean_model=False,
                              remove_doubles=False, fix_ik_links=False)
    finally:
        addons.remove(transient)
    created = [obj for obj in bpy.data.objects if obj not in existing]
    rigs = [obj for obj in created if obj.type == "ARMATURE"]
    meshes = [obj for obj in created if obj.type == "MESH" and obj.mmd_type == "NONE"]
    if len(rigs) != 1 or not any(len(m.data.polygons) for m in meshes):
        raise ValueError("MMD Tools did not produce one rig with a visible body.")
    bpy.context.view_layer.update()
    return rigs[0], meshes


# Exact aliases only. In particular, 足IK, leg D, twist, helper and local-axis
# bones must never win by matching the prefix of an anatomical joint.
_CORE = {
    "pelvis": ("下半身", "lowerbody", "pelvis", "hips"),
    "spine": ("上半身", "upperbody", "spine", "spine01"),
    "chest": ("上半身2", "upperbody2", "chest", "spine02"),
    "neck": ("首", "neck"),
    "head": ("頭", "head"),
}
_BILATERAL = {
    "clavicle": ("肩", "shoulder", "clavicle", "collar"),
    "upper_arm": ("腕", "arm", "upperarm"),
    "forearm": ("ひじ", "肘", "elbow", "forearm", "lowerarm"),
    "hand": ("手首", "wrist", "hand"),
    "finger": ("中指1", "middle1", "middlefinger1", "finger3"),
    "thigh": ("足", "leg", "thigh", "upperleg"),
    "shin": ("ひざ", "膝", "knee", "shin", "lowerleg", "calf"),
    "foot": ("足首", "ankle", "foot"),
    "toe": ("つま先", "爪先", "toe", "toes", "toebase"),
}


def _name(name):
    return "".join(c for c in unicodedata.normalize("NFKC", name).casefold() if c.isalnum())


def _mapping(rig):
    labels = defaultdict(set)
    for p in rig.pose.bones:
        data = p.mmd_bone
        if p.is_mmd_shadow_bone:
            continue
        for text in (p.name, data.name_j, data.name_e):
            labels[_name(text)].add(p.name)
    result, missing = {}, []

    def find(key, aliases, optional=False):
        matches = set().union(*(labels[_name(a)] for a in aliases))
        if len(matches) > 1:
            raise ValueError(f"Ambiguous {key} mapping on this MMD rig.")
        if matches:
            result[key] = next(iter(matches))
        elif not optional:
            missing.append(key)

    for name, aliases in _CORE.items():
        find(name, aliases, name == "chest")
    for side, sign in cast.SIDES:
        prefixes = ("左", "left", "l") if sign > 0 else ("右", "right", "r")
        for name, aliases in _BILATERAL.items():
            forms = [key for a in aliases for p in prefixes for key in (p+a, a+p)]
            find(name+"."+side, forms, name in ("toe", "finger", "clavicle"))
    if missing:
        raise ValueError("Unmapped MMD joints: " + ", ".join(missing) + ".")
    if len(set(result.values())) != len(result):
        raise ValueError("Several anatomical joints map to the same bone.")
    return result


def _parents(b):
    while b:
        yield b
        b = b.parent


def _check_skin(rig, meshes, mapping):
    # Reject a named control skeleton sitting next to an unrelated mesh.
    # A weighted descendant counts because it also follows the parent.
    influence = set()
    for m in meshes:
        if not any(mod.type == "ARMATURE" and mod.object == rig and mod.show_render
                   for mod in m.modifiers):
            continue
        groups = {g.index: g.name for g in m.vertex_groups}
        influence.update(groups[g.group] for v in m.data.vertices for g in v.groups
                         if g.weight > .0001 and g.group in groups)
    weighted = {a.name for b in rig.data.bones if b.name in influence for a in _parents(b)}
    for side, _ in cast.SIDES:
        for chain in (("spine", "upper_arm", "forearm", "hand"), ("pelvis", "thigh", "shin", "foot")):
            labels = [chain[0]] + [part+"."+side for part in chain[1:]]
            for a, b in zip(labels, labels[1:]):
                if mapping[a] not in {p.name for p in _parents(rig.data.bones[mapping[b]])}:
                    raise ValueError(f"{b} is outside the expected {a} hierarchy.")
            for name in labels[1:3]:
                if mapping[name] not in weighted:
                    raise ValueError(f"No mesh weights follow {name}. Check the deform chain.")
    if mapping["head"] not in weighted:
        raise ValueError("No mesh weights follow the head bone.")


def _pair(a, b):
    return (a+b)*.5


def _plane(left, up):
    up = up.normalized()
    left = cast._orthogonal(left, up)
    return Matrix((left.cross(up), left, up)).transposed()


def _delta(rest, posed):
    return (posed @ rest.transposed()).to_quaternion()


def _two_link(a, pole, goal, length1, length2, backup):
    """Reach the goal with the measured lengths and a bend hint, without stretch."""
    delta = goal-a
    axis = cast._unit(delta, cast.Z)
    distance = min(length1+length2, max(abs(length1-length2), 1.e-6, delta.length))
    x = (length1*length1-length2*length2+distance*distance)/(2*distance)
    radius = sqrt(max(0., length1*length1-x*x))
    plane = cast._project(pole-a, axis)
    if plane.length < .01*length1:
        plane = cast._orthogonal(backup, axis)
    return a+axis*x+plane.normalized()*radius, a+axis*distance


def _basis_rotation(axis, pole):
    y = cast._unit(axis, cast.Z)
    x = cast._orthogonal(pole, y)
    return Matrix((x, y, x.cross(y))).transposed()


class _Rig:
    def __init__(self, rig, meshes, track, warnings):
        self.rig = rig
        self.mapping = m = _mapping(rig)
        _check_skin(rig, meshes, m)
        bones = rig.data.bones
        self.rest = rest = {k: bones[name].head_local.copy() for k, name in m.items()}
        self.hips = _pair(rest["thigh.L"], rest["thigh.R"])
        self.torso = _plane(rest["upper_arm.L"]-rest["upper_arm.R"], rest["neck"]-self.hips)
        self.forward, self.left, self.up = (v.copy() for v in self.torso.col)
        self.hip_basis = _plane(rest["thigh.L"]-rest["thigh.R"], self.up)
        if self.hip_basis.col[1].dot(self.left) < .6 or self.up.dot(cast.Z) < .6:
            raise ValueError("Expected an upright humanoid rest pose with consistent left/right joints.")
        spans = []
        self.hand, self.toe = {}, {}
        for side, _ in cast.SIDES:
            suf = "."+side
            arm, elbow, wrist = (rest[k+suf] for k in ("upper_arm", "forearm", "hand"))
            hip, knee, ankle = (rest[k+suf] for k in ("thigh", "shin", "foot"))
            hand = rest.get("finger"+suf, wrist+(wrist-elbow)*.31) - wrist
            toe = rest.get("toe"+suf, ankle+self.forward*(knee-ankle).length*.375) - ankle
            lengths = [(a-b).length for a, b in ((arm, elbow), (elbow, wrist), (hip, knee), (knee, ankle))]
            if min(lengths) < 1.e-4 or max(lengths) > min(lengths)*3:
                raise ValueError(f"Unsupported arm or leg proportions on side {side}.")
            if not .09 < hand.length/lengths[1] < .65:
                warnings.append(f"Estimated {side} grip center from forearm length.")
                hand = (wrist-elbow)*.31
            if not .09 < toe.length/lengths[3] < .95:
                raise ValueError(f"Unreliable ankle-to-toe direction on side {side}.")
            self.hand[side], self.toe[side] = hand, toe
            if "finger"+suf not in m:
                warnings.append(f"No middle finger root on side {side}. Grip center estimated.")
            if "toe"+suf not in m:
                warnings.append(f"No toe on side {side}. Foot direction estimated.")
            spans.append((lengths[2]+lengths[3]))
        source = track[0]
        target_span = sum((source["hip."+side]-source["knee."+side]).length
                          + (source["knee."+side]-source["ankle."+side]).length
                          for side, _ in cast.SIDES)
        self.scale = target_span/sum(spans)
        if not .08 <= self.scale <= 12.:
            raise ValueError("Unexpected MMD model scale. Check its units and rest pose.")
        # A single uniform scale for the whole asset, never scale individual
        # limbs to hide disagreement with the original motion.
        root = rig.parent or rig
        root.scale *= self.scale
        bpy.context.view_layer.update()
        self.world = rig.matrix_world.copy()
        self.to_local = self.world.inverted()
        self.soles = {s: self._sole_offsets(meshes, s) for s, _ in cast.SIDES}
        if not all(self.soles.values()):
            warnings.append("No reliable weighted sole on one or more feet. Check ground clearance.")
        self.previous = {}
        self.chain = sorted({a.name for k, b in m.items() if k.split(".")[0] not in {"finger","toe"}
                             for a in _parents(bones[b])}, key=lambda n: len(bones[n].parent_recursive))
        count = 0
        for name in self.chain:
            for constraint in rig.pose.bones[name].constraints:
                if not constraint.mute:
                    constraint.mute = True
                    count += 1
        if count:
            warnings.append(f"Muted {count} overlapping constraints on this copy for baked FK.")
        self.rig["cai_combat_mapping"] = dict(m)
        self.rig["cai_combat_scale"] = self.scale

    def _sole_offsets(self, meshes, side):
        """Rest-space support samples, excluding skirts and dangling props."""
        name = self.mapping["foot."+side]
        ankle = self.rest["foot."+side]
        foot = self.rig.data.bones[name]
        names = {name, *(bone.name for bone in foot.children_recursive)}
        offsets = []
        for mesh in meshes:
            groups = {g.index for g in mesh.vertex_groups if g.name in names}
            if not groups:
                continue
            local = self.to_local @ mesh.matrix_world
            for vertex in mesh.data.vertices:
                v = local @ vertex.co-ankle
                if v.z > 0. or v.length*self.scale > .35:
                    continue
                if sum(g.weight for g in vertex.groups if g.group in groups) > .65:
                    offsets.append(v)
        return offsets if len(offsets) >= 3 else []

    def _feet(self, sample, p, lateral, fps):
        angles = {}
        for side, _ in cast.SIDES:
            suffix = "."+side
            toe, heel = p["toe"+suffix], p["heel"+suffix]
            ankle = p["ankle"+suffix]
            left = cast._unit(cast.Z.cross(toe-heel), lateral)
            q = self._aim("foot"+suffix, self.toe[side], toe-ankle, self.left, left, fps)
            angles[side] = q
            clearance = min(sample["heel"+suffix].z, sample["toe"+suffix].z)-.034
            # Maintain a planted sole. Release the correction continuously
            # on toe-off, leaving jumps and kicks entirely in source timing.
            if clearance < .09 and self.soles[side]:
                row = q.to_matrix().row[2]
                floor = min(row.dot(v) for v in self.soles[side])
                correction = (max(0., clearance)+.0002)/self.scale - ankle.z - floor
                fade = 1.-min(1., max(0., clearance/.09))
                bound = .070/self.scale
                ankle.z += fade*fade*(3.-2.*fade)*max(-bound, min(bound, correction))
        return angles


    def _aim(self, key, rest, posed, rest_pole, pole, fps):
        # Use anatomical joint positions, not the displayed bone's tail.
        # This remains correct with a custom bone roll or a non-axial tail.
        target = cast._Bone(Vector(), posed, pole)
        if key in self.previous:
            cast._transport(target, self.previous[key], fps, 14. if key.startswith("hand") else 10.)
        self.previous[key] = target
        return _delta(_basis_rotation(rest, rest_pole), _basis_rotation(target.axis, target.normal))

    def solve(self, sample, weapon, fps):
        rest, m = self.rest, self.mapping
        p = {key: self.to_local @ value for key, value in sample.items()}
        hips, lateral, up = cast._basis(p, "hip")
        front, across, vertical = cast._basis(p, "shoulder")
        hip_rot = _delta(self.hip_basis, _plane(lateral, up))
        torso_rot = _delta(self.torso, _plane(across, vertical))
        foot_angles = self._feet(sample, p, lateral, fps)
        pivot = p["pelvis"].copy()
        # Keep the model's hip width. Lower the pelvis only enough to
        # reach a planted ankle; a flying leg must never pull it down.
        drop = 0.
        for side, _ in cast.SIDES:
            suf = "."+side
            if min(sample["heel"+suf].z, sample["toe"+suf].z) > .046:
                continue
            hip, knee, foot = (rest[k+suf] for k in ("thigh", "shin", "foot"))
            h = pivot + hip_rot @ (hip-self.hips)
            v = h-p["ankle"+suf]
            reach = (hip-knee).length+(knee-foot).length
            available = sqrt(max(0., reach*reach-v.x*v.x-v.y*v.y))
            drop = max(drop, v.z-available)
        pivot.z -= min(.065/self.scale, drop)
        bones = self.rig.data.bones
        rotations, heads = {}, {}

        def head(role):
            b = bones[m[role]]
            for parent in _parents(b.parent):
                if parent.name in rotations:
                    return (heads[parent.name] +
                            rotations[parent.name] @ (b.head_local-parent.head_local))
            return pivot + hip_rot @ (b.head_local-self.hips)

        def bind(role, q):
            heads[m[role]] = head(role)
            rotations[m[role]] = q

        bind("pelvis", hip_rot)
        if "chest" in m:
            middle = _plane(lateral+across, p["chest"]-p["spine"])
            bind("spine", _delta(self.torso, middle))
            bind("chest", torso_rot)
        else:
            bind("spine", torso_rot)
        bind("neck", self._aim("neck", rest["head"]-rest["neck"], p["head"]-p["neck"],
                               self.forward, front, fps))
        look = cast._unit(p["nose"]-p["head"], front)
        left = cast._orthogonal(vertical.cross(look), look)
        bind("head", _delta(self.torso, _plane(left, look.cross(left))))

        for side, _ in cast.SIDES:
            suf = "."+side
            hip, knee, ankle = (k+suf for k in ("thigh", "shin", "foot"))
            clav, arm, fore, hand = (k+suf for k in ("clavicle", "upper_arm", "forearm", "hand"))
            if clav in m:
                v = rest[arm]-rest[clav]
                desired = p["shoulder"+suf]-head(clav)
                if v.length > 1.e-4 and desired.length > 1.e-4:
                    bind(clav, (torso_rot @ v).rotation_difference(desired) @ torso_rot)
            grip_axis = cast._unit(p["hand"+suf]-p["wrist"+suf], front)
            wrist = p["hand"+suf] - grip_axis*self.hand[side].length
            for a, b, c, pole, goal, backup, facing in (
                    (hip, knee, ankle, p["knee"+suf], p["ankle"+suf], hips, hips),
                    (arm, fore, hand, p["elbow"+suf], wrist, -front, front)):
                start = head(a)
                upper, lower = rest[b]-rest[a], rest[c]-rest[b]
                bend, end = _two_link(start, pole, goal, upper.length, lower.length, backup)
                bind(a, self._aim(a, upper, bend-start, self.forward, facing, fps))
                bind(b, self._aim(b, lower, end-bend, self.forward, facing, fps))
            hand_pole = front
            if side == weapon:
                hand_pole = (p["tip"]-p["grip"]).cross(grip_axis) * (1 if side == "R" else -1)
            bind(hand, self._aim(hand, self.hand[side], grip_axis, self.forward, hand_pole, fps))
            bind(ankle, foot_angles[side])
        # Compute Blender-local rotations through the actual rest hierarchy.
        # Helpers without keys inherit the parent, including nonzero offsets.
        transforms, values = {}, {}
        for name in self.chain:
            b = bones[name]
            parent = b.parent
            if parent and name not in rotations:
                transforms[name] = b.convert_local_to_pose(
                    Matrix.Identity(4), b.matrix_local, parent_matrix=transforms[parent.name],
                    parent_matrix_local=parent.matrix_local)
                continue
            q = rotations.get(name, hip_rot)
            target = q.to_matrix().to_4x4() @ b.matrix_local
            target.translation = heads.get(name, pivot+hip_rot @ (b.head_local-self.hips))
            transforms[name] = target
            if parent:
                local = b.convert_local_to_pose(
                    target, b.matrix_local, parent_matrix=transforms[parent.name],
                    parent_matrix_local=parent.matrix_local, invert=True)
            else:
                local = b.convert_local_to_pose(target, b.matrix_local, invert=True)
            pos, rot, _ = local.decompose()
            if parent and pos.length > .0001:
                raise ValueError(f"Rig helper '{name}' would require a nonphysical translation.")
            values[name] = (None if parent else pos, rot)
        return values

    def bake(self, track, weapon, first_frame, fps):
        curves = defaultdict(list)
        previous = {}
        for sample in track:
            for name, (location, q) in self.solve(sample, weapon, fps).items():
                if name in previous and previous[name].dot(q) < 0:
                    q.negate()
                previous[name] = q
                if location is not None:
                    for j, v in enumerate(location):
                        curves[name, "location", j].append(v)
                for j, v in enumerate(q):
                    curves[name, "rotation_quaternion", j].append(v)
        cast._commit_action(self.rig, self.rig.name+" • combat", curves, first_frame)

    def measure(self, posed, sample):
        hand_max = foot_max = toe_max = 0.
        grips = {}
        for side, _ in cast.SIDES:
            suffix = "."+side
            hand = posed.pose.bones[self.mapping["hand"+suffix]]
            foot = posed.pose.bones[self.mapping["foot"+suffix]]
            offset = hand.bone.matrix_local.to_3x3().inverted() @ self.hand[side]
            grips[side] = posed.matrix_world @ (hand.matrix @ offset)
            ankle = posed.matrix_world @ foot.head
            toe_offset = foot.bone.matrix_local.to_3x3().inverted() @ self.toe[side]
            toe = posed.matrix_world @ (foot.matrix @ toe_offset)
            hand_max = max(hand_max, (grips[side]-sample["hand"+suffix]).length)
            foot_max = max(foot_max, (ankle-sample["ankle"+suffix]).length)
            toe_max = max(toe_max, (toe-sample["toe"+suffix]).length)
        if not isfinite(hand_max+foot_max+toe_max) or max(hand_max, foot_max, toe_max) > .30:
            raise ValueError("Unreliable retarget. A hand or foot missed its target by over 30 cm.")
        return hand_max*1000, foot_max*1000, toe_max*1000, grips



def _sword(index, track, grips, first, fps):
    """A separate editable prop follows the model's evaluated grip center."""
    skin = cast._Skin(index)
    cast._blade(skin, cast._Bone(Vector(), cast.X*.82, cast.Z))
    obj = skin.finish(None, f"Actor {index+1} • sword")
    curves = defaultdict(list)
    last = previous = None
    for pose, center in zip(track, grips):
        blade = cast._Bone(pose["grip"], pose["tip"], pose["neck"]-pose["chest"])
        if last:
            cast._transport(blade, last, fps)
        q = Matrix((blade.axis, blade.normal.cross(blade.axis), blade.normal)).transposed().to_quaternion()
        if previous and q.dot(previous) < 0:
            q.negate()
        for channel, values in (("location", center), ("rotation_quaternion", q),
                                ("scale", (blade.length/.82, 1., 1.))):
            for c, value in enumerate(values):
                curves[None, channel, c].append(value)
        last, previous = blade, q
    cast._commit_action(obj, obj.name+" • grip", curves, first)


def build_cast(frames, *, models=(None, None), first_frame=1, fps=30):
    """Return (armatures, JSON-compatible report). Never silently substitute a rig.

    Error measurements use evaluated ankle origins and finger-base grip
    centers. contact_drift_mm gives a per-frame sum of both performers'
    worst hand / ankle / toe / prop errors, indexed from zero. This cannot
    establish mesh-level contact or collision-free clothing.
    Original actors retain the built-in facial performance and accessories.
    """
    paths = preflight(models)
    tracks, weapons = cast._prepare(frames, first_frame, fps)
    rigs, solved, reports = [], {}, []
    scene = bpy.context.scene
    original_frame, subframe = scene.frame_current, scene.frame_subframe
    before = set(bpy.data.objects)
    selection = tuple(bpy.context.selected_objects)
    active = bpy.context.view_layer.objects.active
    try:
        for i, path in enumerate(paths):
            warnings = []
            if path is None:
                rig = cast._build_actor(i, tracks, weapons[i], first_frame, fps)
                kind, scale = "original", 1.
            else:
                try:
                    rig, meshes = _load(path, warnings)
                    solved[i] = _Rig(rig, meshes, tracks[i], warnings)
                    solved[i].bake(tracks[i], weapons[i], first_frame, fps)
                    kind, scale = path.suffix[1:].lower(), solved[i].scale
                except Exception as exc:
                    raise ValueError(f"Actor {i+1}: {exc or 'invalid model or skeleton'}") from exc
                warnings.append("Face, fingers and accessories retain the model's rest shapes.")
            reports.append(dict(slot=i+1, kind=kind, name=rig.name, bones=len(rig.pose.bones),
                                scale=round(scale, 6), max_hand_drift_mm=0., max_foot_drift_mm=0.,
                                max_toe_drift_mm=0., drift_mm=[], warnings=warnings))
            rigs.append(rig)
        bpy.context.view_layer.update()
        grips = defaultdict(list)
        for n in range(len(frames)):
            scene.frame_set(first_frame+n)
            graph = bpy.context.evaluated_depsgraph_get()
            for i, rig in enumerate(rigs):
                sample = tracks[i][n]
                posed = rig.evaluated_get(graph)
                report = reports[i]
                prop = 0.
                if i in solved:
                    try:
                        hand, foot, toe, centers = solved[i].measure(posed, sample)
                    except ValueError as exc:
                        raise ValueError(f"Actor {i+1}, frame {first_frame+n}: {exc}") from exc
                    if weapons[i]:
                        grips[i].append(centers[weapons[i]])
                        prop = 1000*(centers[weapons[i]]-sample["grip"]).length
                else:
                    pb = posed.pose.bones
                    hand = 1000*max((pb["hand."+s].tail-sample["hand."+s]).length for s, _ in cast.SIDES)
                    foot = 1000*max((pb["shin."+s].tail-sample["ankle."+s]).length for s, _ in cast.SIDES)
                    toe = 1000*max((pb["foot."+s].tail-sample["toe."+s]).length for s, _ in cast.SIDES)
                report["drift_mm"].append(round(max(hand, foot, toe, prop), 4))
                report["max_hand_drift_mm"] = max(hand, report["max_hand_drift_mm"])
                report["max_foot_drift_mm"] = max(foot, report["max_foot_drift_mm"])
                report["max_toe_drift_mm"] = max(toe, report["max_toe_drift_mm"])
        for i, report in enumerate(reports):
            if grips[i]:
                _sword(i, tracks[i], grips[i], first_frame, fps)
            for label, key, threshold in (("Grip", "max_hand_drift_mm", 20),
                                          ("Ankle", "max_foot_drift_mm", 10),
                                          ("Toe", "max_toe_drift_mm", 20)):
                drift = round(report[key], 4)
                report[key] = drift
                if drift > threshold:
                    report["warnings"].append(f"{label} drift up to {drift:.1f} mm. Check contact poses.")
        warnings = [f"Actor {a['slot']}: {w}" for a in reports for w in a["warnings"]]
        combined = [round(a+b, 4) for a, b in zip(reports[0]["drift_mm"], reports[1]["drift_mm"])]
        return rigs, dict(actors=reports, warnings=warnings, contact_drift_mm=combined)
    except Exception:
        if bpy.context.mode != "OBJECT":
            bpy.ops.object.mode_set(mode="OBJECT")
        for obj in set(bpy.data.objects)-before:
            bpy.data.objects.remove(obj, do_unlink=True)
        raise
    finally:
        scene.frame_set(original_frame, subframe=subframe)
        for obj in tuple(bpy.context.selected_objects):
            obj.select_set(False)
        for obj in selection:
            obj.select_set(True)
        bpy.context.view_layer.objects.active = active
