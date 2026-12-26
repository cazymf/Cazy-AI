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


def _fixture(cast, pmx, folder, name, english=False, altered=False, reach=1.,
             expressive=False, unsafe=False, strand=None):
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

    def joint(key, jp, parent, pos, tail=None):
        b = pmx.Bone()
        b.name = key if english else jp
        b.name_e = key if english else ""
        b.parent = indices.get(parent, -1)
        b.isMovable = not parent
        b.location = point(pos)
        # Deliberately unrelated to the child joint. Retargeting from
        # these display tails instead of anatomical vectors must fail.
        b.displayConnection = (.07, .35, -.2) if tail is None else point(tail-pos)
        index = indices[key] = len(model.bones)
        model.bones.append(b)
        if not parent:
            return
        # Four vertices with BDEF1 per joint. Feet include weighted support
        # points to expose sole penetration on the differently scaled rig.
        base = len(model.vertices)
        if key.startswith("foot."):
            offsets = ((-.05, -.03, -.089), (-.05, .03, -.089), (.16, 0, -.089), (0, 0, .03))
        elif key.startswith("eye."):
            offsets = ((.02, .008, 0), (.02, -.008, 0), (.02, 0, .008), (.028, 0, 0))
        elif tail is not None:
            offsets = ((0, .004, 0), (0, -.004, 0), (0, 0, .004), (tail-pos)*.95)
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
        return base

    joint("root", "全ての親", "", cast.V())
    joint("pelvis", "下半身", "root", p["pelvis"])
    joint("spine", "上半身", "root", p["spine"])
    joint("chest", "上半身２", "spine", p["chest"])
    joint("neck", "首", "chest", p["neck"])
    joint("head", "頭", "neck", p["head"])
    if strand:
        points = ((-.065, 0, .085), (-.146, .008, .126), (-.226, 0, .035),
                  (-.281, -.023, -.108), (-.332, -.036, -.209))
        if strand == "crowded":
            points = ((-.056, 0, .055), (-.071, 0, .106), (-.084, 0, .032),
                      (-.094, 0, -.044), (-.103, 0, -.125))
        positions = [p["head"]+cast.V(v) for v in points]
        if strand != "detached":
            joint("band", "髪留め", "head", positions[0], positions[0]+cast.X*.012)
        parent = "head"
        for i, (a, b) in enumerate(zip(positions, positions[1:]), 1):
            key = f"HeadRibbon.{i:02}"
            base = joint(key, f"後髪{i}", parent, a, b)
            if strand == "stray" and i == 4:
                model.vertices[base].co = point(p["ankle.L"])
            if strand == "restricted" and i == 3:
                model.bones[indices[key]].axis = (0., 1., 0.)
            if strand == "fork" and i == 2:
                joint("Fork", "分岐", parent, a+cast.Y*.05)
            parent = key
        if strand == "hair":
            end = pmx.Bone()
            end.name, end.parent = "後髪4先", indices[parent]
            end.location = point(positions[-1])
            model.bones.append(end)
    if expressive:
        blink = pmx.VertexMorph("Blink" if english else "まばたき", "", pmx.Morph.CATEGORY_EYE)
        brow = pmx.VertexMorph("Angry" if english else "怒り", "", pmx.Morph.CATEGORY_EYEBROW)
        model.morphs.extend((blink, brow))
    for side, sign in cast.SIDES:
        s = "."+side
        jp = "左" if sign > 0 else "右"
        for key in ("elbow", "wrist", "hand"):
            p[key+s] = p["shoulder"+s].lerp(p[key+s], reach)
        joint("clavicle"+s, jp+"肩", "chest", p["chest"])
        joint("upper_arm"+s, jp+"腕", "clavicle"+s, p["shoulder"+s])
        joint("forearm"+s, jp+"ひじ", "upper_arm"+s, p["elbow"+s])
        joint("hand"+s, jp+"手首", "forearm"+s, p["wrist"+s])
        if not expressive:
            joint("finger3"+s, jp+"中指１", "hand"+s, p["hand"+s])
        else:
            pivot = p["head"]+cast.X*.04+cast.Y*(.035*sign)
            if not unsafe or side == "L":
                joint("eye"+s, jp+"目", "head", pivot)
            for key, shape, z in (("lid", blink, .005), ("brow", brow, .032)):
                pos = pivot+cast.X*.02+cast.Z*z
                if unsafe and key == "lid":
                    pos = p["ankle"+s]
                base = joint(key+s, jp+key, "head", pos)
                for index in range(base, base+4):
                    offset = pmx.VertexMorphOffset()
                    offset.index, offset.offset = index, point(-cast.Z*.010)
                    shape.offsets.append(offset)
            axis = (p["hand"+s]-p["wrist"+s]).normalized()
            span = (-cast.X).cross(axis).normalized()*sign
            for i, (en, kanji) in enumerate((("index", "人指"), ("middle", "中指"),
                                             ("ring", "薬指"), ("little", "小指"),
                                             ("thumb", "親指"))):
                start = p["hand"+s]+span*((1-i)*.021)
                delta = axis*.022
                if i == 4:
                    start = p["wrist"+s]+axis*.025+span*.028
                    delta = span*.012+axis*.015
                parent = "hand"+s
                for j in range(3):
                    if unsafe and side == "L" and i == 3 and j == 2:
                        break
                    number = str(j if i == 4 else j+1)
                    key = en+number+s
                    base = joint(key, jp+kanji+number, parent, start, start+delta)
                    if unsafe and side == "R" and i == 1 and j == 2:
                        # This finger also drives a vertex near the elbow.
                        model.vertices[base].co = point(p["elbow"+s])
                    parent, start = key, start+delta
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
    if expressive and not english and not unsafe:
        # PMD records terminal directions as explicit end bones.
        for k, index in indices.items():
            if not k.startswith(("thumb2.", "middle3.", "little3.", "ring3.", "index3.")):
                continue
            bone, end = model.bones[index], pmx.Bone()
            end.name, end.parent = bone.name+"先", index
            end.location = tuple(a+b for a, b in zip(bone.location, bone.displayConnection))
            model.bones.append(end)
        _pmd(folder/"LifeLegacy.pmd", model)
    if strand == "hair":
        _pmd(path.with_suffix(".pmd"), model)
    if not english and reach == 1. and not expressive and not strand:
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


def _pmd(path, model, texture=b""):
    """PMD 1.0, Shift-JIS names, one material and optional facial morphs."""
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
        write("I11fbBI20s", 1, *m.diffuse, 0., *m.specular, *m.ambient, -1, 0, m.vertex_count, texture)
        write("H", len(model.bones))
        for i, bone in enumerate(model.bones):
            tail = next((j for j, b in enumerate(model.bones) if b.parent == i), 0)
            write("20sHHBH3f", bone.name.encode("cp932"), bone.parent & 65535,
                  tail, int(not i), 0, *bone.location)
        write("HH20sIB", 0, 1+len(model.morphs), b"base", len(model.vertices), 0)
        for i, vertex in enumerate(model.vertices):
            write("I3f", i, *vertex.co)
        for morph in model.morphs:
            write("20sIB", morph.name.encode("cp932"), len(morph.offsets), morph.category)
            for offset in morph.offsets:
                write("I3f", offset.index, *offset.offset)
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


def _textures(bpy, cast, mmd, pmx, folder):
    from unittest.mock import patch
    from zipfile import ZipFile
    package = folder/"Model"
    palette = package/"tex"/"blue.bmp"
    palette.parent.mkdir(parents=True)
    header = struct.pack("<2sIHHIIiiHHIIiiII", b"BM", 70, 0, 0, 54, 40, 2, 2,
                         1, 24, 0, 16, 0, 0, 0, 0)
    palette.write_bytes(header+(b"\xff\x66\x00"*2+b"\0\0")*2)
    (folder/"foreign.bmp").write_bytes(palette.read_bytes())
    (package/"notes.txt").write_bytes(palette.read_bytes())
    # Reject lexical escapes before consulting any filesystem or network.
    with patch.object(mmd, "_local", side_effect=AssertionError("Probed a foreign path")):
        for value in (folder/"foreign.bmp", package/".."/"foreign.bmp", package/"notes.txt",
                      package/"tex"/"blue.bmp.zip", package/"tex"/"blue.bmp.url",
                      r"\\unreachable.invalid\assets\test.png", "https://invalid.example/blue.bmp"):
            try:
                mmd._texture_path(package, value)
            except ValueError:
                pass
            else:
                raise AssertionError("Unexpected foreign image resolution")
    model = pmx.load(str(_fixture(cast, pmx, package, "Color")))
    model.materials[0].texture = 0
    selected, unused = pmx.Texture(), pmx.Texture()
    unused.path = "../foreign.bmp"
    model.textures = [selected, unused]
    for ref in ("tex/blue.bmp", "../foreign.bmp", "notes.txt"):
        selected.path = ref
        pmx.save(str(package/"Color.pmx"), model)
        _pmd(package/"Color.pmd", model, ref.encode("ascii"))
        for path in (package/"Color.pmd", package/"Color.pmx"):
            bpy.ops.wm.read_factory_settings(use_empty=True)
            try:
                mmd._load(path, [])
            except ValueError as exc:
                assert ref != "tex/blue.bmp" and "textures" in str(exc), exc
                assert not bpy.context.scene.objects
            else:
                assert ref == "tex/blue.bmp"
                assert any(Path(im.filepath) == palette and tuple(im.size) == (2, 2)
                           for im in bpy.data.images if im.source == "FILE")
    # The picker accepts only extracted models. A renamed archive must not
    # go through the importer as a model or an image. No archive is unpacked.
    archive = package/"fixture.zip"
    with ZipFile(archive, "w") as zf:
        zf.writestr("readme.txt", "Original synthetic fixture")
    for path in (archive, package/"renamed.pmx", package/"renamed.pmd"):
        if path != archive:
            path.write_bytes(archive.read_bytes())
        try:
            mmd.preflight((path, None))
        except ValueError:
            pass
        else:
            raise AssertionError("An archive was accepted as a model")
    good = palette.read_bytes()
    selected.path = "tex/blue.bmp"
    pmx.save(str(package/"Color.pmx"), model)
    _pmd(package/"Color.pmd", model, b"tex/blue.bmp")
    print("Testing intentionally unreadable BMPs. Blender image decode errors are expected.", flush=True)
    for path in (package/"Color.pmx", package/"Color.pmd"):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        bpy.data.images.new("Keep", width=2, height=2)
        before = set(bpy.data.images)
        for data, reason in ((archive.read_bytes(), "archive"), (b"not an image", "decoded")):
            palette.write_bytes(data)
            try:
                mmd.build_cast(_take(cast)[:1], models=(path, None))
            except ValueError as exc:
                assert reason in str(exc), exc
            else:
                raise AssertionError("An invalid texture was accepted")
            assert not bpy.context.scene.objects and set(bpy.data.images) == before
        # A failed decode must not poison a repaired file in the same process.
        palette.write_bytes(good)
        mmd.build_cast(_take(cast)[:1], models=(path, None))
        assert any(Path(im.filepath) == palette and tuple(im.size) == (2, 2)
                   for im in bpy.data.images if im.source == "FILE")
    print("Verified PMX and PMD package-local texture loading")


def _performance(bpy, cast, mmd, pmx, folder):
    """A closing fist triggers a blink. Body drift is checked on the reopened scene."""
    frames = _take(cast)
    for n, (hero, rival) in enumerate(frames):
        for person, offset in ((hero, cast.V((-.39, 0., 0.))), (rival, cast.V((.39, .18, 0.)))):
            center = cast.V(person["pelvis"])
            shift = offset-cast.V((center.x, center.y, 0.))
            for key in person:
                person[key] = list(cast.V(person[key])+shift)
            person.pop("grip")
            person.pop("tip")
        origin = cast.V(rival["shoulder.L"])
        axis = cast.Quaternion(cast.Y, abs(n-8)*.18) @ (cast.V(hero["head"])-origin).normalized()
        for key, length in (("elbow.L", .306), ("wrist.L", .569), ("hand.L", .650)):
            rival[key] = list(origin+axis*length)

    def evaluate(path, enabled, groups):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        rigs, report = mmd.build_cast(frames, models=(path, None), first_frame=7, performance=enabled)
        info = report["actors"][0]
        assert set(info["performance"]) == ({"blink", "brows", "gaze", "curl.L", "curl.R"}
                                            if enabled else set()), info
        name = rigs[0].name
        saved = str(folder/"check-life.blend")
        bpy.ops.wm.save_as_mainfile(filepath=saved, compress=True)
        bpy.ops.wm.open_mainfile(filepath=saved, load_ui=False, use_scripts=False)
        scene = bpy.context.scene
        rig = scene.objects[name]
        mapping = dict(rig["cai_combat_mapping"])
        mesh = next(obj for obj in scene.objects if obj.type == "MESH" and
                    any(m.type == "ARMATURE" and m.object == rig for m in obj.modifiers))
        assert bool(mesh.data.shape_keys.animation_data) == enabled
        indices = [[v.index for v in mesh.data.vertices
                    if any(g.group == mesh.vertex_groups[key].index and g.weight > .8 for g in v.groups)]
                   for key in groups]
        assert all(indices)
        rows = []
        for j in range(len(frames)):
            scene.frame_set(j+7)
            graph = bpy.context.evaluated_depsgraph_get()
            posed = rig.evaluated_get(graph)
            skin = mesh.evaluated_get(graph)
            body = [tuple(posed.matrix_world @ p) for key, bone in mapping.items()
                    if not key.startswith("finger.") for p in
                    (posed.pose.bones[bone].head, posed.pose.bones[bone].tail)]
            rows.append([body]+[[tuple(skin.matrix_world @ skin.data.vertices[k].co) for k in group]
                                for group in indices])
        return rows, report["contact_drift_mm"]

    jp = _fixture(cast, pmx, folder, "LifeJP", expressive=True)
    en = _fixture(cast, pmx, folder, "LifeEN", english=True, expressive=True)
    for path in (jp, en, folder/"LifeLegacy.pmd"):
        groups = (("lid.L", "brow.L", "eye.L", "middle3.L", "index3.R") if path == en
                  else ("左lid", "左brow", "左目", "左中指3", "右人指3"))
        baseline, drift = evaluate(path, False, groups)
        animated, current = evaluate(path, True, groups)
        assert current == drift
        delta = [max(dist(a, b) for base, test in zip(baseline, animated)
                     for a, b in zip(base[i], test[i])) for i in range(6)]
        assert delta[0] < .000001 and all(x > minimum for x, minimum in
                                         zip(delta[1:], (.005, .002, .0005, .02, .02))), delta
        print(path.name, "body / eyelid / brow / eye / L / R (mm)", [round(d*1000, 4) for d in delta])
    bpy.ops.wm.read_factory_settings(use_empty=True)
    # No incoming threat, no gaze offset. Do not add static face curves.
    _, quiet = mmd.build_cast(_take(cast), models=(jp, None), performance=True)
    assert quiet["actors"][0]["performance"] == ["curl.L", "curl.R"]
    assert all(not o.data.shape_keys.animation_data for o in bpy.context.scene.objects
               if o.type == "MESH" and o.data.shape_keys)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    unsafe = _fixture(cast, pmx, folder, "Unsafe", expressive=True, unsafe=True)
    _, report = mmd.build_cast(frames, models=(unsafe, None), performance=True)
    info = report["actors"][0]
    assert info["performance"] == ["brows"], info
    for reason in ("blink", "Gaze unchanged", "L hand", "R hand"):
        assert any(reason in warning for warning in info["warnings"])
    try:
        mmd.build_cast(frames, models=(unsafe, None), performance="yes")
    except ValueError as exc:
        assert "boolean" in str(exc)
    else:
        raise AssertionError("A string enabled the opt-in performance pass")


def _secondary(bpy, cast, mmd, pmx, folder):
    frames = _take(cast)
    # A hard change of direction tests bounded lag and a planted seam.
    for n, (actor, _) in enumerate(frames):
        angle = 0. if n < 3 else (.8 if n < 7 else -1.1 if n < 11 else .25)
        facing = cast.Quaternion(cast.Z, angle)
        actor["nose"] = list(cast.V(actor["head"])+facing @ (cast.X*.106))
    hair = _fixture(cast, pmx, folder, "Tail", strand="hair")
    ribbon = _fixture(cast, pmx, folder, "Ribbon", strand="ribbon", english=True)
    for path, fps in ((hair, 30), (folder/"Tail.pmd", 60), (ribbon, 24)):
        names = [(f"HeadRibbon.{i:02}" if path == ribbon else f"後髪{i}") for i in range(1, 5)]
        label = "ribbon" if path == ribbon else "hair"
        samples = []
        closest = float("inf")
        peak_rate = 0.
        original = sha256(path.read_bytes()).digest()
        for enabled in (False, True):
            bpy.ops.wm.read_factory_settings(use_empty=True)
            rigs, report = mmd.build_cast(frames, models=(path, None), performance=enabled, fps=fps)
            info = report["actors"][0]
            assert info["performance"] == ([label] if enabled else []), info
            if not enabled:
                drift = report["contact_drift_mm"]
            else:
                assert report["contact_drift_mm"] == drift
            name = rigs[0].name
            saved = str(folder/"check-tail.blend")
            bpy.ops.wm.save_as_mainfile(filepath=saved, compress=True)
            bpy.ops.wm.open_mainfile(filepath=saved, load_ui=False, use_scripts=False)
            scene = bpy.context.scene
            rig = scene.objects[name]
            mapping = dict(rig["cai_combat_mapping"])
            mesh = next(obj for obj in scene.objects if obj.type == "MESH" and
                        any(m.type == "ARMATURE" and m.object == rig for m in obj.modifiers))
            groups = {g.index: g.name for g in mesh.vertex_groups}
            links = [[v.index for v in mesh.data.vertices
                      if any(groups[g.group] == key and g.weight > .5 for g in v.groups)] for key in names]
            assert all(links)
            tip, seam = links[-1], links[0]
            head = rig.data.bones[mapping["head"]]
            neck = rig.data.bones[mapping["neck"]]
            back = (head.head_local-neck.head_local).cross(
                rig.data.bones[mapping["upper_arm.L"]].head_local
                - rig.data.bones[mapping["upper_arm.R"]].head_local).normalized()
            protected = {head.name, neck.name, *(b.name for b in head.children if b.name not in names)}
            guard = [v.index for v in mesh.data.vertices if
                     any(groups[g.group] in protected and g.weight > .1 for g in v.groups)]
            previous = None
            rows = []
            for j in range(len(frames)*2-1):
                scene.frame_set(j//2+1, subframe=.5*(j%2))
                dg = bpy.context.evaluated_depsgraph_get()
                posed = rig.evaluated_get(dg)
                skin = mesh.evaluated_get(dg)
                bones = [posed.pose.bones[k] for k in names]
                angles = [b.rotation_quaternion.copy() for b in bones]
                assert all(q.angle < .221 for q in angles) and angles[0].angle < .0001
                if previous:
                    rate = max(a.rotation_difference(b).angle for a, b in zip(angles, previous))*2*fps
                    peak_rate = max(rate, peak_rate)
                    assert rate < 2.21, rate
                previous = angles
                assert all((a.tail-b.head).length < .00001 for a, b in zip(bones, bones[1:]))
                body = [tuple(posed.matrix_world @ posed.pose.bones[k].head) for k in mapping.values()]
                vertices = skin.data.vertices
                frame = posed.matrix_world @ posed.pose.bones[head.name].matrix @ head.matrix_local.inverted()
                rear = (frame.to_3x3() @ back).normalized()
                boundary = max((skin.matrix_world @ vertices[k].co).dot(rear) for k in guard)
                for group in links[2:]:
                    gap = min((skin.matrix_world @ vertices[k].co).dot(rear) for k in group)-boundary
                    closest = min(closest, gap)
                    assert gap > .005, gap
                rows.append([body]+[[tuple(skin.matrix_world @ vertices[k].co) for k in group]
                                    for group in (seam, tip)])
            samples.append(rows)
        delta = [max(dist(a, b) for base, test in zip(*samples) for a, b in zip(base[i], test[i]))
                 for i in range(3)]
        assert delta[0] < .000001 and delta[1] < .000001 and .008 < delta[2] < .14, delta
        assert max(dist(a, b) for a, b in zip(samples[0][0][2], samples[1][0][2])) < .00001
        assert sha256(path.read_bytes()).digest() == original
        print(path.name, fps, "body / seam / tip (mm)", [round(d*1000, 4) for d in delta],
              "rear clearance mm", round(closest*1000, 2), "max rad/s", round(peak_rate, 4))
    bpy.ops.wm.read_factory_settings(use_empty=True)
    _, quiet = mmd.build_cast(frames[:1]*8, models=(hair, None), performance=True)
    assert not quiet["actors"][0]["performance"]
    for kind, reason in (("stray", "loose"), ("crowded", "clearance"), ("fork", "Branched"),
                         ("detached", "anchor skin"), ("restricted", "free deform")):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        path = _fixture(cast, pmx, folder, kind, strand=kind)
        _, report = mmd.build_cast(frames, models=(path, None), performance=True)
        info = report["actors"][0]
        assert not info["performance"] and any(reason in s for s in info["warnings"]), info
    _secondary_guards(bpy, cast, mmd, pmx, folder, hair, frames)


def _secondary_guards(bpy, cast, mmd, pmx, folder, hair, frames):
    # An optional display tail is safe only if it really is unweighted.
    # An alias conflict, oversized segment or secondary driver must also
    # leave the original chain untouched, including in the legacy format.
    for case, reason in (("Weighted", "display tip"), ("Alias", "unique rear"),
                         ("Oversize", "dimensions"), ("Driven", "free deform")):
        model = pmx.load(str(hair))
        names = {b.name: i for i, b in enumerate(model.bones)}
        if case == "Weighted":
            for v in model.vertices:
                if v.weight.bones[0] == names["頭"]:
                    v.weight.bones = [names["後髪4先"]]
        elif case == "Alias":
            model.bones[names["後髪1"]].name_e = "HeadRibbon.01"
        elif case == "Oversize":
            link = model.bones[names["後髪3"]]
            link.location = tuple(a+b for a, b in zip(link.location, (0., -8., 0.)))
        else:
            link = model.bones[names["後髪3"]]
            link.hasAdditionalRotate = True
            link.additionalTransform = (names["髪留め"], 1.)
        paths = [folder/(case+".pmx")]
        pmx.save(str(paths[0]), model)
        if case in ("Weighted", "Oversize"):
            paths.append(folder/(case+".pmd"))
            _pmd(paths[-1], model)
        for path in paths:
            bpy.ops.wm.read_factory_settings(use_empty=True)
            rigs, report = mmd.build_cast(frames, models=(path, None), performance=True)
            info = report["actors"][0]
            assert not info["performance"] and any(reason in s for s in info["warnings"]), info
            for n in range(len(frames)):
                bpy.context.scene.frame_set(n+1)
                assert all(rigs[0].pose.bones[f"後髪{i}"].rotation_quaternion.angle < .0001
                           for i in range(1, 5))

    # A blink with a hidden rear-tie offset must not pull the fastened
    # hair away from the head. The other verified channels still animate.
    for n, (actor, opponent) in enumerate(frames):
        opponent["hand.L"] = list(cast.V(actor["head"])+cast.X*max(.075, .14*abs(7-n)))
    path = _fixture(cast, pmx, folder, "Combined", strand="hair", expressive=True)
    model = pmx.load(str(path))
    tie = next(i for i, bone in enumerate(model.bones) if bone.name == "髪留め")
    for mixed in (False, True):
        if mixed:
            for i, vertex in enumerate(model.vertices):
                if vertex.weight.bones[0] == tie:
                    shift = pmx.VertexMorphOffset()
                    shift.index, shift.offset = i, (0., 0., 1.)
                    model.morphs[0].offsets.append(shift)
            path = folder/"MixedBlink.pmx"
            pmx.save(str(path), model)
        bpy.ops.wm.read_factory_settings(use_empty=True)
        _, report = mmd.build_cast(frames, models=(path, None), performance=True)
        info = report["actors"][0]
        expected = ["brows", "gaze", "curl.L", "curl.R", "hair"]
        assert info["performance"] == (expected if mixed else ["blink"]+expected), info
        assert any("blink" in s for s in info["warnings"]) == mixed
    print("Verified display tips, secondary drivers, overextension, aliases and blink isolation")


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
        _textures(bpy, cast, mmd, pmx, folder)
        _performance(bpy, cast, mmd, pmx, folder)
        _secondary(bpy, cast, mmd, pmx, folder)
        assert originals == [sha256(p.read_bytes()).digest() for p in files]
        bpy.ops.wm.read_factory_settings(use_empty=True)
    print("Combat MMD regression passed")


if __name__ == "__main__":
    main()
