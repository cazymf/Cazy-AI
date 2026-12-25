"""Create a synchronized, editable Blender scene from CAI body tracks."""
from bisect import bisect_left
import json
import math
from pathlib import Path
import shutil
import statistics
import struct
import tempfile
import sys

import bpy
from mathutils import Matrix, Vector, Quaternion

ALIASES = {
    "hips": "hips pelvis center rootpelvis", "spine": "spine spine01 lowerbody",
    "chest": "spine1 spine02 chest upperchest upperbody", "neck": "neck neck01",
    "head": "head",
}
LIMBS = {}
for side, short, indices in (("left", "l", (11, 13, 15, 19, 23, 25, 27, 31)),
                             ("right", "r", (12, 14, 16, 20, 24, 26, 28, 32))):
    for part, names, pair in (
        ("upperarm", ("arm", "upperarm"), indices[:2]),
        ("forearm", ("forearm", "lowerarm", "elbow"), indices[1:3]),
        ("hand", ("hand", "wrist"), indices[2:4]),
        ("thigh", ("upleg", "upperleg", "thigh"), indices[4:6]),
        ("shin", ("leg", "lowerleg", "shin", "calf"), indices[5:7]),
        ("foot", ("foot", "ankle"), indices[6:8]),
    ):
        role = side + part
        ALIASES[role] = " ".join(alias for name in names for alias in (side + name, name + short, short + name))
        LIMBS[role] = pair

FINGERS = {}
for side, short in (("left", "l"), ("right", "r")):
    for digit, first in (("thumb", 1), ("index", 5), ("middle", 9), ("ring", 13), ("little", 17)):
        for j, segment in enumerate(("proximal", "intermediate", "distal")):
            role = side + digit + segment
            names = [role]
            for word in (("little", "pinky") if digit == "little" else (digit,)):
                names += [f"{side}hand{word}{j+1}", f"{side}{word}{j+1}",
                          f"{word}0{j+1}{short}", f"f{word}0{j+1}{short}", f"{short}{word}{j+1}"]
            ALIASES[role] = " ".join(names)
            FINGERS[role] = (side, first+j)


def face_channels(root, measurements):
    existing = {normalize(k): k for entry in measurements.values() for k in entry.get("face", {})}
    aliases = {"blink": ["eyeBlinkLeft", "eyeBlinkRight"], "まばたき": ["eyeBlinkLeft", "eyeBlinkRight"],
               "mouthopen": ["jawOpen"], "aa": ["jawOpen"], "あ": ["jawOpen"],
               "smile": ["mouthSmileLeft", "mouthSmileRight"], "happy": ["mouthSmileLeft", "mouthSmileRight"]}
    for obj in root.children_recursive:
        if obj.type != "MESH" or not obj.data.shape_keys:
            continue
        for key in list(obj.data.shape_keys.key_blocks)[1:]:
            name = normalize(key.name)
            keys = [existing[name]] if name in existing else aliases.get(name, [])
            if any(normalize(k) in existing for k in keys):
                yield key, keys


CHILDREN = {"hips": ("spine", "chest"), "spine": ("chest", "neck"), "chest": ("neck", "head"),
            "neck": ("head",)}
for side in ("left", "right"):
    for parent, child in (("upperarm", "forearm"), ("forearm", "hand"),
                          ("thigh", "shin"), ("shin", "foot")):
        CHILDREN[side + parent] = (side + child,)


def normalize(name):
    name = "".join(c for c in name.lower().rsplit(":", 1)[-1] if c.isalnum())
    for prefix in ("mixamorig", "jbip", "bip001", "bip01", "def", "valvebiped"):
        if name.startswith(prefix):
            return name[len(prefix):]
    return name


def import_vrm(path):
    # Use the VRM humanoid node names and Blender's binary glTF importer.
    with path.open("rb") as stream:
        header = stream.read(20)
        if len(header) != 20:
            raise ValueError(f"{path.name}: incomplete VRM container.")
        magic, version, _, json_size, chunk_type = struct.unpack("<4sIII4s", header)
        if magic != b"glTF" or version != 2 or chunk_type != b"JSON" or json_size > 32 * 1024 * 1024:
            raise ValueError(f"{path.name}: unsupported VRM container.")
        document = json.loads(stream.read(json_size))
    extensions = document.get("extensions", {})
    if "VRMC_vrm" in extensions:
        human = extensions["VRMC_vrm"]["humanoid"]["humanBones"]
    elif "VRM" in extensions:
        human = {entry["bone"]: entry for entry in extensions["VRM"]["humanoid"]["humanBones"]}
    else:
        raise ValueError(f"{path.name}: no VRM humanoid mapping.")
    role_names = {"upperleg": "thigh", "lowerleg": "shin", "lowerarm": "forearm"}
    mapping = {}
    for label, entry in human.items():
        role = label.lower()
        for side in ("left", "right"):
            if role.startswith(side):
                suffix = role[len(side):]
                if "VRMC_vrm" in extensions:
                    suffix = {"thumbmetacarpal": "thumbproximal", "thumbproximal": "thumbintermediate"}.get(suffix, suffix)
                role = side + role_names.get(suffix, suffix)
        node = document["nodes"][entry["node"]]
        if role in ALIASES and node.get("name"):
            mapping[role] = node["name"]
    with tempfile.TemporaryDirectory(prefix="cai-vrm-") as folder:
        source = Path(folder) / "Model.glb"
        shutil.copyfile(path, source)
        bpy.ops.import_scene.gltf(filepath=str(source))
    return mapping


def load_model(path, overrides, name):
    previous = set(bpy.data.objects)
    suffix = path.suffix.lower()
    declared = {}
    if suffix == ".vrm":
        declared = import_vrm(path)
    elif suffix in (".glb", ".gltf"):
        bpy.ops.import_scene.gltf(filepath=str(path))
    elif suffix == ".fbx":
        bpy.ops.import_scene.fbx(filepath=str(path))
    else:
        raise ValueError(f"{path.name}: convert to rigged GLB or FBX before importing.")
    imported = set(bpy.data.objects) - previous
    rigs = [obj for obj in imported if obj.type == "ARMATURE"]
    if len(rigs) != 1:
        raise ValueError(f"{path.name}: expected one humanoid armature, found {len(rigs)}.")
    rig = rigs[0]
    if not any(obj.type == "MESH" and any(mod.type == "ARMATURE" and mod.object == rig
               for mod in obj.modifiers) for obj in imported):
        raise ValueError(f"{path.name}: no skinned mesh is bound to its armature.")
    normalized = {normalize(bone.name): bone for bone in rig.pose.bones}
    mapped = {}
    for role, aliases in ALIASES.items():
        if role in overrides:
            bone = rig.pose.bones.get(overrides[role])
            if bone is None:
                raise ValueError(f"{path.name}: bone {overrides[role]} for {role} does not exist.")
        else:
            bone = rig.pose.bones.get(declared.get(role, "")) or next(
                (normalized[a] for a in aliases.split() if a in normalized), None)
        if bone:
            mapped[role] = bone
    required = {"hips", *[side + part for side in ("left", "right")
                          for part in ("upperarm", "forearm", "thigh", "shin")]}
    if missing := required - mapped.keys():
        raise ValueError(f'{path.name}: map missing bones in Advanced: {", ".join(sorted(missing))}')
    if len(set(mapped.values())) != len(mapped):
        raise ValueError(f"{path.name}: each role needs its own bone.")
    root = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(root)
    for obj in imported:
        obj.animation_data_clear()
        if obj.parent not in imported:
            matrix = obj.matrix_world.copy()
            obj.parent = root
            obj.matrix_world = matrix
    for bone in rig.pose.bones:
        bone.matrix_basis = Matrix.Identity(4)
    for obj in imported:
        if obj.type != "MESH":
            continue
        for material in obj.data.materials:
            if material and material.use_nodes:
                shader = next((node for node in material.node_tree.nodes
                               if node.type == "BSDF_PRINCIPLED"), None)
                if shader:
                    base_color = shader.inputs["Base Color"]
                    material.diffuse_color = base_color.default_value
                    if base_color.is_linked and base_color.links[0].from_node.type == "TEX_IMAGE":
                        material.node_tree.nodes.active = base_color.links[0].from_node
    bpy.context.view_layer.update()
    return root, rig, mapped


def basis(lateral, vertical):
    side = lateral.normalized()
    forward = side.cross(vertical).normalized()
    if forward.length < .1 or side.length < .1:
        return None
    up = forward.cross(side)
    return Matrix((side, up, forward)).transposed().to_quaternion()


def rotate_world(rig, bone, desired):
    armature_q = rig.matrix_world.to_quaternion()
    parent = bone.parent
    rest = bone.bone.matrix_local.to_quaternion()
    local_to_armature = parent.matrix.to_quaternion() @ parent.bone.matrix_local.to_quaternion().inverted() @ rest if parent else rest
    bone.rotation_quaternion = (armature_q @ local_to_armature).inverted() @ desired
    bpy.context.view_layer.update()


def hold_shot_edges(targets, cuts):
    """Hold generated keys up to the first frame of each new shot, even at subframes."""
    if not cuts:
        return
    for target in targets:
        action = target.animation_data.action if target.animation_data else None
        if not action:
            continue
        if hasattr(action, "layers"):
            curves = (curve for layer in action.layers for strip in layer.strips
                      for bag in strip.channelbags for curve in bag.fcurves)
        else:
            curves = action.fcurves
        for curve in curves:
            points = curve.keyframe_points
            for first, _ in cuts:
                index = bisect_left(points, first + 1, key=lambda p: p.co.x)
                if 0 < index < len(points):
                    points[index - 1].interpolation = "CONSTANT"
            curve.update()


def animate(scene, assignment, captures, duration, aspect, shot_scale, shot_torso, job):
    samples = {}
    for identity in assignment["tracks"]:
        for sample in captures[identity]:
            if sample["ms"] in samples:
                raise ValueError("Merged tracks overlap. Use a timed ID swap or non-overlapping fragments.")
            samples[sample["ms"]] = sample
    if not samples:
        raise ValueError("A selected performer has no observations after correction.")
    root, rig, mapped = load_model(Path(assignment["model"]), assignment.get("mapping", {}),
                                   f'Performer {assignment["tracks"][0]}')
    root["cai_track_ids"] = ",".join(map(str, assignment["tracks"]))
    details = job.get("details", {})
    camera_keys = job.get("cameraKeys", [])
    channels = list(face_channels(root, details))
    active = sorted(((role, bone) for role, bone in mapped.items()
                     if role not in FINGERS or any(FINGERS[role][0] in e for e in details.values())),
                    key=lambda item: len(item[1].parent_recursive))
    if job.get("detail"):
        job.setdefault("report", []).append(f"Rig: {len(channels)} facial controls, {sum(role in FINGERS for role, _ in active)} finger bones")
    inverse = {bone.name: role for role, bone in mapped.items()}
    rest_orientation = {role: (rig.matrix_world @ bone.bone.matrix_local).to_quaternion()
                        for role, bone in active}
    rest_head = {role: rig.matrix_world @ bone.bone.head_local for role, bone in active}
    hip = rest_head["hips"]
    rest_body = basis(rest_head["rightthigh"] - rest_head["leftthigh"],
                      (rest_head["rightupperarm"] + rest_head["leftupperarm"]) / 2 - hip)
    if not rest_body:
        raise ValueError("Could not establish an upright humanoid rest pose.")
    rest_floor = min((rig.matrix_world @ bone.bone.tail_local).z for bone in rig.pose.bones
                     if inverse.get(bone.name, "").endswith(("shin", "foot")))
    origin = -(hip.x - root.location.x), -(hip.y - root.location.y)
    if assignment.get("replace"):
        # Match the orthographic vertical field to the imported rig's torso length.
        rest_length = ((rest_head["rightupperarm"] + rest_head["leftupperarm"]) / 2 - hip).length
        shot_scale = rest_length / max(.025, shot_torso)
        root["replacement_height"] = shot_scale
    times = sorted(samples)
    prior = {}
    root_pos = None
    feet_history = {}
    boundaries = job.get("shotBoundaries", []) if assignment.get("replace") else []
    starts = {bisect_left(times, stamp): first + 1 for first, stamp in boundaries}
    for pos, ms in enumerate(times):
        sample = samples[ms]
        frame = 1 + ms * scene.render.fps / 1000
        if pos in starts:
            # The output and source clocks can differ. Start the new pose exactly at the cut.
            frame = starts[pos]
            prior.clear()
            root_pos = None
            feet_history.clear()
            for _, bone in active:
                bone.matrix_basis = Matrix.Identity(4)
            bpy.context.view_layer.update()
        elif pos + 1 in starts:
            # Timestamp rounding must not place the old pose inside the cut interval.
            frame = min(frame, starts[pos + 1] - 1)
        detail = details.get(str(ms), {})
        for key, keys in channels:
            values = detail.get("face", {})
            value = sum(values.get(k, 0.) for k in keys) / len(keys)
            key.value = min(1., max(0., value))
            key.keyframe_insert("value", frame=frame)
        ca, cb, tx, ty = camera_keys[min(round(frame-1), len(camera_keys)-1)] if camera_keys else (1, 0, 0, 0)
        roll = Quaternion((0, 1, 0), math.atan2(cb, ca))
        points = [roll @ Vector((x, z, -y)) for x, y, z, _ in sample["world"]]
        seen = [p[3] >= .45 for p in sample["world"]]
        pelvis = (points[23] + points[24]) / 2
        shoulder = (points[11] + points[12]) / 2
        pelvis_basis = basis(points[24] - points[23], shoulder - pelvis)
        shoulder_basis = basis(points[12] - points[11], shoulder - pelvis)
        xy = [Vector((x * aspect, y)) for x, y in sample["image"]]
        image_hip = (xy[23] + xy[24]) / 2
        torso_size = ((xy[11] + xy[12]) / 2 - image_hip).length
        u, v = image_hip.x - aspect / 2, image_hip.y - .5
        x = (ca * u - cb * v + tx) * shot_scale
        vertical = -(cb * u + ca * v + ty) * shot_scale
        torso_size *= math.hypot(ca, cb)
        depth = max(-1.5, min(2.5, (shot_torso / max(.035, torso_size) - 1) * 1.75))
        root.location = (origin[0] + x, origin[1] + depth, -rest_floor)
        for role, bone in active:
            bone.rotation_mode = "QUATERNION"
            if role in ("hips", "spine", "chest"):
                orientation = pelvis_basis if role == "hips" else shoulder_basis
                if orientation:
                    rotate_world(rig, bone, orientation @ rest_body.inverted() @ rest_orientation[role])
            elif role in FINGERS:
                side, start = FINGERS[role]
                hand = detail.get(side)
                bone.rotation_quaternion = Quaternion()
                if hand:
                    delta = Vector(hand[start + 1]) - Vector(hand[start])
                    direction = roll @ Vector((delta.x, delta.z, -delta.y))
                    local = bone.bone.tail_local - bone.bone.head_local
                    rest = rig.matrix_world.to_3x3() @ local
                    if direction.length > .002 and rest.length > .0001:
                        rotate_world(rig, bone, rest.rotation_difference(direction) @ rest_orientation[role])
            elif role in LIMBS:
                a, b = LIMBS[role]
                direction = points[b] - points[a]
                child = next((rest_head[r] for r in CHILDREN.get(role, ()) if r in rest_head), None)
                if child is None:
                    child = rig.matrix_world @ bone.bone.tail_local
                if seen[a] and seen[b] and direction.length > .025:
                    rest_direction = child - rest_head[role]
                    if rest_direction.length > .001:
                        desired = rest_direction.rotation_difference(direction) @ rest_orientation[role]
                        rotate_world(rig, bone, desired)
            elif role in ("neck", "head") and all(seen[i] for i in (0, 7, 8)):
                ears = (points[7] + points[8]) / 2
                face = basis(points[8] - points[7], ears - shoulder)
                if face:
                    rotate_world(rig, bone, face @ rest_body.inverted() @ rest_orientation[role])
            q = bone.rotation_quaternion.copy()
            if role in prior:
                q.make_compatible(prior[role])
                q = prior[role].slerp(q, .72)
            bone.rotation_quaternion = q
            prior[role] = q.copy()
            bone.keyframe_insert("rotation_quaternion", frame=frame, group=bone.name)
            bpy.context.view_layer.update()
        # Use a confidently visible, near-stationary low foot as a floor/contact cue.
        # Correct root height only, since one root offset cannot lock both legs.
        candidates = []
        for side, ankle, toe in (("left", 27, 31), ("right", 28, 32)):
            bone = mapped.get(side + "foot") or mapped.get(side + "shin")
            if not (seen[ankle] and seen[toe]):
                continue
            current = xy[ankle]
            previous = feet_history.get(side)
            feet_history[side] = (ms, current)
            if previous and 0 < ms - previous[0] < 180 and (current - previous[1]).length < .018:
                candidates.append((rig.matrix_world @ (bone.tail if side + "foot" not in mapped else bone.head)).z)
        if candidates:
            root.location.z -= min(.6, max(-.35, min(candidates)))
        if root_pos is not None:
            root.location = root_pos.lerp(root.location, .65)
        if assignment.get("replace"):
            bpy.context.view_layer.update()
            actual = rig.matrix_world @ mapped["hips"].head
            root.location.x += x - actual.x
            root.location.z += vertical - actual.z
        root_pos = root.location.copy()
        root.keyframe_insert("location", frame=frame)
    hold_shot_edges({root, rig, *(key.id_data for key, _ in channels)}, boundaries)
    # All actors use the same shot clock. Hide missing coverage in the Blender render.
    cuts = [0, *times, duration]
    intervals = [(a, b) for a, b in zip(cuts, cuts[1:]) if b - a > 350]
    root["cai_unobserved_intervals_ms"] = json.dumps(intervals)
    # A skinned glTF has no animated visibility channel. Key the character's
    # group scale on both sides of an uncovered interval for all formats.
    for a, b in intervals:
        first_missing = 1 if a == 0 else math.ceil(1 + (a + 150) * scene.render.fps / 1000)
        next_visible = min(scene.frame_end + 1, math.ceil(1 + b * scene.render.fps / 1000))
        if first_missing > 1:
            root.scale = (1, 1, 1)
            root.keyframe_insert("scale", frame=first_missing - 1)
        root.scale = (.00001, .00001, .00001)
        root.keyframe_insert("scale", frame=first_missing)
        root.keyframe_insert("scale", frame=max(first_missing, next_visible - 1))
        root.scale = (1, 1, 1)
        root.keyframe_insert("scale", frame=next_visible)
    return root


def apply_scene_edits(scene, camera, roots, edits):
    """Apply reviewed editable camera and skeletal corrections to the generated scene."""
    if not isinstance(edits, dict):
        raise ValueError("Scene edits must be an object")
    if set(edits) - {"camera", "lights", "bones"}:
        raise ValueError("Unknown scene edit category")
    def entries(name, limit):
        values = edits.get(name, [])
        if not isinstance(values, list) or len(values) > limit:
            raise ValueError(f"{name}: expected up to {limit} keys")
        return values
    def vec(value, size):
        if not isinstance(value, list) or len(value) != size or any(
                not isinstance(v, (int, float)) or not math.isfinite(v) or abs(v) > 10000 for v in value):
            raise ValueError("Invalid scene vector")
        return value
    def frame(ms):
        if not isinstance(ms, (int, float)) or not math.isfinite(ms) or ms < 0:
            raise ValueError("Invalid key time")
        result = round(ms * scene.render.fps / 1000) + 1
        if result > scene.frame_end:
            raise ValueError("Scene key time exceeds animation")
        return result
    def aim(obj, target):
        direction = Vector(target) - obj.location
        if direction.length < 1e-6:
            raise ValueError("Camera/light target equals position")
        obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    for key in entries("camera", 256):
        f = frame(key["ms"])
        camera.location = vec(key["position"], 3)
        aim(camera, vec(key["target"], 3))
        zoom = key.get("zoom", camera.data.ortho_scale)
        if not isinstance(zoom, (int, float)) or not .1 <= zoom <= 1000:
            raise ValueError("Camera zoom outside .1..1000")
        camera.data.ortho_scale = zoom
        camera.keyframe_insert("location", frame=f)
        camera.keyframe_insert("rotation_euler", frame=f)
        camera.data.keyframe_insert("ortho_scale", frame=f)
    lights = []
    for entry in entries("lights", 16):
        light = bpy.data.lights.new("Composition light", "AREA")
        power = entry.get("power", 500)
        if not isinstance(power, (int, float)) or not 0 <= power <= 100000:
            raise ValueError("Light power outside allowed range")
        light.energy = power
        obj = bpy.data.objects.new("Composition light", light)
        scene.collection.objects.link(obj)
        obj.location = vec(entry["position"], 3)
        aim(obj, vec(entry["target"], 3))
        lights.append(obj)
    if lights:
        scene.render.engine = "CYCLES"
        scene.cycles.samples = 16
    for key in entries("bones", 2048):
        identity = str(key["actor"])
        root = next((r for r in roots if identity in r["cai_track_ids"].split(",")), None)
        if root is None:
            raise ValueError(f"No assigned actor {identity}")
        rig = next((o for o in root.children_recursive if o.type == "ARMATURE"), None)
        bone = rig.pose.bones.get(key["bone"]) if rig else None
        if bone is None:
            raise ValueError(f"Unknown bone {key['bone']} on actor {identity}")
        rotation = Quaternion(vec(key["rotation"], 4))
        if rotation.magnitude < 1e-6:
            raise ValueError("Invalid zero quaternion")
        bone.rotation_mode = "QUATERNION"
        bone.rotation_quaternion = rotation.normalized()
        bone.keyframe_insert("rotation_quaternion", frame=frame(key["ms"]))
    scene.frame_set(1)
    return lights


def main(job_path):
    job = json.loads(job_path.read_text(encoding="utf-8-sig"))
    capture = json.loads(Path(job["capture"]).read_text(encoding="utf-8"))
    if capture["schema"] != 1:
        raise ValueError("Unsupported capture format.")
    captures = {track["id"]: track["samples"] for track in capture["tracks"]}
    for correction in job.get("swaps", []):
        a, b, cut = correction["a"], correction["b"], correction["ms"]
        first = captures[a]
        second = captures[b]
        captures[a] = [s for s in first if s["ms"] < cut] + [s for s in second if s["ms"] >= cut]
        captures[b] = [s for s in second if s["ms"] < cut] + [s for s in first if s["ms"] >= cut]
    if not job["assignments"]:
        raise ValueError("Assign at least one rigged model.")
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps = 30
    duration = capture["duration_ms"]
    scene.frame_end = max(1, math.ceil(duration * scene.render.fps / 1000))
    aspect = capture["aspect"]
    assigned = [sample for entry in job["assignments"] for identity in entry["tracks"] for sample in captures[identity]]
    if not assigned:
        raise ValueError("No captured poses for the assigned tracks.")
    torso_sizes = []
    for sample in assigned:
        xy = [Vector((x * aspect, y)) for x, y in sample["image"]]
        scale = 1.
        if job.get("cameraKeys"):
            key = job["cameraKeys"][min(round(sample["ms"] * .03), len(job["cameraKeys"])-1)]
            scale = math.hypot(*key[:2])
        torso_sizes.append(scale * ((xy[11] + xy[12] - xy[23] - xy[24]) / 2).length)
    torso = statistics.median(torso_sizes)
    roots = [animate(scene, assignment, captures, duration, aspect, .50 / max(.05, torso), torso, job)
             for assignment in job["assignments"]]
    scene.frame_set(1)
    width = max(4, max(abs(root.location.x) for root in roots) * 2 + 2)
    camera_data = bpy.data.cameras.new("Review camera")
    camera = bpy.data.objects.new("Review camera", camera_data)
    scene.collection.objects.link(camera)
    camera.location = (0, -10, 2.4)
    camera.rotation_euler = (Vector((0, 0, 1.05)) - camera.location).to_track_quat("-Z", "Y").to_euler()
    camera_data.type = "ORTHO"
    camera_data.ortho_scale = width
    scene.camera = camera
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE"
    scene.render.film_transparent = True
    scene.render.resolution_x = 960
    scene.render.resolution_y = 540
    if job.get("replace"):
        scene.render.resolution_x, scene.render.resolution_y = job["size"]
        camera.location = (0, -20, 0)
        camera.rotation_euler = (math.pi / 2, 0, 0)
        height = roots[0]["replacement_height"]
        camera_data.ortho_scale = height * max(1.0, aspect)
        for f, (a, b, dx, dy) in enumerate(job.get("cameraKeys", []), 1):
            camera.location = (dx * height, -20, -dy * height)
            camera.rotation_mode = "QUATERNION"
            camera.rotation_quaternion = Quaternion((0, 1, 0), math.atan2(b, a)) @ Quaternion((1, 0, 0), math.pi / 2)
            camera_data.ortho_scale = height * max(1.0, aspect) * math.hypot(a, b)
            camera.keyframe_insert("location", frame=f)
            camera.keyframe_insert("rotation_quaternion", frame=f)
            camera_data.keyframe_insert("ortho_scale", frame=f)
        hold_shot_edges([camera, camera_data], job.get("shotBoundaries", []))
        (Path(job["output"]) / "report.json").write_text(json.dumps(job.get("report", [])), encoding="utf-8")
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    lights = apply_scene_edits(scene, camera, roots, job.get("sceneEdits", {}))
    output = Path(job["output"])
    for obj in bpy.context.selected_objects:
        obj.select_set(False)
    for root in roots:
        root.select_set(True)
        for obj in root.children_recursive:
            obj.select_set(True)
    if job.get("cameraKeys") or job.get("sceneEdits", {}).get("camera") or lights:
        camera.select_set(True)
        for light in lights: light.select_set(True)
    bpy.ops.file.pack_all()
    bpy.ops.export_scene.gltf(filepath=str(output / "Scene.glb"), export_format="GLB",
                             use_selection=True, export_cameras=True, export_lights=True, export_animation_mode="ACTIVE_ACTIONS",
                             export_nla_strips_merged_animation_name="CAZY AI Scene", export_frame_range=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(output / "Scene.blend"))
    if job.get("fbx", False):
        # Keep the armatures together under one FBX node. Blender's importer
        # reparents skinned meshes during traversal, which can skip a sibling
        # armature if both are exported at the same level as detached meshes.
        group = bpy.data.objects.new("CAZY AI Scene", None)
        scene.collection.objects.link(group)
        group.select_set(True)
        for root in roots:
            root.parent = group
        bpy.ops.export_scene.fbx(filepath=str(output / "Scene.fbx"), use_selection=True,
                                 object_types={"EMPTY", "ARMATURE", "MESH"}, add_leaf_bones=False,
                                 bake_anim_use_nla_strips=False, bake_anim_use_all_actions=False,
                                 bake_anim_simplify_factor=0, path_mode="COPY", embed_textures=True)
    if job.get("render", True):
        (output / "frames").mkdir(exist_ok=True)
        scene.render.filepath = str(output / "frames" / "frame-")
        bpy.ops.render.render(animation=True)
    print("CAI scene generated", flush=True)


if __name__ == "__main__":
    main(Path(sys.argv[sys.argv.index("--") + 1]))
