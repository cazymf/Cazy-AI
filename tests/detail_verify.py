"""Run in Blender on the detail fixture output."""
import bpy

scene = bpy.context.scene
rig = next(o for o in scene.objects if o.type == "ARMATURE")
mesh = next(o for o in scene.objects if o.type == "MESH" and o.data.shape_keys)
def values(frame):
    scene.frame_set(frame)
    return (mesh.data.shape_keys.key_blocks["mouthSmileLeft"].value,
            {b.name: b.rotation_quaternion.copy() for b in rig.pose.bones if "LeftHand" in b.name},
            scene.camera.location.copy())

a, b = values(6), values(34)
changed = sum(a[1][name].rotation_difference(q).angle > .04 for name, q in b[1].items() if name != "LeftHand")
print("Smile", a[0], b[0], "finger rotations changed", changed, "camera travel", (a[2]-b[2]).length)
assert b[0] - a[0] > .3 and changed >= 6 and (a[2]-b[2]).length > .005
