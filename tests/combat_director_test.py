"""Regression checks for prompted and guided fight plans."""
from copy import deepcopy
from itertools import product
from math import dist
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"/"motion-studio"))

import combat_director as director
import combat_solver as solver


def action(actor, move, response, side="auto", shot="auto", energy="normal"):
    return dict(actor=actor, move=move, response=response, side=side, shot=shot, energy=energy)


def recipe(style="mixed", pace="rapid", seed=1, outline=None, links=True):
    return dict(style=style, pace=pace, variation=seed, links=links, outline=outline or [])


class DirectorSafety(unittest.TestCase):
    def test_defending_only_blade_uses_solver_default(self):
        for lead, reply in (("A", "B"), ("B", "A")):
            r = recipe(outline=[action(lead, "slash", "block"), action(reply, "jab", "hit")],
                       links=False)
            for side in ("auto", "L"):
                r["outline"][1]["side"] = side
                p, s = director.direct(r, 30, 60)
                defender = p["beats"][1]["actor"]
                self.assertEqual("R", solver.parse(p)[3][defender])
                self.assertEqual("L", p["beats"][1]["side"])
                self.assertEqual(2, len(s["keys"]))
            r["outline"][1]["side"] = "R"
            with self.assertRaisesRegex(ValueError, "sword hand"):
                director.direct(r, 30, 60)

    def test_generated_non_blade_attacks_and_blocks_use_free_hands(self):
        armed, blocked, punches = 0, 0, 0
        for fps, seconds, seed in product((24, 30, 60), (1, 3, 5, 10), range(1, 21)):
            p, _ = director.direct(recipe(seed=seed), fps, fps*seconds)
            weapons = solver.parse(p)[3]
            if not weapons:
                continue
            armed += 1
            for b in p["beats"]:
                if b["move"] in ("jab", "cross", "hook"):
                    punches += 1
                    self.assertNotEqual(weapons[b["actor"]], b["side"])
                if b["move"] != "slash" and b["response"] == "block":
                    blocked += 1
                    self.assertEqual(weapons[1-b["actor"]], b["side"])
        self.assertGreater(min(armed, blocked, punches), 50)

    def test_prompted_beats_survive_linking_and_reference_edits(self):
        outlines = (
            [action("B","hook","evade","R"), action("A","kick","hit","L","wide","heavy")],
            [action("A","slash","block","L"), action("B","slash","evade","R","high"),
             action("A","slash","hit","L","close")],
            [action("A","slash","block"), action("B","cross","hit","L"),
             action("A","hook","evade"), action("B","kick","dodge","auto","follow")])
        rhythm = {"bursts": [{"frame": j, "strength": .8} for j in (14, 26, 41, 68, 79)],
                  "cuts": [35], "dark": [[54,56]], "holds": [[5,8]], "transitions": []}
        for style, index in (("unarmed",0),("blades",1),("mixed",2),("mixed",0)):
            r = recipe(style=style, seed=14, outline=outlines[index])
            before = deepcopy(r)
            p, result = director.propose(r, 30, 90, rhythm)
            self.assertEqual(before, r)
            self.assertEqual(len(outlines[index]), len(result["keys"]))
            if index == 0:
                self.assertFalse(solver.parse(p)[3])
            for item, mark in zip(outlines[index], result["keys"]):
                b = next(b for b in p["beats"] if b["frame"] == mark)
                self.assertEqual(item["actor"], "AB"[b["actor"]])
                for field in ("move","response","shot","side"):
                    if item[field] != "auto":
                        self.assertEqual(item[field], b[field])
                self.assertEqual(director.ENERGY[item["energy"]], b["power"])

    def test_avoid_cut_only_and_blackout_without_discarding_required_keys(self):
        r = recipe(outline=[action("A","jab","block")], links=False)
        p, _ = director.direct(r, 30, 60)
        ideal = p["beats"][0]["frame"]
        for data in (dict(cuts=[ideal]), dict(dark=[[ideal-1,ideal+2]]),
                     dict(holds=[[ideal-3,ideal+2]]), dict(transitions=[[ideal-1,ideal+2]])):
            p, summary = director.direct(r, 30, 60, data)
            self.assertNotEqual(ideal, p["beats"][0]["frame"])
            self.assertEqual(1, len(summary["keys"]))
            self.assertEqual([], summary["matched"])
        _, summary = director.direct(r, 30, 60, {"dark":[[0,59]]})
        self.assertTrue(summary["warnings"])
        self.assertEqual(1, len(summary["keys"]))

    def test_dodge_sweep_review_and_plant_spacing(self):
        # The original kick now clears both the mark and the follow-through.
        # A deeper manual extension clears the mark yet clips the next frame.
        p = {"fps":30, "frames":60, "beats":[dict(frame=12, actor=0, move="kick",
             response="dodge", side="L"), dict(frame=26, actor=1, move="slash",
             response="block", side="R")]}
        d = solver.solve(p)

        def gap(plan, take, frame):
            beat = solver.parse(plan)[2][0]
            return solver.guard_gap(*take["frames"][frame], beat)

        self.assertGreater(min(gap(p, d, i) for i in range(9, 16)), .02)
        self.assertFalse(d["report"]["warnings"])
        p["beats"][0]["adjust"] = [.12, 0., .02]
        edited = solver.solve(p)
        self.assertGreater(gap(p, edited, 12), .02)
        self.assertLess(gap(p, edited, 13), -.02)
        self.assertTrue(any("Frame 13" in w and "guard" in w for w in edited["report"]["warnings"]))
        for fps in (24, 30, 60):
            out, s = director.propose(recipe(seed=5), fps, 3*fps)
            result = solver.solve(out)
            self.assertLess(result["report"]["max_plant_drift_mm"], .01)
            self.assertLess(result["report"]["support_gap_mm"], .01)
            self.assertLess(result["report"]["max_contact_error_mm"], .01)
            self.assertEqual(len(out["beats"]), s["linked"])
            self.assertFalse(any("guard" in w for w in s["warnings"]))

    def test_seeded_contact_times_and_recovery_speed(self):
        # A fast punch or counter used to throw the elbow through a large
        # part of its arc in a single picture. Check the direct take, before
        # any automatic retry can hide that failure with a different seed.
        for style, seed in (("unarmed", 17), ("unarmed", 34), ("mixed", 33), ("mixed", 108)):
            with self.subTest(style=style, seed=seed):
                r = recipe(style=style, seed=seed)
                plan, _ = director.direct(r, 60, 180)
                self.assertEqual(plan, director.direct(r, 60, 180)[0])
                result = solver.solve(plan)
                report = result["report"]
                samples = result["frames"]
                peak = max(dist(f[actor][joint], g[actor][joint])*60
                           for f, g in zip(samples, samples[1:])
                           for actor in (0, 1) for joint in ("elbow.L", "elbow.R"))
                self.assertAlmostEqual(peak, report["peak_elbow_speed_mps"], places=3)
                self.assertLess(peak, 14.)
                self.assertFalse(report["warnings"])
                self.assertFalse(report["grip_exceptions"])
                self.assertFalse(report["fast_intervals"])
                self.assertLess(report["max_contact_error_mm"], .01)
                self.assertLess(report["max_plant_drift_mm"], .01)
                self.assertEqual([(b["actor"], b["move"], b["frame"]) for b in plan["beats"]],
                                 [(e["actor"], e["move"], e["frame"]) for e in report["contacts"]])


if __name__ == "__main__":
    unittest.main()
