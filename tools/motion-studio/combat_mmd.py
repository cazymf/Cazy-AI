"""Opt-in retargeting of solved Fight Studio poses onto local PMX / PMD models.

Runs in the worker's private Blender scene with the installed CAI MMD Tools
package. No downloads, global registration preferences, external scripts or
writes to the source model. The caller supplies a separate path per slot.
"""
from collections import defaultdict
from hashlib import sha256
import importlib.util
from math import ceil, exp, isfinite, sqrt
import os
from pathlib import Path
import re
import stat
import sys
import tomllib
import unicodedata

import bpy
from mathutils import Matrix, Vector
from mathutils.kdtree import KDTree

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
    if (not path.is_absolute() or path.drive.startswith(("\\", "/")) or ":" in str(path)[2:]
            or any(p.endswith((" ", ".")) or any(ord(c) < 32 for c in p) for p in path.parts[1:])):
        raise ValueError(f"{label} must be an absolute path on a local drive.")
    if os.name == "nt":
        # Reject network drive letters before probing any path components.
        from ctypes import windll
        reserved = (os.path.isreserved(path) if hasattr(os.path, "isreserved")
                    else any(Path(p).is_reserved() for p in path.parts[1:]))
        if reserved or windll.kernel32.GetDriveTypeW(path.anchor) not in (2, 3, 6):
            raise ValueError(f"{label} must be on a local disk.")
    for item in (*reversed(path.parents), path):
        if _redirected(item):
            raise ValueError(f"{label} must be a local file or folder without redirected links.")
    return path.resolve()


_TEXTURE_TYPES = {".png", ".bmp", ".sph", ".spa", ".jpg", ".jpeg", ".tga", ".dds",
                  ".webp", ".tif", ".tiff", ".exr", ".hdr"}


def _texture_path(folder, reference):
    """Only probe image files within the already validated model directory."""
    candidate = Path(reference)
    if (not candidate.is_relative_to(folder) or ".." in candidate.parts
            or candidate.suffix.casefold() not in _TEXTURE_TYPES):
        raise ValueError("Use image textures inside the selected model's folder.")
    image = _local(candidate, "MMD texture")
    if not image.is_relative_to(folder):
        raise ValueError("Keep all textures inside the selected model's folder.")
    try:
        info = image.stat()
    except FileNotFoundError:
        return None
    if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
        raise ValueError("MMD textures must be regular image files without links.")
    # Do not hand an obvious archive with an image suffix to the decoder.
    # Some MMD sphere maps carry an ordinary BMP/PNG under .sph or .spa,
    # so check the actual decoded image as well, not a suffix/signature pair.
    with image.open("rb") as stream:
        if stream.read(8).startswith((b"PK\x03\x04", b"PK\x05\x06", b"PK\x07\x08",
                                     b"7z\xbc\xaf\x27\x1c", b"Rar!\x1a\x07")):
            raise ValueError("An MMD texture is an archive. Extract the model's image files first.")
    return image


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
    marker = _local(root / "ready", "MMD Tools marker")
    if root.name != _ADDON or not marker.is_file():
        raise ValueError("Install the pinned MMD Tools 4.5.14 in CAI MMD Studio first.")
    if marker.read_text("ascii").strip() != _ARCHIVE:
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
        if index not in used:
            # The pinned importer resolves even unused entries. Never
            # pass an arbitrary unused path to its texture table.
            texture.path = str(path.parent)
            continue
        image = _texture_path(path.parent, texture.path) if texture.path else None
        if image is None:
            missing += 1
        else:
            texture.path = str(image)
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
    # MMD Tools can return a FILE image with a zero-size buffer if Blender
    # could not decode it. Inspect only nodes on this actor and keep the
    # importer's alpha/color handling. build_cast rolls back a failed import.
    images = {node.image for mesh in meshes for mat in mesh.data.materials
              if mat and mat.node_tree for node in mat.node_tree.nodes
              if node.type == "TEX_IMAGE" and node.image is not None}
    if any(image.source != "FILE" or min(image.size) < 1 or not image.has_data for image in images):
        raise ValueError("An MMD texture could not be decoded. Check its image format and contents.")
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


def _labels(rig):
    labels = defaultdict(set)
    for p in rig.pose.bones:
        data = p.mmd_bone
        if p.is_mmd_shadow_bone:
            continue
        for text in (p.name, data.name_j, data.name_e):
            labels[_name(text)].add(p.name)
    return labels


def _mapping(rig):
    labels = _labels(rig)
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

    def solve(self, sample, weapon, fps, tail=None):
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
        if tail is not None:
            tail.pose(transforms[m["head"]])
        return values

    def bake(self, track, weapon, first_frame, fps, extra=None, tail=None):
        curves = defaultdict(list, extra or {})
        previous = {}
        for sample in track:
            for name, (location, q) in self.solve(sample, weapon, fps, tail).items():
                if name in previous and previous[name].dot(q) < 0:
                    q.negate()
                previous[name] = q
                if location is not None:
                    for j, v in enumerate(location):
                        curves[name, "location", j].append(v)
                for j, v in enumerate(q):
                    curves[name, "rotation_quaternion", j].append(v)
        if tail is not None:
            tail.finish(curves)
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


def build_cast(frames, *, models=(None, None), first_frame=1, fps=30, performance=False):
    """Return (armatures, JSON-compatible report). Never silently substitute a rig.

    Error measurements use evaluated ankle origins and finger-base grip
    centers. contact_drift_mm gives a per-frame sum of both performers'
    worst hand / ankle / toe / prop errors, indexed from zero. This cannot
    establish mesh-level contact or collision-free clothing.
    Original actors retain the built-in facial performance and accessories.
    Optional imported performance only keys verified secondary controls.
    actors[i].performance lists applied channels, not dormant capabilities.
    Finger curl is pose-driven and does not solve mesh-level grip contacts.
    A compatible rear hair or ribbon chain may receive bounded FK follow-
    through. This does not enable the source rig's physics simulation.
    """
    if type(performance) is not bool:
        raise ValueError("Expected a boolean for imported character performance.")
    paths = preflight(models)
    tracks, weapons = cast._prepare(frames, first_frame, fps)
    rigs, solved, reports = [], {}, []
    scene = bpy.context.scene
    original_frame, subframe = scene.frame_current, scene.frame_subframe
    before = set(bpy.data.objects)
    prior_images = set(bpy.data.images)
    selection = tuple(bpy.context.selected_objects)
    active = bpy.context.view_layer.objects.active
    try:
        for i, path in enumerate(paths):
            warnings = []
            channels = []
            if path is None:
                rig = cast._build_actor(i, tracks, weapons[i], first_frame, fps)
                kind, scale = "original", 1.
            else:
                try:
                    rig, meshes = _load(path, warnings)
                    solved[i] = _Rig(rig, meshes, tracks[i], warnings)
                    extra = tail = None
                    if performance:
                        details = _Performance(solved[i], meshes, warnings)
                        extra, channels = details.animate(tracks[i], tracks[1-i], weapons[i],
                                                          first_frame, fps)
                        tail = _Tail.select(details, fps)
                    solved[i].bake(tracks[i], weapons[i], first_frame, fps, extra, tail)
                    kind, scale = path.suffix[1:].lower(), solved[i].scale
                except Exception as exc:
                    raise ValueError(f"Actor {i+1}: {exc or 'invalid model or skeleton'}") from exc
                if not performance:
                    warnings.append("Face, fingers and accessories retain the model's rest shapes.")
                else:
                    warnings.append("Performance is pose-driven. Other accessories retain their rest shapes.")
            reports.append(dict(slot=i+1, kind=kind, name=rig.name, bones=len(rig.pose.bones),
                                scale=round(scale, 6), max_hand_drift_mm=0., max_foot_drift_mm=0.,
                                max_toe_drift_mm=0., drift_mm=[], warnings=warnings,
                                performance=channels))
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
        # MMD Tools reuses an image by file path, including failed decodes.
        # Do not let those buffers poison a corrected import in this worker.
        for image in set(bpy.data.images)-prior_images:
            bpy.data.images.remove(image, do_unlink=True)
        raise
    finally:
        scene.frame_set(original_frame, subframe=subframe)
        for obj in tuple(bpy.context.selected_objects):
            obj.select_set(False)
        for obj in selection:
            obj.select_set(True)
        bpy.context.view_layer.objects.active = active


# Secondary channels are optional. A label alone is not evidence that a
# vertex group or a freely rotatable bone actually drives what it names.
_DIGITS = (("人指", "人差し指", "人差指", "index", "indexfinger"),
           ("中指", "middle", "middlefinger"),
           ("薬指", "ring", "ringfinger"),
           ("小指", "pinky", "pinkie", "little", "littlefinger"))


def _shape_curves(keys, channels, first):
    action = bpy.data.actions.new(keys.name+" • reactions")
    slot = action.slots.new("KEY", keys.name)
    layer = action.layers.new("Face")
    bag = layer.strips.new(type="KEYFRAME").channelbag(slot, ensure=True)
    for block, values in channels:
        curve = bag.fcurves.new(block.path_from_id("value"), index=0, group_name="Reaction")
        points = curve.keyframe_points
        points.add(len(values))
        points.foreach_set("co", [x for n, value in enumerate(values) for x in (first+n, value)])
        for point in points:
            point.interpolation = "LINEAR"
        curve.update()
    animation = keys.animation_data_create()
    animation.action, animation.action_slot = action, slot


class _Performance:
    def __init__(self, actor, meshes, warnings):
        self.actor = actor
        self.meshes = meshes
        self.warnings = warnings
        self.extra = defaultdict(list)
        self.channels = []
        self.morphed = {}
        self.labels = _labels(actor.rig)
        bones = actor.rig.data.bones
        self.head = bones[actor.mapping["head"]]
        self.face_groups = {self.head.name, *(b.name for b in self.head.children_recursive)}
        # Count direct skin support and bound the region affected by each
        # candidate. A fingertip with weights on a sleeve must stay at rest.
        controls = {b.name: (b.head_local.copy(), .6) for b in self.head.children}
        for side, _ in cast.SIDES:
            hand = bones[actor.mapping["hand."+side]]
            controls.update({b.name: (b.head_local.copy(), .2) for b in hand.children_recursive})
        self.support = defaultdict(lambda: [0, 0., 0.])
        for mesh in meshes:
            groups = {g.index: g.name for g in mesh.vertex_groups if g.name in controls}
            local = actor.to_local @ mesh.matrix_world
            for vertex in mesh.data.vertices:
                for weight in vertex.groups:
                    name = groups.get(weight.group)
                    if name is None:
                        continue
                    origin, threshold = controls[name]
                    if weight.weight <= threshold:
                        continue
                    v = (local @ vertex.co-origin)*actor.scale
                    support = self.support[name]
                    support[0] += 1
                    support[1] = max(support[1], v.length if isfinite(v.length) else float("inf"))
                    support[2] += v.dot(actor.forward)

    def _control(self, side, names, digit=None):
        prefixes = ("左", "left", "l") if side == "L" else ("右", "right", "r")
        matches = set()
        for label in names:
            for prefix in prefixes:
                for suffix in (("",) if digit is None else (str(digit), f"{digit:02}")):
                    for alias in (prefix+label+suffix, label+suffix+prefix, label+prefix+suffix):
                        matches.update(self.labels.get(_name(alias), ()))
        if len(matches) != 1:
            return None
        name = next(iter(matches))
        rig = self.actor.rig
        b = rig.pose.bones[name]
        count, radius, _ = self.support[name]
        if count < 3 or radius > .090 or not self._free(b):
            return None
        return b.bone

    def _free(self, b):
        rig = self.actor.rig
        mmd = b.mmd_bone
        return not (b.name in self.actor.chain or b.is_mmd_shadow_bone or not b.bone.use_deform
                    or any(b.lock_rotation) or any(not c.mute for c in b.constraints)
                    or mmd.enabled_fixed_axis or mmd.has_additional_rotation or mmd.has_additional_location
                    or not b.bone.use_inherit_rotation or b.matrix_basis.to_quaternion().angle > 1.e-4
                    or rig.animation_data and any(d.data_path.startswith(b.path_from_id()+".")
                                                  for d in rig.animation_data.drivers))

    def _morph(self, category, aliases):
        root = self.actor.rig.parent
        if root is None or not hasattr(root, "mmd_root"):
            return None
        metadata = root.mmd_root.vertex_morphs
        matched = {m.name for m in metadata if m.category == category and
                   (_name(m.name) in aliases or _name(m.name_e) in aliases)}
        if len(matched) != 1:
            return None
        name = next(iter(matched))
        candidates = [(m, m.data.shape_keys) for m in self.meshes if m.data.shape_keys
                      and name in m.data.shape_keys.key_blocks]
        if len(candidates) != 1:
            return None
        mesh, keys = candidates[0]
        block = keys.key_blocks[name]
        reference = keys.reference_key
        if (not keys.use_relative or block.relative_key != reference or block.value != 0.
                or block.mute or block.vertex_group or block.slider_max < 1. or block.slider_min > 0.
                or keys.animation_data and (keys.animation_data.action or keys.animation_data.drivers)):
            return None
        # Require meaningful, bilateral vertex movement localized to the head.
        groups = {g.index for g in mesh.vertex_groups if g.name in self.face_groups}
        local = self.actor.to_local @ mesh.matrix_world
        to_head = local.to_3x3()
        sides = set()
        for j, point in enumerate(block.data):
            rest = reference.data[j].co
            delta = (to_head @ (point.co-rest))*self.actor.scale
            if delta.length < .00002:
                continue
            offset = ((local @ rest)-self.head.head_local)*self.actor.scale
            verts = mesh.data.vertices[j].groups
            # Some morphs named Blink or Angry also move a rear tie/lock.
            # Skipping the FK pass would not undo a keyed shape. Require
            # both endpoints to stay on the facial side of the head pivot.
            if (not isfinite(delta.length) or delta.length > .095
                    or not isfinite(offset.length) or offset.length > .27
                    or min(offset.dot(self.actor.forward), (offset+delta).dot(self.actor.forward)) < -.01
                    or sum(g.weight for g in verts if g.group in groups) < .5):
                return None
            lateral = offset.dot(self.actor.left)
            if abs(lateral) > .006:
                sides.add(lateral > 0.)
        return (keys, block) if len(sides) == 2 else None

    def _face(self, signals, first):
        by_mesh = defaultdict(list)
        for alias, category, names, values in (
                ("blink", "EYE", {"まばたき", "瞬き", "blink", "eyeblink", "closeeyes", "eyesclosed"},
                 [b for b, _, _ in signals]),
                ("brows", "EYEBROW", {"怒り", "怒る", "angry", "angrybrows", "browsdown", "browdown"},
                 [.30*t for _, t, _ in signals])):
            target = self._morph(category, names)
            if not target:
                self.warnings.append(f"No safe, isolated two-sided {alias} morph. Kept the rest shape.")
            elif max(values) > .001:
                keys, block = target
                by_mesh[keys].append((block, values))
                self.channels.append(alias)
        for keys, channels in by_mesh.items():
            self.morphed[keys] = [block for block, _ in channels]
            _shape_curves(keys, channels, first)

    def _rotate(self, bone, quaternions):
        basis = bone.matrix_local.to_quaternion()
        inverse = basis.inverted()
        for world in quaternions:
            q = inverse @ world @ basis
            for i, value in enumerate(q):
                self.extra[bone.name, "rotation_quaternion", i].append(value)

    def _eyes(self, signals):
        eyes = []
        for side, sign in cast.SIDES:
            bone = self._control(side, ("目", "eye", "eyeball"))
            if not bone or bone.parent != self.head:
                return False
            offset = (bone.head_local-self.head.head_local)*self.actor.scale
            if not .010 <= sign*offset.dot(self.actor.left) <= .090 or offset.length > .22:
                return False
            # Dedicated weighted eye surface must sit in front of its pivot.
            count, _, forward_sum = self.support[bone.name]
            if forward_sum/count < .004:
                return False
            eyes.append(bone)
        if eyes[0] == eyes[1]:
            return False
        if max(g.length for _, _, g in signals) < 1.e-6:
            return True
        for bone in eyes:
            self._rotate(bone, (cast.Quaternion(self.actor.up, g.x*34.) @
                                cast.Quaternion(self.actor.left, -g.y*52.) for _, _, g in signals))
        self.channels.append("gaze")
        return True

    def _fingers(self, side, sign, samples, signals, weapon, fps):
        hand = self.actor.rig.data.bones[self.actor.mapping["hand."+side]]
        fingers = [[self._control(side, aliases, i) for i in (1, 2, 3)] for aliases in _DIGITS]
        if not all(all(chain) for chain in fingers):
            return False
        span = fingers[0][0].head_local-fingers[-1][0].head_local
        forward = fingers[1][2].head_local-fingers[1][0].head_local
        if not .028 < span.length*self.actor.scale < .115 or forward.length*self.actor.scale < .015:
            return False
        forward.normalize()
        if abs(forward.dot(span.normalized())) > .55:
            return False
        palm = forward.cross(span).normalized()*sign
        # Infer handedness from the index-to-pinky row. Keep a posed fist,
        # reversed rows and partially rigged hands intact rather than
        # layering a second curl over them.
        thumb = [self._control(side, ("親指", "thumb"), i) for i in range(3)]
        if not all(thumb) or len({b.name for chain in fingers+[thumb] for b in chain}) != 15:
            return False
        if (thumb[1].head_local-hand.head_local).dot(span) <= 0:
            return False
        for chain in fingers+[thumb]:
            if (chain[0].parent != hand or chain[1].parent != chain[0]
                    or chain[2].parent != chain[1]
                    or (chain[0].head_local-hand.head_local).length*self.actor.scale > .16):
                return False
            if chain is not thumb and (chain[0].head_local-hand.head_local).dot(forward) <= 0:
                return False
            for i, bone in enumerate(chain):
                tip = chain[i+1].head_local if i < 2 else bone.tail_local
                v = tip-bone.head_local
                if (not .005 <= v.length*self.actor.scale <= .065
                        or (chain is not thumb and v.normalized().dot(forward) < .72)):
                    return False
        for i in (1, 2, 3):
            if (fingers[i-1][0].head_local-fingers[i][0].head_local).dot(span) <= 0:
                return False
        # An armed hand remains curled while the free hand tightens during
        # extension and defensive tension. This is articulation, not grip IK.
        levels = []
        for p, (_, tension, _) in zip(samples, signals):
            upper = p["shoulder."+side]-p["elbow."+side]
            lower = p["elbow."+side]-p["wrist."+side]
            reach = (upper+lower).length/max(upper.length+lower.length, 1.e-6)
            goal = .77+.07*tension if side == weapon else .66+.18*tension+.15*reach
            levels.append(goal if not levels else goal+(levels[-1]-goal)*exp(-29./fps))
        for digit, chain in enumerate(fingers):
            axis = (chain[2].head_local-chain[0].head_local).cross(palm).normalized()
            for bone, angle in zip(chain, (1.13+.035*digit, 1.47, .82)):
                self._rotate(bone, (cast.Quaternion(axis, level*angle) for level in levels))
        # The thumb sweeps across the palm at smaller, independently capped
        # angles. All axes are converted through actual local rest matrices.
        target = fingers[0][0].head_local+palm*(.028/self.actor.scale)
        for i, bone in enumerate(thumb):
            tip = thumb[i+1].head_local if i < 2 else bone.tail_local
            v = tip-bone.head_local
            aim = target-bone.head_local
            turn = v.cross(aim)
            if turn.length < 1.e-7:
                continue
            angle = min(v.angle(aim), (.40, .59, .42)[i])
            self._rotate(bone, (cast.Quaternion(turn, level*angle) for level in levels))
        self.channels.append("curl."+side)
        return True

    def animate(self, samples, opponents, weapon, first, fps):
        signals = list(cast._expressions(samples, opponents, fps))
        self._face(signals, first)
        if not self._eyes(signals):
            self.warnings.append("No safe independent pair of weighted eye controls. Gaze unchanged.")
        for side, sign in cast.SIDES:
            if not self._fingers(side, sign, samples, signals, weapon, fps):
                self.warnings.append(f"No complete open {side} hand with free finger chains. Grip unchanged.")
        return self.extra, self.channels


# Only a single, unbranched, numbered rear lock or ribbon is eligible.
# A side lock or fringe cannot be cleared by a plane behind the head.
_HAIR = ("ponytail", "backhair", "hairback", "後髪", "後ろ髪", "ポニーテール")
_RIBBON = ("headribbon", "backribbon", "ribbon", "リボン", "髪リボン")


def _strand_id(pose):
    identifiers = set()
    for text in (pose.name, pose.mmd_bone.name_j, pose.mmd_bone.name_e):
        match = re.fullmatch(r"([^\d]+)(\d{1,3})", _name(text))
        if not match:
            continue
        prefix, number = match.groups()
        if prefix in _HAIR or prefix in _RIBBON:
            identifiers.add(("hair" if prefix in _HAIR else "ribbon", int(number)))
    return next(iter(identifiers)) if len(identifiers) == 1 else None


class _Tail:
    """Head-mounted accessory bake. The seam and first link always follow the head."""

    @classmethod
    def select(cls, details, fps):
        if not 1. <= fps <= 480.:
            details.warnings.append("Unsupported frame rate for accessory follow-through.")
            return None
        bones = details.actor.rig.pose.bones
        candidates = [b for b in details.head.children if _strand_id(bones[b.name])]
        if len(candidates) != 1:
            details.warnings.append("No unique rear hair or ribbon chain. Accessories unchanged.")
            return None
        try:
            return cls(details, candidates[0], fps)
        except ValueError as exc:
            details.warnings.append(f"Kept the head accessory at rest. {exc}")
            return None

    def __init__(self, details, root, fps):
        actor, head = details.actor, details.head
        pose = actor.rig.pose.bones
        self.kind, start = _strand_id(pose[root.name])
        self.bones = chain = []
        marker = None
        bone = root
        while True:
            if (len(chain) >= 8 or start not in (0, 1) or not details._free(pose[bone.name])
                    or _strand_id(pose[bone.name]) != (self.kind, start+len(chain))):
                raise ValueError("Expected sequential free deform bones.")
            chain.append(bone)
            children = list(bone.children)
            if not children:
                break
            if len(children) != 1:
                raise ValueError("Branched chains require manual rigging.")
            bone = children[0]
            if (not bone.children and _name(bone.name).endswith(("先", "end", "tip"))
                    and (bone.head_local-chain[-1].tail_local).length*actor.scale < .001):
                marker = bone.name
                break  # optional display tail, only if unweighted
        if len(chain) < 3:
            raise ValueError("The chain needs an anchor and at least two follow-through links.")
        self.head_rest = head.matrix_local.inverted()
        self.head_center = head.head_local.copy()
        self.actor = actor
        self.channels = details.channels
        self.fps = fps
        self.points = points = [(v-self.head_center)*actor.scale for v in
                                [b.head_local for b in chain]+[chain[-1].tail_local]]
        self.segments = [v-u for u, v in zip(points, points[1:])]
        if (points[0].length > .185 or points[0].dot(actor.forward) > .01
                or any(not .018 <= d.length <= .24 for d in self.segments)
                or sum(d.length for d in self.segments) > .88):
            raise ValueError("Unexpected attachment or segment dimensions.")
        self.limits = self._clearance(details, marker)
        self.keys = [[] for _ in chain]
        self.turns = [Vector() for _ in chain]
        self.lag = [Vector() for _ in chain]
        self.previous = None
        self.older = self.tips = None

    def _clearance(self, details, marker):
        # Work in meters in the unrotated head frame. A weighted vertex
        # must be supported exclusively by neighboring links. For each
        # influence, bound the displacement caused by every upstream turn
        # by arc length. The same bounds then hold for linear skin blends.
        actor, chain = self.actor, self.bones
        index = {b.name: i for i, b in enumerate(chain)}
        face = details.face_groups-set(index)
        neck = actor.mapping["neck"]
        rear = -actor.forward
        near = [float("inf")]*len(chain)
        count = [0]*len(chain)
        radius = [0.]*len(chain)
        guard = .075
        scalp, anchor = [], []
        for mesh in details.meshes:
            local = actor.to_local @ mesh.matrix_world
            shapes = details.morphed.get(mesh.data.shape_keys, ())
            groups = {g.index: g.name for g in mesh.vertex_groups if g.name in actor.rig.data.bones}
            arm = [m for m in mesh.modifiers if m.type == "ARMATURE" and m.object == actor.rig]
            if len(arm) != 1 or arm[0].use_deform_preserve_volume:
                raise ValueError("The skin must use linear armature deformation.")
            for v in mesh.data.vertices:
                weights = [(groups[g.group], g.weight) for g in v.groups
                           if g.weight > 0. and g.group in groups]
                active = [(index[n], w) for n, w in weights if n in index]
                landmark = any(n in face or n == neck for n, _ in weights)
                if not active and not landmark:
                    continue
                # The display tip inherits every turn, but its vertices
                # are outside the measured chain's displacement bounds.
                if marker and any(n == marker for n, _ in weights):
                    raise ValueError("The display tip has skin weights and needs manual rigging.")
                point = (local @ v.co-self.head_center)*actor.scale
                if not isfinite(point.length):
                    raise ValueError("Invalid accessory weights or coordinates.")
                if landmark:
                    # The neck may rotate independently around the head
                    # pivot. Its full radius bounds any such motion.
                    guard = max(guard, point.length if any(n == neck for n, _ in weights)
                                else point.dot(rear))
                    if any(n in face and w > .25 for n, w in weights):
                        scalp.append(point)
                if not active:
                    continue
                if any((b.data[v.index].co-v.co).length*actor.scale > .00001 for b in shapes):
                    raise ValueError("A face morph also drives the accessory.")
                if (len(active) != len(weights) or abs(sum(w for _, w in active)-1.) > .005
                        or max(i for i, _ in active)-min(i for i, _ in active) > 1):
                    raise ValueError("The accessory shares weights with unrelated controls.")
                for i, weight in active:
                    distance = (point-self.points[i]).length
                    radius[i] = max(radius[i], distance)
                    near[i] = min(near[i], point.dot(rear))
                    count[i] += weight > .20
                    if i == 0 and weight > .25 and distance < .065:
                        anchor.append(point)
        if (not scalp or not anchor or min(count) < 3 or
                any(r > v.length+.135 for r, v in zip(radius, self.segments))):
            raise ValueError("The skin is loose, unweighted or detached from its chain.")
        tree = KDTree(len(scalp))
        for i, point in enumerate(scalp):
            tree.insert(point, i)
        tree.balance()
        if min(tree.find(point)[2] for point in anchor) > .025:
            raise ValueError("The anchor skin does not meet the head.")
        # An initial overlapping hair tie stays rigid. Reserve 5 mm
        # beyond the measured head and neck, including during subframes.
        spare = [d-guard-.005 for d in near]
        limits = [0.]*len(chain)
        for i in range(1, len(chain)):
            levers = [radius[j]+(self.points[j]-self.points[i]).length
                      for j in range(i, len(chain))]
            budget = min(gap/max(arm, .001) for gap, arm in zip(spare[i:], levers))
            if budget < .035:
                continue
            limits[i] = min(.22, budget*.84)
            for j, arm in enumerate(levers, i):
                spare[j] -= limits[i]*arm
        if not any(limits):
            raise ValueError("Insufficient measured head or neck clearance.")
        return limits

    def pose(self, head):
        matrix = self.actor.world @ head @ self.head_rest
        center, facing = matrix @ self.head_center, matrix.to_quaternion()
        steps = max(1, ceil(90./self.fps))
        dt = 1./(steps*self.fps)
        if self.previous is None:
            # A stationary warm start removes the arbitrary impulse from
            # the first frame, even on a take starting away from origin.
            self.previous = center.copy(), facing.copy()
            self.tips = [center+facing @ p for p in self.points[1:]]
            self.older = [p.copy() for p in self.tips]
            for _ in range(steps*3):
                self._step(center, facing, dt)
        prior, rotation = self.previous
        for n in range(steps):
            t = (n+1)/steps
            self._step(prior.lerp(center, t), rotation.slerp(facing, t), dt)
        self.previous = center, facing
        for keys, turn in zip(self.keys, self.lag):
            keys.append(cast.Quaternion(turn, turn.length) if turn.length > 1.e-6
                        else cast.Quaternion())

    def _step(self, center, facing, dt):
        origin = center+facing @ self.points[0]
        tips = []
        for i, segment in enumerate(self.segments):
            if self.limits[i]:
                velocity = (self.tips[i]-self.older[i])*exp(-14.*dt)
                projected = facing.inverted() @ (self.tips[i]+velocity-origin)
                # Only perpendicular inertia produces a turn. A short
                # upstream link cannot flip when the head changes direction.
                goal = segment.cross(projected)*(exp(-16.*dt)/segment.length_squared)
                if goal.length > self.limits[i]:
                    goal.length = self.limits[i]
                change = goal-self.turns[i]
                if change.length > 3.8*dt:
                    change.length = 3.8*dt
                self.turns[i] += change
                turn = self.turns[i]
                # Small secondary bones on a fast head turn should trail
                # the source without shivering at the input frame rate.
                step = (turn-self.lag[i])*(1.-exp(-21.*dt))
                if step.length > 2.2*dt:
                    step.length = 2.2*dt
                self.lag[i] += step
                if turn.length > 1.e-6:
                    facing = facing @ cast.Quaternion(turn, turn.length)
            origin = origin+facing @ segment
            tips.append(origin)
        self.older, self.tips = self.tips, tips

    def finish(self, curves):
        moved = False
        for bone, keys, cap in zip(self.bones, self.keys, self.limits):
            if not cap or not any(q.angle > .001 for q in keys):
                continue
            basis = bone.matrix_local.to_quaternion()
            inverse = basis.inverted()
            for turn in keys:
                for i, value in enumerate(inverse @ turn @ basis):
                    curves[bone.name, "rotation_quaternion", i].append(value)
            moved = True
        if moved:
            self.channels.append(self.kind)
