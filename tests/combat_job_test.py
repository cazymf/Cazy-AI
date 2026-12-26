"""Exercise the resource worker with only Python and original movement data."""
from array import array
import copy
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import wave

ROOT = Path(__file__).resolve().parents[1]/"tools"/"motion-studio"
sys.path.insert(0, str(ROOT))
import combat_camera as camera
import combat_job as job
import combat_solver as solver


def document(style="hands", **settings):
    return dict(format="cazy-fight", schema=1, plan=solver.default_plan(style), settings=settings)


def start(request, folder, code=0):
    raw = request if isinstance(request, bytes) else json.dumps(request).encode()
    child = subprocess.run([sys.executable, "-I", "-B", "-u", str(ROOT/"combat_job.py")],
                           input=raw, capture_output=True, cwd=folder, timeout=30)
    events = [json.loads(line) for line in child.stdout.splitlines()]
    assert child.returncode == code and events, (child.returncode, child.stdout[-128:], child.stderr[-128:])
    return events


class JobTest(unittest.TestCase):
    def test_isolated_worker(self):
        with tempfile.TemporaryDirectory(prefix="fight isolated ") as tmp:
            examples = start(dict(mode="examples"), tmp)[-1]["plans"]
            for name in ("hands", "rush", "sword"):
                self.assertEqual(examples[name], solver.default_plan(name))
            steps = start(dict(mode="preview", document=document("rush")), tmp)
            self.assertEqual([r["phase"] for r in steps], ["solving", "preview"])
            solved = json.loads((Path(tmp)/"preview.json").read_text(encoding="utf8"))
            self.assertEqual(len(solved["frames"]), 90)
            self.assertEqual(solved["report"]["contacts"][0]["frame"], 26)

    def test_no_external_document_fields(self):
        for field in ("destination", "addon", "models", "program", "ffmpeg", "script", "command"):
            for level in ("root", "plan", "settings", "beat"):
                source = document()
                scope = {"root": source, "beat":source["plan"]["beats"][2], **source}
                scope[level][field] = "forbidden"
                with self.assertRaises(ValueError):
                    job.compute(source)
        for bad in (dict(view="tracking"),dict(stage="x"),dict(accents=True),
                    dict(samples=12),dict(height=721),dict(accents=float("nan"))):
            with self.assertRaises(ValueError):
                job.compute(document(**bad))

    def test_legacy_and_optional_render_settings(self):
        original = document()
        del original["settings"]
        _, controls = job._safe_doc(original)
        self.assertEqual((controls["foley"], controls["impactStyle"], controls["hitStop"]),
                         (0., "classic", 0))
        self.assertNotIn("settings", original)
        for style in ("classic", "ink", "surge", "off"):
            _, controls = job._safe_doc(document(foley=2, hitStop=4, impactStyle=style))
            self.assertEqual(controls["impactStyle"], style)
        for invalid in (dict(foley=True), dict(foley=-.1), dict(foley=2.1), dict(foley=float("nan")),
                        dict(impactStyle=""), dict(impactStyle=1), dict(hitStop=True),
                        dict(hitStop=-1), dict(hitStop=5), dict(hitStop=1.)):
            with self.assertRaises(ValueError):
                job._safe_doc(document(**invalid))
        self.assertEqual(job.compute(original), job.compute(document(foley=1., impactStyle="off")))

    def test_timing_pass_preserves_impact_marks_and_cameras(self):
        doc = document("hands", hitStop=2, foley=1.)
        base = solver.solve(doc["plan"])
        held = job.compute(doc)
        self.assertTrue(held["report"]["holds"])
        self.assertEqual(len(held["frames"]), len(base["frames"]))
        self.assertNotEqual(held["frames"], base["frames"])
        for mark in held["report"]["holds"]:
            n = mark["frame"]
            for frame in range(n, n+mark["frames"]+1):
                self.assertEqual(held["frames"][frame], base["frames"][n])
        expected = camera.frame_shots(doc["plan"], held, False)
        self.assertEqual(held["framing"]["cameras"], expected["cameras"])
        with tempfile.TemporaryDirectory() as tmp, patch.object(job, "emit"):
            report = job._sound(Path(tmp)/"Foley.wav", doc["plan"], held, {}, ["", ""], 1., lambda: True)
        self.assertEqual([e["frame"] for e in report["events"] if e["kind"] in ("body", "block", "metal")],
                         [c["frame"] for c in base["report"]["contacts"] if camera.confirmed_impact(c)])

    def test_foley_requires_valid_rig_report_and_obeys_drift(self):
        p = dict(fps=24, frames=24, beats=[
            dict(frame=12, actor=0, move="cross", response="hit", side="R")])
        s = solver.solve(p)
        with tempfile.TemporaryDirectory() as tmp, patch.object(job, "emit"):
            path = Path(tmp)/"Foley.wav"
            with self.assertRaises(RuntimeError):
                job._sound(path, p, s, {"cast": {}}, ["import", ""], 1., lambda: True)
            self.assertFalse(path.exists())
            with self.assertRaises(InterruptedError):
                job._sound(path, p, s, {"cast": {}}, ["", ""], 1., lambda: False)
            self.assertFalse(path.exists())
            drift = [0.]*24
            drift[12] = 12.
            stage = dict(cast=dict(contact_drift_mm=drift))
            report = job._sound(path, p, s, stage, ["import", ""], 1., lambda: True)
            self.assertEqual((report["impacts"], report["suppressed"]), (0, [12]))
            self.assertTrue(path.is_file())
            self.assertTrue(any(e["kind"] == "air" for e in report["events"]))

    def test_scene_sound_matches_delivered_wav(self):
        from hashlib import sha256
        p = dict(fps=24, frames=25, beats=[
            dict(frame=12, actor=0, move="cross", response="hit", side="R")])
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/"Foley.wav"
            info = job._sound(path, p, solver.solve(p), {}, ["", ""], 1., lambda: True)
            track = dict(file="//Foley.wav", start=1, frames=25, packed=True,
                         sha256=sha256(path.read_bytes()).hexdigest())
            def audit(sound):
                return job._scene_sound(path, dict(foley=info, sound=sound), p, True)
            self.assertEqual(audit(track), info)
            for invalid in (None, dict(track, file="absolute.wav"), dict(track, start=2),
                            dict(track, frames=24), dict(track, packed=False)):
                with self.assertRaises(RuntimeError):
                    audit(invalid)
            raw = path.read_bytes()
            path.write_bytes(raw[:60] + bytes(len(raw)-60))
            with self.assertRaises(RuntimeError):
                audit(track)
            with self.assertRaises(ValueError):
                job._safe_doc(document(packFoley=False))

    def test_portable_scene_sound(self):
        """Reopen packed, linked and silent files in a clean background process."""
        blender = Path(os.environ.get("CAI_BLENDER", ""))
        if not blender.is_absolute() or not blender.is_file():
            self.skipTest("Set CAI_BLENDER to exercise saved Blender sound strips.")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for mode, fps in (("packed", 24), ("linked", 30), ("silent", 60)):
                dest = root/mode
                dest.mkdir()
                doc = document(foley=0 if mode == "silent" else 1.)
                doc["plan"] = dict(fps=fps, frames=fps+1, beats=[
                    dict(frame=fps//2, actor=0, move="cross", response="hit", side="R")])
                request = dict(document=doc, destination=str(dest), blender=str(blender), mode="scene")
                if mode == "linked":
                    request.update(packFoley=False)
                self.assertEqual(start(request, root)[-1]["phase"], "ready")
                moved = root/(mode+" moved")
                moved.mkdir()
                (moved/"Fight.blend").write_bytes((dest/"Fight.blend").read_bytes())
                if mode == "linked":
                    (moved/"Foley.wav").write_bytes((dest/"Foley.wav").read_bytes())
                self.assertEqual((dest/"Foley.wav").exists(), mode != "silent")
            script = root/"inspect_saved.py"
            script.write_text('''
from pathlib import Path
import bpy
root = Path(__file__).parent
for mode in ("packed", "linked", "silent"):
    moved = root/(mode+" moved")
    bpy.ops.wm.open_mainfile(filepath=str(moved/"Fight.blend"), load_ui=False, use_scripts=False)
    scene = bpy.context.scene
    strips = list(scene.sequence_editor.strips) if scene.sequence_editor else []
    if mode == "silent":
        assert not strips and not bpy.data.sounds
        continue
    strip, = strips
    assert strip.type == "SOUND" and not strip.mute and strip.sound.filepath == "//Foley.wav"
    assert bool(strip.sound.packed_file) == (mode == "packed")
    assert not any(image.packed_file for image in bpy.data.images)
    bpy.ops.sound.mixdown(filepath=str(moved/"Mix.wav"), check_existing=False, container="WAV",
                          codec="PCM", channels="STEREO", format="S16", mixrate=48000)
''', encoding="utf-8")
            job._run([blender, "--background", "-noaudio", "--factory-startup", "--disable-autoexec",
                      "--threads", 2, "--python-exit-code", 1, "--python", script],
                     "Reopen", root, root, lambda: True)
            for mode in ("packed", "linked"):
                with wave.open(str(root/mode/"Foley.wav")) as wav:
                    samples = wav.getnframes()
                    expected = array("h", wav.readframes(samples))
                with wave.open(str(root/(mode+" moved")/"Mix.wav")) as wav:
                    self.assertEqual((wav.getframerate(), wav.getnchannels(), wav.getsampwidth()), (48000, 2, 2))
                    actual = array("h", wav.readframes(samples))  # ignore Blender's trailing mix buffer
                if sys.byteorder == "big":
                    expected.byteswap()
                    actual.byteswap()
                self.assertTrue(any(expected))
                self.assertEqual(len(actual), len(expected))
                self.assertLessEqual(max(abs(a-b) for a, b in zip(actual, expected)), 1)

    def test_aac_audit_must_be_contiguous(self):
        stream = dict(codec_name="aac", sample_rate="48000", channels=2, time_base="1/48000",
                      start_pts=0, duration_ts=2800)
        frames = [dict(best_effort_timestamp=1024*i, nb_samples=1024) for i in range(3)]
        good = dict(streams=[stream], frames=frames)
        self.assertEqual(job._check_audio(good, 2800)["trailing_padding"], 272)
        for bad in (dict(streams=[]), dict(streams=[stream, stream]),
                    dict(streams=[dict(stream, start_pts=1)]), dict(streams=[dict(stream, channels=1)]),
                    dict(streams=[dict(stream, duration_ts=2799)]), dict(frames=[]),
                    dict(frames=frames[:-1]), dict(frames=frames[1:]), dict(frames=frames[::2]),
                    dict(frames=frames+[dict(best_effort_timestamp=3072, nb_samples=1024)])):
            with self.assertRaises(RuntimeError):
                job._check_audio({**good, **bad}, 2800)

    def test_no_partial_delivery_on_cancel_or_late_failure(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            work = folder/"work"
            work.mkdir()
            files = [(work/name, folder/name) for name in ("Report.json", "Foley.wav", "Fight.blend", "Fight.mp4")]
            for src, dest in files[:-1]:
                src.write_bytes(b"verified")
            with self.assertRaises(InterruptedError):
                job._deliver(files, lambda: False)
            with self.assertRaises(FileNotFoundError):
                job._deliver(files, lambda: True)
            self.assertTrue(all(src.exists() for src, dest in files[:-1]))
            self.assertFalse(any(dest.exists() for src, dest in files))
            files[-1][1].write_bytes(b"keep")
            with self.assertRaises(FileExistsError):
                job._deliver(files, lambda: True)
            self.assertEqual(files[-1][1].read_bytes(), b"keep")
            self.assertFalse(any(dest.exists() for src, dest in files[:-1]))

    def test_decoded_openh264_fractional_end_with_and_without_sound(self):
        """Use the bundled CAI codec build or an explicit local test installation."""
        bin_dir = ROOT.parent/"ffmpeg"
        ff = Path(os.environ.get("CAI_FFMPEG", bin_dir/"ffmpeg.exe"))
        fp = Path(os.environ.get("CAI_FFPROBE", bin_dir/"ffprobe.exe"))
        if not (ff.is_file() and fp.is_file()):
            self.skipTest("Set CAI_FFMPEG and CAI_FFPROBE to exercise the packaged codecs.")
        run = job._run
        def force_software(args, label, *rest, **opts):
            if label == "NVENC":
                raise RuntimeError("Exercise software fallback.")
            return run(args, label, *rest, **opts)

        flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
        with tempfile.TemporaryDirectory() as tmp, patch.object(job, "emit"), patch.object(job, "_run", force_software):
            for enabled in (False, True):
                work = Path(tmp)/("Foley" if enabled else "Silent")
                (work/"frames").mkdir(parents=True)
                subprocess.run([ff, "-nostdin", "-v", "error", "-f", "lavfi", "-i",
                                "color=c=gray:s=160x96:r=24", "-frames:v", "25", "-threads", "1",
                                work/"frames"/"Fight_%04d.png"], check=True, timeout=15, creationflags=flags)
                sound = None
                if enabled:
                    plan = dict(fps=24, frames=25, beats=[
                        dict(frame=12, actor=0, move="jab", response="block", side="R")])
                    sound = work/"Foley.wav"
                    job._sound(sound, plan, solver.solve(plan), {}, ["", ""], 1., lambda: True)
                path, audit = job._movie(ff, fp, work, work, lambda: True, 24, (160, 96), 25, sound)
                self.assertEqual((audit["encoder"], audit["frames"]), ("libopenh264", 25))
                self.assertAlmostEqual(float(audit["stream"]["duration"]), 25/24, places=5)
                self.assertEqual(audit["stream"]["color_space"], "bt709")
                result = subprocess.run([fp, "-v", "error", "-select_streams", "a",
                                         "-show_entries", "stream=codec_name", "-of", "json", path],
                                        capture_output=True, check=True, timeout=15, creationflags=flags)
                streams = json.loads(result.stdout)["streams"]
                if enabled:
                    self.assertEqual(streams, [{"codec_name": "aac"}])
                    self.assertEqual(audit["audio"]["samples"], 50000)
                    raw = subprocess.run([ff, "-v", "error", "-nostdin", "-i", path, "-map", "0:a:0",
                                          "-f", "s16le", "-"], capture_output=True, check=True, timeout=15,
                                         creationflags=flags).stdout
                    with wave.open(str(sound), "rb") as source:
                        expected = array("h", source.readframes(50000))
                    decoded = array("h", raw[:200000])
                    if sys.byteorder == "big":
                        for item in (expected, decoded):
                            item.byteswap()
                    self.assertEqual(len(decoded), len(expected))
                    # Compare at zero lag. A delayed or blank AAC stream can
                    # have correct duration, timestamps and channel count.
                    dot = sum(a*b for a, b in zip(expected, decoded))
                    norm = (sum(a*a for a in expected)*sum(b*b for b in decoded))**.5
                    self.assertGreater(dot, .97*norm)
                else:
                    self.assertEqual(streams, [])
                    self.assertNotIn("audio", audit)

    def test_cancel_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp:
            sentinel = Path(tmp)/"cancel"
            sentinel.touch()
            last=start(dict(mode="preview",document=document()), tmp, 2)[-1]
            self.assertEqual(last["phase"], "cancelled")
            self.assertFalse((Path(tmp)/"preview.json").exists())
            sentinel.unlink()
            self.assertEqual(start(b"x" * (256*1024+1),tmp,1)[-1]["phase"],"error")
            keep=Path(tmp)/"Fight.mp4"
            keep.write_bytes(b"keep me")
            result = start(dict(mode="render", destination=tmp, document=document()),tmp,1)
            self.assertIn("empty folder",result[-1]["message"])
            self.assertEqual(keep.read_bytes(),b"keep me")

    def test_automatic_framing_separates_dodges_and_shows_support(self):
        # A clean 3D miss can still read as a hit in a foreshortened view.
        for fps in (24,30,60):
            for a in (0,1):
                p = dict(fps=fps, frames=fps, beats=[
                    dict(frame=fps//2, actor=a, move="hook", response="dodge", side="L")])
                src = solver.solve(p)
                cameras = camera.frame_shots(p,src)["cameras"]
                for n in range(fps//2-round(.067*fps),fps//2+round(.10*fps)+1):
                    cam = cameras[n]
                    pair = src["frames"][n]
                    x,y,z = camera.project(cam,pair[a]["hand.L"])
                    u,v,w = camera.project(cam,pair[1-a]["head"])
                    radius = cam["lens"]/camera.SENSOR*(.065/z+.11/w)
                    self.assertGreater(((x-u)**2+((y-v)/camera.ASPECT)**2)**.5-radius,.006)
            doc = dict(fps=fps, frames=2*fps, beats=[
                dict(frame=round(.25*fps), actor=0, move="jab", response="block"),
                dict(frame=round(.78*fps), actor=1, move="hook", response="hit"),
                dict(frame=round(1.21*fps), actor=0, move="cross", response="evade")])
            sol = solver.solve(doc)
            fixed = camera.frame_shots(doc,sol,True)
            stage = camera.frame_shots(doc,sol)
            ev = sol["report"]["contacts"][-1]
            for n in ev["plants"].values():
                lens = stage["cameras"][n]
                for k in ("toe.L","toe.R","heel.L","heel.R"):
                    self.assertGreater(camera.project(lens,sol["frames"][n][1][k])[1],.045)
            for b in doc["beats"]:
                b["shot"] = "close"
            manual = camera.frame_shots(doc,sol)
            self.assertTrue(all(s["kind"] == "close" for s in manual["shots"]))
            self.assertEqual(fixed,camera.frame_shots(doc,sol,True))

    def test_shot_composition(self):
        for kind in ("hands","rush","sword"):
            source=document(kind)
            sol=solver.solve(source["plan"])
            for shot in camera.SHOTS:
                plan=copy.deepcopy(source["plan"])
                for item in plan["beats"]:
                    item["shot"]=shot
                direction=camera.frame_shots(plan,sol)
                self.assertEqual(len(direction["cameras"]),90)
                self.assertEqual([i for s in direction["shots"] for i in range(s["first"],s["end"])],list(range(90)))
                # The facing line is never crossed by an automatic cut. Each
                # point of impact or nearest miss stays inside the safe area.
                for cam in direction["cameras"]:
                    self.assertLess(cam["eye"][1],cam["focus"][1])
                for event in sol["report"]["contacts"]:
                    cam=direction["cameras"][event["frame"]]
                    x,y,z=camera.project(cam,event["actual"])
                    self.assertGreater(min(x,1-x,y,1-y,z),.045)
                    if "launch" in event:
                        for i in range(event["launch"],event["landing"]+1):
                            cam=direction["cameras"][i]
                            for actor in sol["frames"][i]:
                                for key in ("head","toe.L","toe.R"):
                                    x,y,z=camera.project(cam,actor[key])
                                    self.assertGreater(min(x,1-x,y,1-y,z),.045)

    def test_accents_require_verified_contact(self):
        mark=dict(actor=0,frame=15,move="hook",side="R",response="hit")
        event=lambda:solver.solve(dict(fps=30,frames=30,beats=[mark]))["report"]["contacts"][0]
        self.assertTrue(camera.confirmed_impact(event()))
        self.assertFalse(camera.confirmed_impact(event(),12.))
        mark["adjust"]=[-.2,0.,0.]
        self.assertLess(event()["error_mm"],.01)
        self.assertFalse(camera.confirmed_impact(event()))
        del mark["adjust"]
        for response in ("dodge","evade"):
            mark["response"]=response
            self.assertFalse(camera.confirmed_impact(event()))

    def test_lantern_port_keeps_timing_and_camera(self):
        night = document("sword",stage="lantern")
        self.assertEqual(job._safe_doc(night)[1]["stage"],"lantern")
        self.assertEqual(job.compute(night),job.compute(document("sword")))

    def test_diagnostic_poses_identical(self):
        for kind in ("hands","sword","rush"):
            diag=job.compute(document(kind,view="locked",stage="neutral",accents=0))
            film=job.compute(document(kind))
            self.assertEqual(diag["frames"], film["frames"])
            self.assertEqual(diag["report"], film["report"])
            self.assertEqual([film["framing"]["fixed"]]*90,diag["framing"]["cameras"])
            self.assertGreater(diag["framing"]["min_full_margin"],.045)
            self.assertGreater(len(film["framing"]["shots"]),1)


if __name__=="__main__":
    unittest.main()
