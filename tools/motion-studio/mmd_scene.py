"""Blender-side MMD scene builder. Runs in a separate, clean Blender process."""
import json
import math
from pathlib import Path
import sys

import bpy


def select_only(obj):
    bpy.ops.object.select_all(action="DESELECT")
    obj.hide_set(False)
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj


def load_model(path, types):
    existing = set(bpy.data.objects)
    result = bpy.ops.mmd_tools.import_model(filepath=str(Path(path).resolve()), scale=.08,
                                            types=types, clean_model=True)
    if "FINISHED" not in result:
        raise RuntimeError("MMD model import failed")
    return [obj for obj in bpy.data.objects if obj not in existing]


def import_motion(target, path):
    select_only(target)
    if "FINISHED" not in bpy.ops.mmd_tools.import_vmd(
            filepath=str(Path(path).resolve()), scale=.08, update_scene_settings=False,
            bone_mapper="PMX", detect_camera_changes=True):
        raise RuntimeError("VMD import failed")


def curves(action):
    for layer in action.layers:
        for strip in layer.strips:
            for bag in strip.channelbags:
                yield from bag.fcurves


def retime(fps):
    # VMD times are 30 Hz. Scale Bezier handles too, preserving the original easing.
    for action in bpy.data.actions:
        for curve in curves(action):
            for point in curve.keyframe_points:
                left, right = point.handle_left.x, point.handle_right.x
                point.co.x = 1 + (point.co.x - 1) * fps / 30
                point.handle_left.x = 1 + (left - 1) * fps / 30
                point.handle_right.x = 1 + (right - 1) * fps / 30
            curve.update()


def toon_material(material):
    # Keep textured transparency and the imported MMD material for later editing.
    tree = material.node_tree
    if not tree:
        return
    texture = tree.nodes.get("mmd_base_tex")
    if not texture or not texture.image:
        return
    output = next((n for n in tree.nodes if n.type == "OUTPUT_MATERIAL" and n.is_active_output), None)
    if output is None:
        return

    def node(kind, x, y):
        item = tree.nodes.new("ShaderNode" + kind)
        item.location = x, y
        item.label = "CAI Toon"
        return item

    connect = tree.links.new
    normal = node("NewGeometry", -900, 1000)
    light = node("VectorMath", -700, 1000)
    light.operation = "DOT_PRODUCT"
    light.inputs[1].default_value = (-.44, -.61, .66)
    connect(normal.outputs["Normal"], light.inputs[0])
    ramp = node("ValToRGB", -490, 1000)
    connect(light.outputs["Value"], ramp.inputs[0])
    ramp.color_ramp.interpolation = "EASE"
    low, high = ramp.color_ramp.elements
    low.position, low.color = .04, (.69, .66, .82, 1)
    high.position, high.color = .25, (1.06, 1.02, 1.04, 1)
    shade = node("MixRGB", -180, 1000)
    shade.blend_type = "MULTIPLY"
    shade.inputs[0].default_value = 1
    connect(texture.outputs["Color"], shade.inputs[1])
    connect(ramp.outputs[0], shade.inputs[2])
    edge = node("LayerWeight", -200, 800)
    rim = node("MixRGB", 30, 1000)
    rim.blend_type = "ADD"
    rim.inputs[2].default_value = (.045, .055, .095, 1)
    connect(edge.outputs["Facing"], rim.inputs[0])
    connect(shade.outputs[0], rim.inputs[1])
    color = node("Emission", 250, 1000)
    connect(rim.outputs[0], color.inputs[0])
    mix = node("MixShader", 460, 1000)
    name = material.mmd_material.name_j or material.name
    if name == "星目" or material.mmd_material.alpha <= 0:
        mix.inputs[0].default_value = 0
    elif name in {"髮", "髪", "裙1", "裙2", "裙摆"}:
        # Opaque shells can store specular data in the texture alpha channel.
        mix.inputs[0].default_value = 1
    else:
        connect(texture.outputs["Alpha"], mix.inputs[0])
    connect(node("BsdfTransparent", 230, 800).outputs[0], mix.inputs[1])
    connect(color.outputs[0], mix.inputs[2])
    connect(mix.outputs[0], output.inputs["Surface"])
    material.cycles.emission_sampling = "NONE"


def apply_toon(meshes):
    # Some PMX exporters use coincident '+' meshes for additive MME passes.
    # Suppress those duplicates only in the imported copy, retaining the diffuse surface.
    import bmesh
    for mesh in meshes:
        materials = mesh.data.materials
        names = {m.name for m in materials if m}
        duplicates = {i for i, m in enumerate(materials) if m and m.name.endswith("+") and m.name[:-1] in names}
        if duplicates:
            bm = bmesh.new()
            bm.from_mesh(mesh.data)
            faces = [f for f in bm.faces if f.material_index in duplicates]
            bmesh.ops.delete(bm, geom=faces, context="FACES_ONLY")
            bm.to_mesh(mesh.data)
            bm.free()
            mesh.data.update()
    for mat in {m for mesh in meshes for m in mesh.data.materials if m}:
        toon_material(mat)


def follow(scene, camera, rig):
    # Animated framing from the actual posed skeleton. Exclude physics helper bones.
    names = {"頭", "首", "左足首", "右足首", "左手首", "右手首", "左ひざ", "右ひざ",
             "左ひじ", "右ひじ", "センター", "上半身", "下半身"}
    bones = [b for b in rig.pose.bones if b.mmd_bone.name_j in names]
    if len(bones) < 5:
        bones = [b for b in rig.pose.bones if b.bone.use_deform]
    if not bones:
        raise ValueError("No bones found for automatic framing")
    camera.data.type = "ORTHO"
    camera.rotation_euler = (math.pi / 2 - .09, 0, 0)
    ratio = scene.render.resolution_x / scene.render.resolution_y
    poses = []
    stride = max(1, scene.render.fps // 6)
    for frame in sorted(set(range(1, scene.frame_end, stride)) | {scene.frame_end}):
        scene.frame_set(frame)
        points = [rig.matrix_world @ b.head for b in bones]
        x, y, z = zip(*points)
        poses.append((frame, (min(x) + max(x)) / 2, sum(y) / len(y),
                      (min(z) + max(z)) / 2, max(x) - min(x), max(z) - min(z)))
    height = max(p[-1] for p in poses)
    span = max(height * 1.63, max(p[-2] for p in poses) * 1.35 / ratio, .1)
    for i, (frame, x, y, z, _, _) in enumerate(poses):
        nearby = poses[max(0, i-2):i+3]
        x, y, z = (sum(p[k] for p in nearby) / len(nearby) for k in (1, 2, 3))
        camera.location = x, y - 7, z + .10 * height + 7 * math.tan(.09)
        camera.data.ortho_scale = span * max(1, ratio) * (1 + .035 * math.cos(frame / scene.render.fps))
        camera.keyframe_insert("location", frame=frame)
        camera.data.keyframe_insert("ortho_scale", frame=frame)
    scene.frame_set(1)


def build(root, job):
    sys.path.insert(0, str(Path(job["addon"]).resolve()))
    import mmd_tools

    mmd_tools.register()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    render = scene.render
    scene.frame_set(1)
    types = {"MESH", "ARMATURE", "MORPHS"}
    physics = job.get("physics", False)
    if physics:
        types.add("PHYSICS")
    objects = load_model(job["model"], types)
    rig = next(obj for obj in objects if obj.type == "ARMATURE")
    model_root = next(obj for obj in objects if obj.mmd_type == "ROOT")
    meshes = [obj for obj in objects if obj.type == "MESH" and obj.mmd_type == "NONE"]
    import_motion(model_root, job["motion"])
    if not rig.animation_data or not rig.animation_data.action:
        raise ValueError("This VMD has no matching bone motion for the selected model")
    animated = [c for c in curves(rig.animation_data.action)
                if c.data_path.startswith("pose.bones[") and len(c.keyframe_points) > 1]
    if not animated:
        raise ValueError("No animated bone tracks matched the model. Check the Japanese bone names.")
    end = max(c.keyframe_points[-1].co.x for c in animated)
    if job.get("stage"):
        load_model(job["stage"], {"MESH", "ARMATURE"})
    elif not job.get("transparent"):
        bpy.ops.mesh.primitive_plane_add(size=500)
        floor = bpy.data.materials.new("Porcelain")
        floor.use_nodes = True
        shader = floor.node_tree.nodes.get("Principled BSDF")
        shader.inputs["Base Color"].default_value = (.74, .78, .85, 1)
        shader.inputs["Emission Color"].default_value = (.51, .55, .66, 1)
        shader.inputs["Emission Strength"].default_value = 1
        floor.cycles.emission_sampling = "NONE"
        bpy.context.object.data.materials.append(floor)
    if job.get("toon", True):
        apply_toon(meshes)
    bpy.ops.object.camera_add()
    camera = scene.camera = bpy.context.object
    if job.get("camera"):
        import_motion(camera, job["camera"])
        if not camera.animation_data or not camera.animation_data.action:
            raise ValueError("No camera keys in the provided camera VMD")
    fps = render.fps = int(job.get("fps", 60))
    render.fps_base = 1
    retime(fps)
    scene.frame_start = 1
    duration = float(job.get("duration") or 0)
    scene.frame_end = max(1, round(duration * fps if duration else end * fps / 30))
    render.resolution_percentage = 100
    render.resolution_x = int(job.get("width", 1280))
    render.resolution_y = int(job.get("height", 720))
    if not job.get("camera"):
        follow(scene, camera, rig)
    bodies = [o for o in objects if o.mmd_type == "RIGID_BODY"]
    if physics and bodies:
        select_only(model_root)
        if "FINISHED" not in bpy.ops.mmd_tools.build_rig():
            raise RuntimeError("MMD rigid body initialization failed")
        world = scene.rigidbody_world
        # A new MMD Tools world can be disabled even after building its joints.
        # Bake before Cycles evaluates subframes to keep dynamic meshes attached.
        world.enabled = True
        world.point_cache.frame_start = 1
        world.point_cache.frame_end = scene.frame_end
        world.solver_iterations = 20
        world.substeps_per_frame = 5
        scene.frame_set(1)
        with bpy.context.temp_override(point_cache=world.point_cache):
            if "FINISHED" not in bpy.ops.ptcache.bake(bake=True):
                raise RuntimeError("Failed to bake the MMD physics cache")
        scene.frame_set(1)
    elif physics:
        print("This model has no rigid bodies. Physics unavailable.", flush=True)
    scene.world = bpy.data.worlds.new("Studio")
    scene.world.color = (.66, .72, .83)
    scene.cycles.diffuse_bounces = 0
    bpy.ops.object.light_add(type="SUN", rotation=(.52, .58, 0))
    bpy.context.object.data.energy = 1.30
    bpy.context.object.data.angle = .08
    render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for backend in ("OPTIX", "CUDA", "HIP"):
        try:
            prefs.compute_device_type = backend
            prefs.refresh_devices()
            if any(d.type == backend for d in prefs.devices):
                for device in prefs.devices:
                    device.use = device.type == backend
                scene.cycles.device = "GPU"
                break
        except (TypeError, RuntimeError):
            continue
    scene.cycles.samples = int(job.get("samples", 16))
    scene.cycles.transparent_max_bounces = 24
    scene.cycles.use_denoising = False
    render.use_persistent_data = True
    render.use_motion_blur = bool(job.get("blur", True))
    render.motion_blur_shutter = .35
    render.film_transparent = bool(job.get("transparent"))
    render.image_settings.file_format = "PNG"
    render.image_settings.color_mode = "RGBA" if render.film_transparent else "RGB"
    render.filepath = str(root / "frames" / "######")
    scene.view_settings.view_transform = "Standard"
    select_only(rig)
    missing = []
    for image in bpy.data.images:
        if image.source != "FILE" or image.packed_file:
            continue
        if image.filepath and Path(bpy.path.abspath(image.filepath)).is_file():
            image.pack()
        else:
            missing.append(image.name)
    if missing:
        print("Unresolved texture references:", missing, flush=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(root / "scene.blend"))
    info = dict(count=scene.frame_end, endFrame=scene.frame_end, fps=fps, boneCurves=len(animated),
                missingTextures=missing,
                rigidBodies=len(bodies), device=scene.cycles.device,
                physicsBaked=bool(bodies and scene.rigidbody_world.point_cache.is_baked))
    (root / "scene.json").write_text(json.dumps(info), encoding="utf-8")
    print(info, flush=True)
    if job.get("frames", False):
        bpy.ops.render.render(animation=True)


if __name__ == "__main__":
    request = Path(sys.argv[sys.argv.index("--") + 1]).resolve()
    build(request.parent, json.loads(request.read_text(encoding="utf-8-sig")))
