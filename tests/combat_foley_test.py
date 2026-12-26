"""Render real, synthetic Fight Studio takes to PCM without an audio device."""
from array import array
from contextlib import closing
from copy import deepcopy
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"/"motion-studio"))
from combat_camera import confirmed_impact
from combat_foley import write_foley
from combat_solver import default_plan, solve


def single(*, fps=30, move="jab", response="block", actor=0, at=None):
    beat = dict(frame=fps//2 if at is None else at, actor=actor, move=move,
                response=response, side="R")
    plan = dict(fps=fps, frames=fps, beats=[beat])
    return plan, solve(plan)


def energy(signal):
    return sum(x*x for x in signal)


def brightness(signal):
    return energy(x-y for x, y in zip(signal[1:], signal))/energy(signal)


class CombatFoleyTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.path = Path(self.folder.name)/"mix"/"test.wav"

    def render(self, plan, solution, **options):
        report = write_foley(self.path, plan, solution, **options)
        json.dumps(report, allow_nan=False)
        with closing(wave.open(str(self.path), "rb")) as wav:
            count = plan["frames"]*(48000//plan["fps"])
            self.assertEqual(wav.getparams()[:4], (2, 2, 48000, count))
            self.assertEqual(wav.getcomptype(), "NONE")
            self.assertEqual((report["samples"], report["sample_rate"], report["channels"]),
                             (count, 48000, 2))
            samples = array("h")
            samples.frombytes(wav.readframes(count))
        if sys.byteorder == "big":
            samples.byteswap()
        self.assertEqual(len(samples), count*2)
        self.assertEqual(list(samples[:2]+samples[-2:]), [0, 0, 0, 0])
        self.assertAlmostEqual(report["peak"], max(map(abs, samples))/32768, places=5)
        self.assertLessEqual(report["peak"], .88)
        self.assertEqual(report["events"], sorted(report["events"], key=lambda e: e["sample"]))
        return report, samples

    def test_onset_at_exact_frame_and_no_early_transient(self):
        for fps in (24, 30, 60):
            with self.subTest(fps=fps):
                p, s = single(fps=fps)
                mark = fps//2
                r, pcm = self.render(p, s)
                events = [e for e in r["events"] if e["kind"] == "block"]
                self.assertEqual([(e["frame"], e["sample"]) for e in events], [(mark, 24000)])
                drift = [0.]*fps
                drift[mark] = 12.
                denied, quiet = self.render(p, s, drift=drift)
                self.assertEqual((denied["impacts"], denied["suppressed"]), (0, [mark]))
                self.assertEqual(pcm[:48000], quiet[:48000])
                one_frame = 2*(48000//fps)
                delta = [a-b for a, b in zip(pcm[48000:48000+one_frame], quiet[48000:])]
                self.assertGreater(max(map(abs, delta[:96])), 500)
                self.assertGreater(max(map(abs, delta)), 10000)

    def test_motion_does_not_trigger_impacts_on_misses(self):
        for response in ("dodge", "evade"):
            p, s = single(response=response)
            r, pcm = self.render(p, s)
            self.assertEqual(r["impacts"], 0)
            self.assertEqual(r["suppressed"], [])
            self.assertTrue(any(e["kind"] == "air" for e in r["events"]))
            self.assertFalse(any(e["kind"] in ("metal", "body", "block") for e in r["events"]))
            self.assertLess(r["peak"], .32)
            self.assertTrue(any(pcm))

    def test_no_glint_means_no_transient(self):
        p, s = single(move="cross", response="hit")
        event = s["report"]["contacts"][0]
        self.assertTrue(confirmed_impact(event))
        audible, hit = self.render(p, s)
        self.assertEqual(audible["impacts"], 1)
        baseline = None
        for field, value in (("hit_body_gap_mm", .1), ("error_mm", 12.),
                             ("error_mm", None), ("error_mm", -1.), ("error_mm", float("nan")),
                             ("drift", -1.), ("drift", float("inf")), ("drift", 12.)):
            drift = [0.]*p["frames"]
            case = deepcopy(s)
            if field == "drift":
                drift[15] = value
            else:
                case["report"]["contacts"][0][field] = value
            denied, silent = self.render(p, case, drift=drift)
            self.assertEqual((denied["impacts"], denied["suppressed"]), (0, [15]))
            self.assertNotEqual(silent, hit)
            if baseline is None:
                baseline = silent
            self.assertEqual(silent, baseline)

    def test_air_direction_uses_solved_motion_and_still_pose_is_silent(self):
        for actor in (0, 1):
            p, s = single(actor=actor, response="dodge")
            report, pcm = self.render(p, s)
            air = next(e for e in report["events"] if e["kind"] == "air")
            direction = 1 if actor == 0 else -1
            self.assertGreater((air["end_pan"]-air["pan"])*direction, .18)
            self.assertGreater(air["speed_mps"], 2.)
            self.assertLess(air["sample"], 24000)
            self.assertNotEqual(pcm[::2], pcm[1::2])
            s["frames"] = [s["frames"][0]]*p["frames"]
            silent, pcm = self.render(p, s)
            self.assertEqual(silent["events"], [])
            self.assertFalse(any(pcm))

    def test_confirmed_block_hit_and_steel_have_distinct_spectra(self):
        scores = {}
        for move, response, kind in (("cross", "hit", "body"), ("jab", "block", "block"),
                                     ("slash", "block", "metal")):
            report, pcm = self.render(*single(move=move, response=response))
            self.assertEqual(report["impacts"], 1)
            self.assertIn(kind, [e["kind"] for e in report["events"]])
            scores[kind] = brightness(pcm[48000:52800:2])
        self.assertGreater(scores["block"], 1.35*scores["body"])
        self.assertGreater(scores["metal"], 1.15*scores["block"])

    def test_airborne_and_plants_require_real_support(self):
        p = default_plan("rush")
        s = solve(p)
        launch = s["report"]["contacts"][0]
        report, _ = self.render(p, s)
        marks = {e["kind"]: e["frame"] for e in report["events"]}
        self.assertEqual((marks["launch"], marks["landing"]), (launch["launch"], launch["landing"]))
        self.assertIn("scuff", marks)
        for e in report["events"]:
            if e["kind"] != "scuff":
                continue
            self.assertTrue(all(abs(e["frame"]-b["frame"])/p["fps"] > .13 for b in p["beats"]))
            body = s["frames"][e["frame"]][e["actor"]]
            self.assertLessEqual(min(body[j+"."+e["side"]][2] for j in ("toe", "heel")), .035)
        # Raising every sole at a claimed landing removes its ground cue.
        body = s["frames"][launch["landing"]][launch["actor"]]
        for joint in ("toe.R", "toe.L", "heel.R", "heel.L"):
            body[joint][2] += .25
        drift = [0.]*p["frames"]
        drift[launch["launch"]] = 13.
        report, _ = self.render(p, s, drift=drift)
        self.assertFalse(any(e["kind"] in ("launch", "landing") for e in report["events"]))

    def test_first_last_frames_fades_gain_and_repeatability(self):
        for at in (0, 29):
            p, s = single(at=at)
            prior = deepcopy((p, s))
            report, pcm = self.render(p, s)
            self.assertEqual(report["impacts"], 1)
            self.assertGreater(report["rms"], .01)
            self.assertEqual(self.render(p, s), (report, pcm))
            louder, _ = self.render(p, s, level=2.)
            self.assertGreater(louder["rms"], report["rms"])
            mute, zero = self.render(p, s, level=0.)
            self.assertEqual((mute["events"], mute["impacts"], mute["peak"]), ([], 0, 0))
            self.assertFalse(any(zero))
            self.assertEqual((p, s), prior)

    def test_dense_maximum_power_leaves_encoder_headroom(self):
        p = dict(fps=30, frames=60, beats=[
            dict(frame=n, actor=i % 2, move="jab" if i % 2 else "cross", side="R",
                 response="block", power=1.5)
            for i, n in enumerate(range(0, 60, 5))])
        report, pcm = self.render(p, solve(p), level=2.)
        self.assertEqual(report["impacts"], 12)
        self.assertGreater(report["rms"], .045)
        self.assertLess(report["peak"], .82)
        self.assertTrue(any(pcm))

    def test_cancellation_checks_layers_and_the_last_handoff(self):
        p, s = single()
        self.path.parent.mkdir(parents=True)
        self.path.write_bytes(b"earlier file")
        calls = 0

        def cancelled():
            nonlocal calls
            calls += 1
            return calls >= 3

        with self.assertRaises(InterruptedError):
            write_foley(self.path, p, s, cancelled=cancelled)
        self.assertEqual(calls, 3)
        with self.assertRaises(InterruptedError):
            write_foley(self.path, p, s, level=0.,
                        cancelled=lambda: len(list(self.path.parent.iterdir())) > 1)
        self.assertEqual(self.path.read_bytes(), b"earlier file")
        self.assertEqual(list(self.path.parent.iterdir()), [self.path])

    def test_invalid_input_and_failed_publish_preserve_the_previous_file(self):
        p, s = single()
        self.path.parent.mkdir(parents=True)
        self.path.write_bytes(b"previous export")
        for options in (dict(level=-1.), dict(level=2.2), dict(level=float("nan")), dict(drift=[0.])):
            with self.assertRaises(ValueError):
                write_foley(self.path, p, s, **options)
        stale = deepcopy(p)
        stale["beats"][0]["move"] = "hook"
        with self.assertRaises(ValueError):
            write_foley(self.path, stale, s)
        with patch("combat_foley.os.replace", side_effect=PermissionError("busy")):
            with self.assertRaises(PermissionError):
                write_foley(self.path, p, s)
        self.assertEqual(self.path.read_bytes(), b"previous export")
        self.assertEqual(list(self.path.parent.iterdir()), [self.path])


if __name__ == "__main__":
    unittest.main()
