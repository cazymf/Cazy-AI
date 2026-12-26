"""Run in an isolated background Blender, without models, addons or a render device.

blender --background --factory-startup --disable-autoexec --python-exit-code 1 \
    --python tests/combat_accents_test.py
"""
from copy import deepcopy
from hashlib import sha256
from math import isfinite
from pathlib import Path
import struct
import sys


def _check(bpy, plan, sol, framing, strength=1., drift=None):
    """Read actual Blender visibility and absolute shape-key data."""
    from combat_accents import accents
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    original = deepcopy((plan, sol, framing, drift))
    accents(plan, sol, framing, strength, drift)
    assert original == (plan, sol, framing, drift)
    result = {}
    for obj in scene.objects:
        assert obj.type == 'MESH' and not obj.visible_shadow
        keys = obj.data.shape_keys
        assert not keys.use_relative
        digest = sha256()
        for key in keys.key_blocks:
            coords = [0.]*(len(obj.data.vertices)*3)
            key.data.foreach_get('co', coords)
            assert all(isfinite(x) for x in coords)
            digest.update(struct.pack(f"<{len(coords)}f", *coords))
        for col in obj.data.color_attributes["Paint"].data:
            digest.update(struct.pack("<4f", *col.color))
        result[obj.name] = (digest.digest(), [])
    for n in range(plan["frames"]):
        scene.frame_set(n+1)
        for obj in scene.objects:
            if obj.hide_render:
                continue
            assert not obj.hide_viewport
            ticks = result[obj.name][1]
            keys = obj.data.shape_keys
            assert abs(keys.eval_time-keys.key_blocks[len(ticks)].frame) < .001
            ticks.append(n)
    for name, (_, ticks) in result.items():
        assert ticks and ticks == list(range(ticks[0], ticks[-1]+1))
        assert len(ticks) == len(scene.objects[name].data.shape_keys.key_blocks)
        assert any(s["first"] <= ticks[0] and ticks[-1] < s["end"] for s in framing["shots"])
    return result


def main():
    import bpy
    opts = sys.argv[:sys.argv.index("--")] if "--" in sys.argv else sys.argv
    if (not bpy.app.background or "--factory-startup" not in opts or "--disable-autoexec" not in opts
            or "--enable-autoexec" in opts):
        raise RuntimeError("Use a clean background Blender process with auto-execution disabled.")
    sys.dont_write_bytecode = True
    here = Path(__file__).resolve().parent
    sys.path.insert(0, str(here.parent/"tools"/"motion-studio"))
    import combat_camera, combat_solver, combat_scene

    for mode in ("hands", "sword", "rush"):
        plan = combat_solver.default_plan(mode)
        sol = combat_solver.solve(plan)
        framing = combat_camera.frame_shots(plan, sol)
        default = _check(bpy, plan, sol, framing)
        classic = _check(bpy, dict(plan, impactStyle="classic"), sol, framing)
        assert default == classic
        off = _check(bpy, dict(plan, impactStyle="off"), sol, framing)
        assert off == {n: v for n, v in classic.items() if "Glints" not in n}
        events = sol["report"]["contacts"]
        for style in ("ink", "surge"):
            plan["impactStyle"] = style
            drawings = _check(bpy, plan, sol, framing)
            name = style.title()+" impact"
            assert off == {n: v for n, v in drawings.items() if name not in n and "Landing echo" not in n}
            for i, event in enumerate(events, 1):
                key = f"{i:02d}   {name}"
                if event["response"] not in ("hit", "block"):
                    assert key not in drawings
                    continue
                assert drawings[key][1][0] == event["frame"]
                if i < len(events):
                    assert drawings[key][1][-1] < events[i]["frame"]
                if style == "surge":
                    assert drawings[key][0] != ink[f"{i:02d}   Ink impact"][0]
            if style == "ink":
                ink = drawings
            assert _check(bpy, plan, sol, framing, drift=[12.]*plan["frames"]) == off
            print(mode, style, "tested", len(drawings), "strokes at", plan["fps"], "fps")
            if mode != "rush":
                continue
            # The first kick connects at the apex. Debris must wait until the
            # actual ground touch. Neither a floating nor a stale foot counts.
            event = events[0]
            contact, landing = event["frame"], event["landing"]
            echo = "01   Landing echo"
            assert drawings[echo][1][0] == landing > contact
            drift = [0.]*plan["frames"]
            drift[landing] = 12.
            assert echo not in _check(bpy, plan, sol, framing, drift=drift)
            for before in (False, True):
                fake = deepcopy(sol)
                feet = fake["frames"][landing-int(before)][event["actor"]]
                for foot in ("heel.L", "heel.R", "toe.L", "toe.R"):
                    feet[foot][2] = .034 if before else .21
                assert echo not in _check(bpy, plan, fake, framing)
            invalid = deepcopy(sol)
            invalid["report"]["contacts"][0]["hit_body_gap_mm"] = 14.
            result = _check(bpy, plan, invalid, framing)
            assert "01   "+name not in result and echo not in result
            assert not _check(bpy, plan, sol, framing, strength=0.)
    try:
        _check(bpy, dict(plan, impactStyle="unsupported"), sol, framing)
    except ValueError:
        pass
    else:
        raise AssertionError("Unsupported impactStyle was accepted")

    # A lateral escape can scuff the floor without sparking a connection.
    evade = dict(fps=30, frames=60, impactStyle="ink", beats=[
        dict(frame=26, actor=0, move="cross", side="R", response="evade")])
    slip = combat_solver.solve(evade)
    aim = combat_camera.frame_shots(evade, slip)
    graphic = _check(bpy, evade, slip, aim)
    assert not any("impact" in k for k in graphic)
    event = slip["report"]["contacts"][0]
    for side, n in event["plants"].items():
        key = "01   Step "+side
        assert graphic[key][1][0] == n
        drift = [0.]*60
        drift[n] = 12.
        assert key not in _check(bpy, evade, slip, aim, drift=drift)
        invalid = deepcopy(slip)
        invalid["frames"][n][1]["toe."+side][2] = .1
        assert key not in _check(bpy, evade, invalid, aim)
    for style in ("off","classic"):
        cues = _check(bpy, dict(evade, impactStyle=style), slip, aim)
        assert not any("Step " in k for k in cues)

    # Every clock supports a contact at a shot boundary, including an
    # exact one-frame impact without carrying its drawing across the cut.
    for fps in (24, 30, 60):
        beat = dict(plan["beats"][-1], frame=fps)
        single = dict(fps=fps, frames=2*fps, beats=[beat], impactStyle="ink")
        motion = combat_solver.solve(single)
        cameras = combat_camera.frame_shots(single, motion)
        stepped = deepcopy(cameras)
        shot = stepped["shots"][0]
        stepped["shots"] = [dict(shot, end=fps+1), dict(shot, first=fps+1)]
        for style in ("ink", "surge"):
            single["impactStyle"] = style
            result = _check(bpy, single, motion, stepped, strength=1.5)
            assert result["01   "+style.title()+" impact"][1] == [fps]
        print("Shot isolation", fps, "fps verified")
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene, _, _ = combat_scene.build(single, motion, view="locked", accents=1.)
    assert not any("Accent drawings" in group.name for group in scene.collection.children)
    print("Fight Studio accent checks passed")


if __name__ == "__main__":
    main()
