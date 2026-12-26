"""Blender scene assembly for Fight Studio. Run through the bundled job worker."""
from __future__ import annotations

import json
import math
import os
from pathlib import Path
import sys

import bpy
from mathutils import Matrix

ROOT = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT))

from combat_camera import SENSOR, _basis, frame_shots, confirmed_impact
from combat_stage import collection, dress


def _set_view(obj, camera):
    r, up, f = _basis(*camera["angles"])
    q = Matrix((r, up, tuple(-v for v in f))).transposed().to_quaternion()
    if obj.rotation_quaternion.dot(q) < 0:
        q.negate()
    obj.location = camera["eye"]
    obj.rotation_quaternion = q
    obj.data.lens = camera["lens"]
    if camera["ortho"]:
        obj.data.type = 'ORTHO'
        obj.data.ortho_scale = camera["ortho"]


def _new_camera(name, group):
    data = bpy.data.cameras.new(name)
    data.clip_start, data.clip_end = .05, 300.
    data.sensor_fit, data.sensor_width = 'HORIZONTAL', SENSOR
    obj = bpy.data.objects.new(name, data)
    obj.rotation_mode = "QUATERNION"
    obj.data.display_size = .19
    group.objects.link(obj)
    return obj


def cameras(scene, plan, solution, director):
    fixed = frame_shots(plan, solution, True)
    selected = frame_shots(plan, solution) if director else fixed
    group = collection("Direction   /   fixed and live")
    review = _new_camera("00   Full contact check", group)
    _set_view(review, fixed["cameras"][0])
    scene.camera = review
    active = []
    if director:
        for i, shot in enumerate(selected["shots"]):
            label = "%02d   %s" % (i+1, shot["kind"].title())
            cam = _new_camera(label, group)
            active.append(cam)
            for frame in range(shot["first"], shot["end"]):
                _set_view(cam, selected["cameras"][frame])
                for prop in ("location", "rotation_quaternion"):
                    cam.keyframe_insert(data_path=prop, frame=frame+1, group="Shot")
            scene.timeline_markers.new(label, frame=shot["first"]+1).camera = cam
        scene.camera = active[0]
    for i, event in enumerate(solution["report"]["contacts"]):
        label = "%02d %s / %s %s" % (i+1, "B" if event["actor"] else "A",
                                      event["move"], event["response"])
        scene.timeline_markers.new(label, frame=event["frame"]+1)
    return selected, review, active


def configure(scene, fps, count, size, samples):
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x, scene.render.resolution_y = size
    scene.render.resolution_percentage = 100
    scene.render.pixel_aspect_x = scene.render.pixel_aspect_y = 1.
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGB"
    scene.render.image_settings.compression = 12
    scene.render.use_file_extension = True
    scene.render.film_transparent = False
    scene.render.use_motion_blur = False
    scene.render.fps, scene.render.fps_base = fps, 1.
    scene.frame_start, scene.frame_end = 1, count
    scene.view_settings.view_transform = 'Standard'
    scene.view_settings.look = "None"
    scene.render.threads_mode = 'FIXED'
    scene.render.threads = min(8, max(2, (os.cpu_count() or 2)//2))
    if hasattr(scene.eevee, "taa_render_samples"):
        scene.eevee.taa_render_samples = samples
    scene.display.shading.color_type = 'MATERIAL'
    scene.display.shading.light = 'STUDIO'
    scene.display.shading.show_specular_highlight = False
    scene.display.shading.show_object_outline = True
    scene.unit_settings.system = "METRIC"
    scene.render.filepath = "//Frames/Fight_"


def build(plan, solution, size=(1280,720), quality=8, view="director", stage="terrace", accents=True,
          models=None, addon="", cast_report=None, performance=False, impact_style=None):
    import combat_cast
    if view not in ("locked", "director"):
        raise ValueError("Unknown camera.")
    scene = bpy.context.scene
    fps, count = plan["fps"], plan["frames"]
    configure(scene, fps, count, size, quality)
    scene.name = "CAI   /   Fight Studio"
    action = solution["frames"]
    if models and any(models):
        import combat_mmd
        combat_mmd.register(addon)
        rigs, checks = combat_mmd.build_cast(action, models=models, first_frame=1, fps=fps, performance=performance)
        suppressed = []
        for event in solution["report"]["contacts"]:
            frame = event["frame"]
            drift = checks["contact_drift_mm"][frame]
            if confirmed_impact(event) and not confirmed_impact(event, drift):
                suppressed.append(str(frame))
        if suppressed and accents and view == "director":
            checks["warnings"].append("Impact flashes held back for rig drift at frames " + ", ".join(suppressed) + ".")
        if cast_report is not None:
            cast_report.update(checks)
        note = bpy.data.texts.new("Retarget audit.json")
        note.write(json.dumps(checks, ensure_ascii=False, indent=2))
    else:
        checks = {}
        rigs = combat_cast.build_cast(action, first_frame=1, fps=fps)
    dress(scene, stage)
    framing, review, active = cameras(scene, plan, solution, view == "director")
    if accents and view == "director":
        from combat_accents import accents as draw
        artist = plan if impact_style is None else dict(plan, impactStyle=impact_style)
        draw(artist, solution, framing, float(accents), checks.get("contact_drift_mm"))
    note = bpy.data.texts.new("Choreography.json")
    note.write(json.dumps(plan, ensure_ascii=False, indent=2))
    note = bpy.data.texts.new("Contact audit.json")
    note.write(json.dumps(solution["report"], ensure_ascii=False, indent=2))
    scene.frame_set(1)
    # Put the user directly in camera view when this editable file is opened.
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == "VIEW_3D":
                space = area.spaces.active
                space.overlay.show_overlays = False
                space.region_3d.view_perspective = "CAMERA"
                space.region_3d.view_camera_zoom = 12.
                space.shading.color_type = 'MATERIAL'
    return scene, framing, rigs


def _add_sound(scene, path, packed):
    """Use one sound strip. Never pack imported textures or unrelated data."""
    from hashlib import sha256
    editor = scene.sequence_editor_create()
    strip = editor.strips.new_sound("Fight Studio / Foley", str(path), 1, 1)
    sound = strip.sound
    # Blender 5.3 renamed these fields. The older names still work in 4.5.
    if hasattr(strip, "content_start"):
        start, frames = strip.content_start, strip.content_duration
    else:
        start, frames = strip.frame_start, strip.frame_duration
    if sound is None or strip.mute or start != 1 or frames != scene.frame_end:
        raise RuntimeError("Blender did not load the complete fight sound strip.")
    raw = path.read_bytes()
    if packed:
        sound.pack()
        if not sound.packed_file or sound.packed_file.data != raw:
            raise RuntimeError("Could not pack the generated fight sound in the Blender scene.")
    sound.filepath = "//Foley.wav"
    return dict(file=sound.filepath, start=start, frames=frames, packed=bool(sound.packed_file),
                sha256=sha256(raw).hexdigest())


def main():
    config = Path(sys.argv[sys.argv.index("--")+1]).resolve()
    work = config.parent
    source = json.loads(config.read_text(encoding="utf-8"))
    doc = source["document"]
    from combat_job import SIZES, _safe_doc, _sound
    plan, settings = _safe_doc(doc)
    if bpy.app.version < (4, 5, 0):
        raise RuntimeError("Fight Studio needs Blender 4.5 or newer.")
    bpy.ops.wm.read_factory_settings(use_empty=True)
    cast = {}
    scene, direction, rigs = build(plan, source["solution"], SIZES[settings["height"]],
                                   settings["samples"], settings["view"], settings["stage"],
                                   settings["accents"], source.get("models"), source.get("addon"), cast,
                                   source.get("performance", False), settings["impactStyle"])
    audit = dict(cast=cast, actors=[r.name for r in rigs], bones=[len(r.pose.bones) for r in rigs],
                 frames=scene.frame_end, fps=scene.render.fps, samples=settings["samples"],
                 impactStyle=settings["impactStyle"] if settings["view"]=="director" and settings["accents"] else "none",
                 engine=scene.render.engine, blender=bpy.app.version_string)
    for shot in direction["shots"]:
        scene.frame_set(shot["first"]+1)
        truth = direction["cameras"][shot["first"]]["eye"]
        if math.dist(scene.camera.location, truth) > .0001:
            raise RuntimeError("An active camera is out of sequence.")
    scene.frame_set(1)
    if settings["foley"]:
        (work/"mixing").touch(exist_ok=False)
        path = work/"Foley.wav"
        audit["foley"] = _sound(path, plan, source["solution"], audit, source["models"],
                                settings["foley"], lambda: not (work/"cancel").exists())
        audit["sound"] = _add_sound(scene, path, source.get("packFoley", True))
    movie_file = work/"Fight.blend"
    if movie_file.exists() or "FINISHED" not in bpy.ops.wm.save_as_mainfile(
            filepath=str(movie_file), compress=True, relative_remap=False):
        raise RuntimeError("Could not create an editable Blender file.")
    if source["render"]:
        # Generate the movie from the camera exactly as for a silent take.
        scene.render.use_sequencer = False
        scene.render.filepath = str(work/"frames"/"Fight_")
        if "FINISHED" not in bpy.ops.render.render(animation=True):
            raise RuntimeError("The image sequence did not finish.")
    (work/"stage.json").write_text(json.dumps(audit), encoding="utf-8")


if __name__ == "__main__":
    main()
