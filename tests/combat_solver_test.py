"""Headless contract and geometric regressions for the two-actor solver."""
import copy
from itertools import product
import json
from math import dist
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "motion-studio"))

import combat_solver as c


def plan_at(style, fps):
    plan = c.default_plan(style)
    plan.update(fps=fps, frames=3*fps)
    for beat in plan["beats"]:
        beat["frame"] = round(beat["frame"]*fps/30)
    return plan


def single(**fields):
    beat = dict(frame=15, actor=0, move="jab", response="block")
    beat.update(fields)
    return dict(fps=30, frames=30, beats=[beat])


class CombatTests(unittest.TestCase):
    def assert_geometry(self, frames, armed):
        # Measure the actual numbers passed to Blender without consulting QA.
        for pair in frames:
            self.assertEqual(len(pair), 2)
            for actor in pair:
                self.assertEqual(24 + 2*armed, len(actor))
                self.assertTrue(all(len(v) == 3 for v in actor.values()))
                self.assertAlmostEqual(.20, dist(actor["hip.L"], actor["hip.R"]), places=6)
                self.assertAlmostEqual(.374, dist(actor["shoulder.L"], actor["shoulder.R"]), places=6)
                for side in (".L", ".R"):
                    for left, right, length in (("hip", "knee", .426), ("knee", "ankle", .418),
                                                ("shoulder", "elbow", .306), ("elbow", "wrist", .263),
                                                ("wrist", "hand", .081), ("heel", "toe", .215)):
                        self.assertAlmostEqual(length, dist(actor[left+side], actor[right+side]), places=6)
                height = min(actor[key][2] for key in ("heel.L", "toe.L", "heel.R", "toe.R"))
                self.assertAlmostEqual(.034, height, places=6)
                if armed:
                    self.assertAlmostEqual(.82, dist(actor["grip"], actor["tip"]), places=6)

    def test_synchronized_demos(self):
        for style, fps in product(("hands", "sword"), (24, 30, 60)):
            with self.subTest(style=style, fps=fps):
                p = plan_at(style, fps)
                out = c.solve(p)
                frames, report = out["frames"], out["report"]
                self.assertEqual(3*fps, len(frames))
                self.assertEqual([], report["warnings"])
                self.assert_geometry(frames, style == "sword")
                self.assertEqual([x["frame"] for x in p["beats"]],
                                 [x["frame"] for x in report["contacts"]])
                for event in report["contacts"]:
                    n = event["frame"]
                    pair = frames[n]
                    for a, pose in enumerate(pair):
                        for side, key in product("LR", ("heel.", "toe.")):
                            if a == event["actor"] and event["move"] == "kick" and side == event["side"]:
                                continue
                            for j in range(n-max(1, fps//30), n+max(1, fps//30)+1):
                                self.assertLess(dist(frames[j][a][key+side], pose[key+side]), 1.e-6)
                    if event["response"] == "dodge":
                        self.assertIsNone(event["error_mm"])
                        self.assertGreater(event["clearance_mm"], 20.)
                    else:
                        self.assertLess(dist(event["target"], event["actual"]), 1.e-6)
                        if event["response"] == "block":
                            self.assertLess(dist(event["guard"], event["actual"]), 1.e-6)
                self.assertLess(report["peak_elbow_speed_mps"], 14.)

    def test_attack_hits_guard_at_authored_frame_and_releases(self):
        f = c.solve(c.default_plan())["frames"]
        def gap(frame, a, left, right):
            return dist(f[frame][a][left], f[frame][1-a][right])
        for index, actor, left, right, expected in (
                (11, 0, "hand.L", "hand.R", .116),
                (27, 1, "hand.L", "hand.R", .116),
                (53, 0, "toe.R", "hand.L", .077)):
            self.assertAlmostEqual(expected, gap(index, actor, left, right), places=6)
            for delta in (-1, 1):
                self.assertGreater(gap(index+delta, actor, left, right), expected+.01)
        self.assertGreater(dist(f[0][0]["ankle.L"], f[-1][0]["ankle.L"]), .12)
        self.assertGreater(dist(f[0][1]["pelvis"], f[-1][1]["pelvis"]), .17)
        self.assertGreater(f[53][0]["toe.R"][2], .90)

    def test_blade_crossings_and_pommel_clearance(self):
        frames = c.solve(c.default_plan("sword"))["frames"]
        crossings = []
        for index, pair in enumerate(frames):
            for body in pair:
                hand = body["hand.R"]
                self.assertEqual(hand, body["grip"])
                wrist, elbow = body["wrist.R"], body["elbow.R"]
                line = c.unit(c.sub(body["tip"], hand))
                palm = c.unit(c.sub(hand, wrist))
                lower = c.unit(c.sub(wrist, elbow))
                self.assertTrue(-.31 <= c.dot(line, palm) <= .574)
                self.assertTrue(-.50 <= c.dot(line, lower) <= .82)
                self.assertGreater(c.dot(palm, lower), .71)
            p, q = pair
            a, b = c.nearest_pair(p["grip"], p["tip"], q["grip"], q["tip"])
            if dist(a, b) < 1.e-5:
                crossings.append(index)
                for body in pair:
                    self.assertGreater(dist(a, body["grip"]), .18)
                    self.assertGreater(dist(a, body["tip"]), .04)
        self.assertEqual([12, 44, 59], crossings)

    def test_both_actors_and_both_sides(self):
        for actor, side, move, response, strength in product(
                (0, 1), "LR", ("jab", "cross", "hook", "kick", "slash"),
                ("dodge", "block", "hit"), (.5, 1., 1.5)):
            p = single(actor=actor, side=side, move=move, response=response, power=strength)
            with self.subTest(beat=p["beats"][0]):
                out = c.solve(p)
                report = out["report"]
                self.assertEqual([], report["warnings"])
                self.assertLess(report["max_contact_error_mm"], .01)
                self.assertLess(report["max_plant_drift_mm"], .01)
                self.assertLess(report["support_gap_mm"], .01)
                self.assertLess(report["max_stretch_mm"], .01)

    def test_mixed_beats_preserve_weapon_hand_and_json(self):
        p = c.default_plan()
        for b in p["beats"]:
            if b["frame"] in (11, 37, 75):
                b["move"] = "slash"
                b["side"] = "L" if b["actor"] == 0 else "R"
        p["beats"].reverse()
        before = copy.deepcopy(p)
        out = c.solve(p)
        self.assertEqual(before, p)
        self.assertEqual([], out["report"]["warnings"])
        self.assertEqual(out, c.solve(json.loads(json.dumps(p))))
        self.assertEqual(out, json.loads(json.dumps(out, allow_nan=False)))
        self.assert_geometry(out["frames"], True)
        for a, b in out["frames"]:
            self.assertEqual(a["grip"], a["hand.L"])
            self.assertEqual(b["grip"], b["hand.R"])

    def test_offsets_and_stance_are_editable(self):
        def frame(p, n=15):
            return c.solve(p)["frames"][n][0]
        base = frame(single())
        self.assertGreater(dist(base["ankle.L"], frame(single(stance=1.2))["ankle.L"]), .04)
        self.assertGreater(dist(base["pelvis"], frame(single(pressure=1.))["pelvis"]), .11)
        self.assertGreater(dist(frame(single(), 11)["elbow.R"], frame(single(windup=.75), 11)["elbow.R"]), .01)
        p = single(adjust=[.005, .01, -.013])
        self.assertLess(dist(c.sub(frame(p)["hand.R"], base["hand.R"]), (.005, .01, -.013)), 1.e-6)
        p = single(adjust=[.4, .2, .3])
        out = c.solve(p)
        self.assertGreater(out["report"]["max_contact_error_mm"], 100.)
        self.assertTrue(out["report"]["warnings"])
        self.assert_geometry(out["frames"], False)

    def test_rapid_edits_are_flagged_without_retiming(self):
        p = single(frame=8, move="kick", response="dodge")
        p["beats"].append(dict(actor=1, frame=13, move="hook", response="hit"))
        out = c.solve(p)
        r = out["report"]
        self.assertTrue(r["fast_intervals"])
        self.assertTrue(r["warnings"])
        for interval in r["fast_intervals"]:
            self.assertLess(interval["start"], interval["frame"])
            self.assertLessEqual(interval["frame"], interval["end"])
            self.assertGreater(interval["speed_mps"], 6.5)
        self.assertEqual([8, 13], [beat["frame"] for beat in r["contacts"]])
        self.assert_geometry(out["frames"], False)

    def test_contact_at_first_or_last_frame_and_consecutive_kicks(self):
        for side in ("L", "R"):
            p = single(frame=0, move="kick")
            p["beats"].extend((dict(frame=n, actor=0, move="kick", side=side, response="hit")
                               for n in (12, 29)))
            out = c.solve(p)
            self.assertEqual([0, 12, 29], [e["frame"] for e in out["report"]["contacts"]])
            self.assert_geometry(out["frames"], False)

    def test_bad_input_rejected(self):
        for invalid in (None, True, [], {}, dict(fps=24, frames=24, beats=[]),
                        dict(fps=30, frames=30, beats=[1]), dict(single(), fps=25),
                        dict(single(), frames=901), dict(single(), frames=29)):
            with self.assertRaises(ValueError):
                c.solve(invalid)
        for bad in (dict(frame=-1), dict(frame=30), dict(frame=4.), dict(actor=False), dict(actor=2),
                    dict(side="left"), dict(move="blaster"), dict(response="duck"),
                    dict(power=False), dict(power=1.51), dict(power=float("nan")), dict(power=float("inf")),
                    dict(adjust="001"), dict(adjust=[1]), dict(adjust=[0., 0., .401]), dict(pressure=-2.),
                    dict(windup=.5), dict(stance=2.)):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                c.solve(single(**bad))
        p = single(move="slash", frame=5)
        p["beats"].append(dict(p["beats"][0], side="L", frame=20))
        with self.assertRaises(ValueError):
            c.solve(p)
        p["beats"][1].update(side="R", frame=9)
        with self.assertRaises(ValueError):
            c.solve(p)
        with self.assertRaises(ValueError):
            c.default_plan("unknown")


if __name__ == "__main__":
    unittest.main()
