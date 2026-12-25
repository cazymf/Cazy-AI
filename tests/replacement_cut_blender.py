"""Blender background regression. Pass the --detail fixture's Coral.glb and a fresh output directory after --."""
import json
from pathlib import Path
import sys

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "motion-studio"))
from retarget import main


def sample(n):
    second = n >= 6
    world = [[0., 0., 0., 0.] for _ in range(33)]
    for side, sign in enumerate((-1, 1)):
        world[11+side] = [sign*.2, -.5, 0., 1.]
        world[13+side] = [sign*.4, -.26 if second else -.72, .04, 1.]
        world[15+side] = [sign*.52, -.11 if second else -.91, .12, 1.]
        world[23+side] = [sign*.1, 0., 0., 1.]
        world[25+side] = [sign*.1, .4, 0., 1.]
        world[27+side] = [sign*.1, .8, 0., 1.]
    if second:
        world[16][-1] = 0.  # The first shot's visible right wrist must not leak into the second.
    image = [[(.68 if second else .32) + x*.26, .53+y*.5] for x, y, _, _ in world]
    return dict(ms=round(n*1000/24), image=image, world=world)


model, output = map(Path, sys.argv[sys.argv.index("--")+1:])
output.mkdir()
capture = output / "capture.json"
samples = [sample(n) for n in range(12)]
capture.write_text(json.dumps(dict(schema=1, fps=24., aspect=16/9, duration_ms=500,
                                   tracks=[dict(id=1, samples=samples)])), encoding="utf-8")
details = {str(row["ms"]): {"face": {"mouthSmileLeft": .2 if i < 6 else .8}}
           for i, row in enumerate(samples)}
# Frame 7 at 30 Hz decodes source frame 6 at 24 Hz. The new Blender pose starts on frame 8.
job = dict(output=str(output), capture=str(capture), assignments=[dict(tracks=[1], model=str(model), replace=True)],
           replace=True, render=False, size=[1280, 720], details=details, shotBoundaries=[[7, 250]],
           cameraKeys=[[1, 0, .12 if i < 7 else 0, 0] for i in range(15)])
path = output / "job.json"
path.write_text(json.dumps(job), encoding="utf-8")
main(path)
assert (output / "Scene.glb").stat().st_size > 1000
bpy.ops.wm.open_mainfile(filepath=str(output / "Scene.blend"), load_ui=False, use_scripts=False)
scene = bpy.context.scene
rig = next(o for o in scene.objects if o.type == "ARMATURE")
root = next(o for o in scene.objects if o.type == "EMPTY" and "Performer" in o.name)
mesh = next(o for o in scene.objects if o.type == "MESH" and o.data.shape_keys)


def inspect(frame, sub=0.):
    scene.frame_set(frame, subframe=sub)
    return (root.location.copy(), scene.camera.location.copy(), mesh.data.shape_keys.key_blocks["mouthSmileLeft"].value,
            rig.pose.bones["LeftArm"].rotation_quaternion.copy(), rig.pose.bones["RightForeArm"].rotation_quaternion.copy())


before, within, after, later = inspect(7), inspect(7, .5), inspect(8), inspect(11)
for channel in (0, 1):
    assert (before[channel] - within[channel]).length < 1e-5
    assert (after[channel] - before[channel]).length > .1
assert abs(before[2] - within[2]) < 1e-5 and after[2] - before[2] > .5
assert before[3].rotation_difference(within[3]).angle < .001
assert before[3].rotation_difference(after[3]).angle > .5
assert after[3].rotation_difference(later[3]).angle < .001
assert before[4].angle > .01 and after[4].angle < .001
print("Shot hold, independent arm poses, hidden wrist, face, root and camera verified after reload.")
