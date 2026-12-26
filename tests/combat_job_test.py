"""Exercise the resource worker with only Python and original movement data."""
import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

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
