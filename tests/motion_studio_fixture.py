"""Build two original skinned humanoid fixtures for the motion Studio smoke test."""
from pathlib import Path
import sys

import bpy
from mathutils import Vector

OUTPUT = Path(sys.argv[sys.argv.index("--") + 1])

BASE = {
    "Hips": ((0, 0, .9), (0, 0, 1.07), ""),
    "Spine": ((0, 0, 1.07), (0, 0, 1.24), "Hips"),
    "Chest": ((0, 0, 1.24), (0, 0, 1.45), "Spine"),
    "Neck": ((0, 0, 1.45), (0, 0, 1.55), "Chest"),
    "Head": ((0, 0, 1.55), (0, 0, 1.78), "Neck"),
}
for side, sign in (("Left", 1), ("Right", -1)):
    for suffix, start, end, parent in (
        ("Arm", (.19, 0, 1.42), (.46, 0, 1.42), "Chest"),
        ("ForeArm", (.46, 0, 1.42), (.72, 0, 1.42), side + "Arm"),
        ("Hand", (.72, 0, 1.42), (.83, 0, 1.42), side + "ForeArm"),
        ("UpLeg", (.11, 0, .91), (.11, 0, .49), "Hips"),
        ("Leg", (.11, 0, .49), (.11, 0, .1), side + "UpLeg"),
        ("Foot", (.11, 0, .1), (.11, -.17, .045), side + "Leg"),
    ):
        BASE[side + suffix] = ((start[0] * sign, *start[1:]), (end[0] * sign, *end[1:]), parent)


if "--detail" in sys.argv:
    for side, sign in (("Left", 1), ("Right", -1)):
        for idx, digit in enumerate(("Thumb", "Index", "Middle", "Ring", "Pinky")):
            parent = side + "Hand"
            for i in range(3):
                label = side + "Hand" + digit + str(i + 1)
                y = (idx - 2) * .018
                start = (.80 + .035 * i) * sign
                BASE[label] = ((start, y, 1.42), (start + sign * .035, y, 1.42), parent)
                parent = label


def make(name, scale, color):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    arm = bpy.data.armatures.new(name)
    rig = bpy.data.objects.new(name, arm)
    bpy.context.collection.objects.link(rig)
    bpy.context.view_layer.objects.active = rig
    rig.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    vertices, faces, weights = [], [], {}
    for bone_name, (head, tail, parent) in BASE.items():
        bone = arm.edit_bones.new(bone_name)
        bone.head, bone.tail = Vector(head) * scale, Vector(tail) * scale
        if parent:
            bone.parent = arm.edit_bones[parent]
        axis = (bone.tail - bone.head).normalized()
        side = axis.cross(Vector((0, 1, 0))).normalized()
        up = axis.cross(side)
        radius = (.11 if bone_name in ("Hips", "Chest", "Spine", "Head") else .043) * scale
        if any(word in bone_name for word in ("Thumb", "Index", "Middle", "Ring", "Pinky")):
            radius = .007 * scale
        i = len(vertices)
        for center in (bone.head, bone.tail):
            for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                vertices.append(center + side * x * radius + up * y * radius)
        faces.extend(tuple(i + idx for idx in face) for face in
                     ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)))
        weights[bone_name] = list(range(i, i + 8))
    bpy.ops.object.mode_set(mode="OBJECT")
    geometry = bpy.data.meshes.new(name)
    geometry.from_pydata(vertices, [], faces)
    model = bpy.data.objects.new(name + " body", geometry)
    bpy.context.collection.objects.link(model)
    model.parent = rig
    if "--detail" in sys.argv:
        model.shape_key_add(name="Basis")
        for i, channel in enumerate(("jawOpen", "mouthSmileLeft", "eyeBlinkRight")):
            shape = model.shape_key_add(name=channel)
            shape.data[weights["Head"][i]].co.z -= .035
    skin = model.modifiers.new("Skin", "ARMATURE")
    skin.object = rig
    for bone_name, indices in weights.items():
        model.vertex_groups.new(name=bone_name).add(indices, 1, "REPLACE")
    material = bpy.data.materials.new(name)
    material.diffuse_color = color
    material.use_nodes = True
    material.node_tree.nodes.get("Principled BSDF").inputs["Base Color"].default_value = color
    model.data.materials.append(material)
    bpy.ops.export_scene.gltf(filepath=str(OUTPUT / (name + ".glb")), export_format="GLB")


if sys.argv[-1] == "--verify-fbx":
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=str(OUTPUT))
    rigs = [obj for obj in bpy.data.objects if obj.type == "ARMATURE"]
    assert len(rigs) == 2
    for rig in rigs:
        bound_meshes = [obj for obj in bpy.data.objects if obj.type == "MESH"
                        and any(mod.type == "ARMATURE" and mod.object == rig for mod in obj.modifiers)]
        assert bound_meshes, f"{rig.name} lost its mesh skin on round-trip"
        scene = bpy.context.scene
        scene.frame_set(12)
        before = {bone.name: bone.matrix_basis.to_quaternion().copy() for bone in rig.pose.bones}
        scene.frame_set(84)
        changing_bones = [bone for bone in rig.pose.bones
                          if bone.matrix_basis.to_quaternion().rotation_difference(before[bone.name]).angle > .04]
        assert len(changing_bones) >= 6, f"{rig.name} lost its bone animation on round-trip"
else:
    OUTPUT.mkdir(parents=True, exist_ok=True)
    make("Coral", 1.0, (.9, .18, .14, 1))
    make("Cobalt", .92, (.1, .35, .9, 1))
