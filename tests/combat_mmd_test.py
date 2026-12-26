"""Isolated Blender 5.3 combat retarget regression. Run from the CAI source root.

blender --background --factory-startup --disable-autoexec --python-exit-code 1 \
    --python tests/combat_mmd_test.py -- /absolute/path/to/mmd-4.5.14

Uses only original generated rig fixtures. No user model, network, installed
preference changes, or external testing framework required.
"""
from hashlib import sha256
import json
from math import dist
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory


def _fixture(cast, pmx, folder, name, english=False, altered=False, reach=1.):
    """Build a compact skinned mannequin with deliberately misleading display axes."""
    p = cast._reference()
    model = pmx.Model()
    model.name = model.name_e = name
    model.comment = "Original generated CAI test fixture"
    indices = {}
    scale = .83 if altered else 1.

    def point(v):
        return tuple(scale*12.5*c for c in (v.y*(1.025 if altered else 1.),
                                          v.z*(.965 if altered else 1.), -v.x))

    def joint(key, jp, parent, pos):
        b = pmx.Bone()
        b.name = key if english else jp
        b.name_e = key if english else ""
        b.parent = indices.get(parent, -1)
        b.isMovable = not parent
        b.location = point(pos)
        # Deliberately unrelated to the child joint. Retargeting from
        # these display tails instead of anatomical vectors must fail.
        b.displayConnection = (.07, .35, -.2)
        index = indices[key] = len(model.bones)
        model.bones.append(b)
        if not parent:
            return
        # Four vertices with BDEF1 per joint. Feet include weighted support
        # points to expose sole penetration on the differently scaled rig.
        base = len(model.vertices)
        if key.startswith("foot."):
            offsets = ((-.05, -.03, -.089), (-.05, .03, -.089), (.16, 0, -.089), (0, 0, .03))
        else:
            offsets = ((0, .03, 0), (-.03, -.03, 0), (.03, -.03, 0), (0, 0, .04))
        for offset in offsets:
            vertex = pmx.Vertex()
            vertex.co = point(pos+cast.V(offset))
            vertex.normal = (0., 1., 0.)
            vertex.weight = pmx.BoneWeight()
            vertex.weight.bones = [index]
            model.vertices.append(vertex)
        for face in ((0, 1, 2), (1, 0, 3), (0, 2, 3), (2, 1, 3)):
            model.faces.append(tuple(base+i for i in face))

    joint("root", "全ての親", "", cast.V())
    joint("pelvis", "下半身", "root", p["pelvis"])
    joint("spine", "上半身", "root", p["spine"])
    joint("chest", "上半身２", "spine", p["chest"])
    joint("neck", "首", "chest", p["neck"])
    joint("head", "頭", "neck", p["head"])
    for side, sign in cast.SIDES:
        s = "."+side
        jp = "左" if sign > 0 else "右"
        for key in ("elbow", "wrist", "hand"):
            p[key+s] = p["shoulder"+s].lerp(p[key+s], reach)
        joint("clavicle"+s, jp+"肩", "chest", p["chest"])
        joint("upper_arm"+s, jp+"腕", "clavicle"+s, p["shoulder"+s])
        joint("forearm"+s, jp+"ひじ", "upper_arm"+s, p["elbow"+s])
        joint("hand"+s, jp+"手首", "forearm"+s, p["wrist"+s])
        joint("finger3"+s, jp+"中指１", "hand"+s, p["hand"+s])
        joint("thigh"+s, jp+"足", "pelvis", p["hip"+s])
        joint("shin"+s, jp+"ひざ", "thigh"+s, p["knee"+s])
        joint("foot"+s, jp+"足首", "shin"+s, p["ankle"+s])
        joint("toe"+s, jp+"つま先", "foot"+s, p["toe"+s])
    mat = pmx.Material()
    mat.name = mat.name_e = "Azure"
    mat.diffuse, mat.ambient = (.15, .6, .9, 1.), (.08, .32, .5)
    mat.specular, mat.edge_color = (0., 0., 0.), (0., 0., 0., 1.)
    mat.vertex_count = 3*len(model.faces)
    model.materials.append(mat)
    path = folder / (name+".pmx")
    pmx.save(str(path), model)
    if not english and reach == 1.:
        _pmd(folder/"Legacy.pmd", model)
        texture = pmx.Texture()
        texture.path = "unavailable.png"
        model.textures.append(texture)
        mat.texture = 0
        pmx.save(str(folder/"MissingTexture.pmx"), model)
        model.textures.clear()
        mat.texture = -1
        model.bones[indices["forearm.R"]].name = "Unknown"
        pmx.save(str(folder/"Missing.pmx"), model)
    return path


def _pmd(path, model):
    """PMD 1.0, Shift-JIS bone names, one material and a base morph."""
    with path.open("wb") as stream:
        def write(pattern, *args):
            stream.write(struct.pack("<"+pattern, *args))

        write("3sf20s256s", b"Pmd", 1., b"Legacy", b"Original CAI fixture")
        write("I", len(model.vertices))
        for v in model.vertices:
            i = v.weight.bones[0]
            write("8fHHBB", *v.co, *v.normal, *v.uv, i, i, 100, 0)
        write("I", 3*len(model.faces))
        for a, b, c in model.faces:
            write("3H", c, b, a)
        m = model.materials[0]
        write("I11fbBI20s", 1, *m.diffuse, 0., *m.specular, *m.ambient, -1, 0, m.vertex_count, b"")
        write("H", len(model.bones))
        for i, bone in enumerate(model.bones):
            tail = next((j for j, b in enumerate(model.bones) if b.parent == i), 0)
            write("20sHHBH3f", bone.name.encode("cp932"), bone.parent & 65535,
                  tail, int(not i), 0, *bone.location)
        write("HH20sIB", 0, 1, b"base", len(model.vertices), 0)
        for i, vertex in enumerate(model.vertices):
            write("I3f", i, *vertex.co)
        write("BBIB", 0, 0, 0, 0)
        for i in range(10):
            write("100s", f"toon{i+1:02d}.bmp".encode())
        write("II", 0, 0)


def _take(cast):
    frames = []
    for i in range(16):
        frame = []
        for sign in (1, -1):
            p = cast._reference()
            theta = i/16
            arm = cast.Quaternion(cast.Y, -theta)
            for key in ("elbow.R", "wrist.R", "hand.R"):
                p[key] = p["shoulder.R"] + arm @ (p[key]-p["shoulder.R"])
            p["grip"] = p["hand.R"].copy()
            p["tip"] = p["grip"]+cast.X*.82
            facing = cast.Quaternion(cast.Z, 0. if sign == 1 else 3.141592653589793)
            frame.append({k: list(facing @ v-cast.X*sign*(1.55-.32*theta)) for k, v in p.items()})
        frames.append(frame)
    return frames


def _round_trip(bpy, mmd, paths, frames, folder):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.frame_set(8, subframe=.25)
    rigs, report = mmd.build_cast(frames, models=paths, first_frame=7)
    assert not bpy.context.preferences.addons.get("mmd_tools")
    assert scene.frame_current == 8 and abs(scene.frame_subframe-.25) < .0001
    assert len(rigs) == 2 and sum(obj.type == "ARMATURE" for obj in scene.objects) == 2
    assert all(r.animation_data.action for r in rigs)
    json.dumps(report, allow_nan=False)
    assert len(report["contact_drift_mm"]) == len(frames)
    for n, error in enumerate(report["contact_drift_mm"]):
        assert abs(error-sum(a["drift_mm"][n] for a in report["actors"])) < .0001
    names = [r.name for r in rigs]
    saved = str(folder/"check.blend")
    bpy.ops.wm.save_as_mainfile(filepath=saved, compress=True)
    bpy.ops.wm.open_mainfile(filepath=saved, load_ui=False, use_scripts=False)
    scene = bpy.context.scene
    for i, path in enumerate(paths):
        if path is None:
            assert report["actors"][i]["kind"] == "original"
            continue
        rig = scene.objects[names[i]]
        info = report["actors"][i]
        assert info["kind"] == path.suffix[1:] and info["max_hand_drift_mm"] < 1.
        assert info["max_foot_drift_mm"] < 3.
        mapping = rig["cai_combat_mapping"]
        mesh = next(obj for obj in scene.objects if obj.type == "MESH" and
                    any(m.type == "ARMATURE" and m.object == rig for m in obj.modifiers))
        assert mesh.data.materials[0].node_tree
        for j, frame in enumerate(frames):
            scene.frame_set(j+7)
            graph = bpy.context.evaluated_depsgraph_get()
            actor = rig.evaluated_get(graph)
            actual = actor.matrix_world @ actor.pose.bones[mapping["finger.R"]].head
            assert dist(actual, frame[i]["grip"]) < .001
            posed = mesh.evaluated_get(graph)
            floor = min((posed.matrix_world @ v.co).z for v in posed.data.vertices)
            assert -.0001 < floor < .002
    print("Verified", [a["kind"] for a in report["actors"]])


def main():
    import bpy
    process = sys.argv[:sys.argv.index("--")] if "--" in sys.argv else sys.argv
    if (not bpy.app.background or "--factory-startup" not in process
            or "--disable-autoexec" not in process or "--enable-autoexec" in process):
        raise RuntimeError("Use a background factory-startup process with auto-execution disabled.")
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"/"motion-studio"))
    import combat_cast as cast
    import combat_mmd as mmd
    mmd.register(sys.argv[sys.argv.index("--")+1])
    from mmd_tools.core import pmx

    with TemporaryDirectory(prefix="CAI-Combat-Test-") as tmp:
        folder = Path(tmp)
        frames = _take(cast)
        jp = _fixture(cast, pmx, folder, "Japanese")
        en = _fixture(cast, pmx, folder, "English", english=True, altered=True)
        short = _fixture(cast, pmx, folder, "Short", reach=.82)
        legacy = folder/"Legacy.pmd"
        files = (jp, en, legacy)
        originals = [sha256(p.read_bytes()).digest() for p in files]
        for paths in ((jp, en), (None, legacy), (jp, jp)):
            _round_trip(bpy, mmd, paths, frames, folder)
        bpy.ops.wm.read_factory_settings(use_empty=True)
        _, report = mmd.build_cast(frames, models=(short, None))
        assert max(report["contact_drift_mm"]) > 50.
        assert any("Grip drift" in text for text in report["warnings"])
        for invalid in (folder/"Missing.pmx", folder/"MissingTexture.pmx",
                        folder/"missing.pmd", "relative.pmx"):
            objects = set(bpy.data.objects)
            try:
                mmd.build_cast(frames, models=(invalid, None))
            except ValueError as exc:
                if invalid == folder/"Missing.pmx":
                    assert "forearm.R" in str(exc)
                if invalid == folder/"MissingTexture.pmx":
                    assert "texture" in str(exc)
            else:
                raise AssertionError("An invalid model selection silently succeeded")
            assert objects == set(bpy.data.objects)
        assert originals == [sha256(p.read_bytes()).digest() for p in files]
        bpy.ops.wm.read_factory_settings(use_empty=True)
    print("Combat MMD regression passed")


if __name__ == "__main__":
    main()
