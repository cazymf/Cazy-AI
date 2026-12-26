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

    def test_parry_release_can_reach_the_next_windup_without_bending_the_grip(self):
        # The low parry recovery runs into the opposite fighter's backswing.
        # Before the correction the blade lined up with a nearly straight
        # forearm at frame 59 (30 fps) and frame 119 (60 fps).
        for fps, first, second in ((24, 45, 54), (30, 56, 67), (60, 113, 135)):
            with self.subTest(fps=fps):
                beats = [dict(frame=first, actor=1, side="R", move="slash", response="block",
                              power=.85, windup=.88, pressure=.20, stance=.97),
                         dict(frame=second, actor=0, side="R", move="slash", response="block",
                              power=.78, windup=.9, pressure=.14, stance=1.04)]
                solved = c.solve(dict(fps=fps, frames=fps*3, beats=beats))
                report = solved["report"]
                self.assertEqual(report["grip_exceptions"], [])
                self.assertEqual([e["frame"] for e in report["contacts"]], [first, second])
                self.assertLess(report["max_contact_error_mm"], .01)
                self.assert_geometry(solved["frames"], True)
                for frame, pair in enumerate(solved["frames"]):
                    for pose in pair:
                        shaft = c.unit(c.sub(pose["tip"], pose["grip"]))
                        lower = c.unit(c.sub(pose["wrist.R"], pose["elbow.R"]))
                        self.assertTrue(-.50 <= c.dot(shaft, lower) <= .82, frame)

    def test_folded_sword_clears_guard_and_face_between_contacts(self):
        # A parry into a side step and a bare-hand counter. The shaft behind
        # the glove used to enter the eye even though the tip was clear.
        for fps, actor in ((24, 0), (30, 1), (60, 1)):
            side, reverse = "LR"[actor], "RL"[actor]
            rows = ((38, actor, side, "slash", "block", 1., 1.09, .20),
                    (64, actor, side, "kick", "evade", .84, 1.1, .22),
                    (100, 1-actor, reverse, "slash", "block", .97, 1.06, .23),
                    (134, 1-actor, side, "hook", "block", .84, 1.09, .1))
            beats = [dict(frame=round(n*fps/60), actor=a, side=s, move=m, response=r,
                          power=p, windup=w, pressure=t) for n, a, s, m, r, p, w, t in rows]
            with self.subTest(fps=fps, first_actor=actor):
                solved = c.solve(dict(fps=fps, frames=round(156*fps/60), beats=beats))
                report = solved["report"]
                self.assertEqual(report["warnings"], [])
                self.assertLess(report["max_contact_error_mm"], .01)
                self.assertLess(report["max_plant_drift_mm"], .01)
                self.assertGreater(report["contacts"][1]["path_clearance_mm"], 15.)
                self.assertEqual([e["frame"] for e in report["contacts"]], [r["frame"] for r in beats])
                previous = {}
                for pair in solved["frames"]:
                    for key, pose in zip("LR", pair):
                        grip, wrist = pose["grip"], pose["wrist."+key]
                        self.assertEqual(grip, pose["hand."+key])
                        line = c.unit(c.sub(pose["tip"], grip))
                        pommel = c.sub(grip, c.mul(line, .104))
                        self.assertGreater(dist(*c.nearest_pair(pommel, grip, pose["neck"], pose["head"])), .122)
                        self.assertGreater(dist(*c.nearest_pair(pommel, grip, pose["shoulder."+key],
                                                              pose["elbow."+key])), .090)
                        # Test the local grip plane too. A smooth blade axis
                        # alone cannot detect an abrupt roll of the wrist.
                        normal = c.unit(c.cross(line, c.sub(grip, wrist)))
                        if fps == 60 and key in previous:
                            self.assertGreater(c.dot(normal, previous[key]), .71)
                        previous[key] = normal


    def test_low_guard_on_kicks_waits_for_parry_release(self):
        rows = ((62, 1, "L", "slash", "block", 1.07, .98, .06, .95),
                (74, 0, "L", "kick", "hit", 1.37, 1.04, .07, .97),
                (87, 0, "R", "slash", "block", 1.03, 1.02, .22, 1.06),
                (99, 1, "R", "kick", "hit", 1.35, 1.11, .15, .97))
        beats = [dict(frame=n, actor=a, side=s, move=m, response=r, power=p,
                      windup=w, pressure=t, stance=h) for n, a, s, m, r, p, w, t, h in rows]
        solved = c.solve(dict(fps=30, frames=114, beats=beats))
        self.assertEqual(solved["report"]["warnings"], [])
        self.assertLess(solved["report"]["max_contact_error_mm"], .01)
        for n in (74, 99):
            for pose in solved["frames"][n]:
                # The stowed blade should read below the forearm in profile
                # while still clearing the stage.
                self.assertGreater(pose["grip"][2]-pose["tip"][2], .44)
                self.assertGreater(pose["tip"][2], .10)
        # A premature drop into the low guard gave a second false crossing.
        a, b = solved["frames"][94]
        p, q = c.nearest_pair(a["grip"], a["tip"], b["grip"], b["tip"])
        self.assertGreater(dist(p, q), .025)

    def test_heavy_slash_lifts_out_of_the_kick_without_an_elbow_snap(self):
        beats = [dict(frame=149, actor=1, move="slash", response="evade", side="R",
                      power=.96, windup=.85, pressure=.24, stance=.96),
                 dict(frame=174, actor=0, move="kick", response="hit", side="L",
                      power=1.35, windup=1., pressure=.19, stance=.97),
                 dict(frame=204, actor=0, move="slash", response="hit", side="L",
                      power=1.35, windup=.99, pressure=.04, stance=1.04)]
        solved = c.solve(dict(fps=60, frames=228, beats=beats))
        self.assertEqual(solved["report"]["warnings"], [])
        self.assertEqual([e["frame"] for e in solved["report"]["contacts"]], [149, 174, 204])
        self.assertLess(solved["report"]["max_contact_error_mm"], .01)
        # Keep the 14 m/s review threshold independently of the report.
        # The prematurely lowered blade spiked to 16.34 m/s at frame 185.
        path = [pair[0]["elbow.L"] for pair in solved["frames"][174:]]
        self.assertLess(max(dist(a, b)*60 for a, b in zip(path, path[1:])), 14.)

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

    def test_near_guard_stays_clear_of_ribs_and_incoming_strike(self):
        # An inward wrist offset can clear the boot but drive the defender's
        # own forearm through the ribs. Probe the actual posed segments.
        for actor, move, armed in product((0, 1), ("jab", "kick"), (False, True)):
            plan = single(frame=12, actor=actor, move=move, side="L", response="dodge")
            if armed:
                plan.update(frames=60)
                plan["beats"].append(dict(frame=26, actor=1-actor, move="slash",
                                          response="block", side="R"))
            with self.subTest(actor=actor, move=move, armed=armed):
                beat = c.parse(plan)[2][0]
                frames = c.solve(plan)["frames"]
                for pair in frames[9:16]:
                    body = pair[1-actor]
                    self.assertGreater(c.guard_gap(pair[actor], body, beat), .01)
                    a, b = c.nearest_pair(body["elbow.R"], body["wrist.R"],
                                          body["pelvis"], body["neck"])
                    self.assertGreater(dist(a, b), .175)
                    self.assertGreater(dist(body["hand.R"], body["head"]), .165)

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

    def assert_flight(self, out, fps):
        frames = out["frames"]
        for ev in out["report"]["contacts"]:
            if ev["move"] != "air_kick":
                continue
            actor, first, last = ev["actor"], ev["launch"], ev["landing"]
            self.assertLess(ev["approach"], first)
            self.assertLess(first, ev["frame"])
            self.assertLess(ev["frame"], last)
            self.assertLess(last, ev["recovery"])
            self.assertGreater(ev["boot_clearance_mm"], 420.)
            self.assertGreater(ev["min_flight_clearance_mm"], 1.)
            self.assertLess(ev["mass_arc_error_mm"], .01)
            self.assertLess(ev["pivot_drift_mm"], .01)
            tag = "toe."+ev["support_side"]
            poses = [pair[actor] for pair in frames]
            self.assertLess(dist(poses[first-1][tag], poses[first][tag]), 1.e-6)
            self.assertLess(dist(poses[last+1][tag], poses[last][tag]), 1.e-6)
            self.assertAlmostEqual(.034, poses[first][tag][2], places=6)
            self.assertAlmostEqual(.034, poses[last][tag][2], places=6)
            centers = [c.mass_center(body) for body in poses]
            for k in range(first+1, last):
                acc = [(centers[k+1][j]+centers[k-1][j]-2.*centers[k][j])*fps**2 for j in range(3)]
                self.assertLess(dist(acc, (0., 0., -9.81)), .003)
                for key in ("toe.L", "toe.R", "heel.L", "heel.R"):
                    self.assertGreater(poses[k][key][2], .034)
        self.assertLess(out["report"]["support_gap_mm"], .01)
        self.assertLess(out["report"]["ground_penetration_mm"], .01)
        self.assertLess(out["report"]["max_stretch_mm"], .01)

    def test_run_and_kick_clear_floor_before_transferring_weight(self):
        # Opposite-leg approach followed by a same-side recovery. A toe used
        # to travel more than 80 mm between adjacent near-floor samples.
        for fps, actor in ((24, 0), (30, 1), (60, 1)):
            side, other = "RL"[actor], "LR"[actor]
            middle = fps*3//2
            lead, tail = c.air_margins(fps)
            beats = [dict(frame=n, actor=actor, side=s, move=m, response="block") for n, m, s in
                     ((middle-lead, "kick", other), (middle, "air_kick", side), (middle+tail, "kick", side))]
            with self.subTest(fps=fps, actor=actor):
                out = c.solve(dict(fps=fps, frames=3*fps, beats=beats))
                report = out["report"]
                self.assertLess(report["max_contact_error_mm"], .01)
                self.assertLess(report["support_gap_mm"], .01)
                self.assertLess(report["ground_penetration_mm"], .01)
                air = report["contacts"][1]
                self.assertLess(air["mass_arc_error_mm"], 1.)
                self.assertGreater(air["min_flight_clearance_mm"], 1.)
                for prev, pair in zip(out["frames"], out["frames"][1:]):
                    for k in ("toe.L", "toe.R", "heel.L", "heel.R"):
                        a, b = prev[actor][k], pair[actor][k]
                        if max(a[2], b[2]) < c.SHOE+.001:
                            self.assertLess(dist(a[:2], b[:2]), .002)


    def test_rush_transfer_and_trajectory(self):
        for fps in (24, 30, 60):
            p = plan_at("rush", fps)
            out = c.solve(p)
            self.assertEqual([], out["report"]["warnings"])
            self.assert_flight(out, fps)
            ev = out["report"]["contacts"][0]
            if fps == 30:
                self.assertEqual([2, 19, 26, 33, 44], [ev[tag] for tag in (
                    "approach", "launch", "frame", "landing", "recovery")])
                trajectory = [pair[0]["pelvis"] for pair in out["frames"]]
                self.assertGreater(trajectory[26][0]-trajectory[2][0], 1.2)
                self.assertGreater(trajectory[26][2]-trajectory[36][2], .33)
                self.assertLess(dist(out["frames"][26][0]["toe.R"], out["frames"][26][1]["hand.L"]), .078)
            self.assertEqual(out, c.solve(json.loads(json.dumps(p, allow_nan=False))))

    def test_air_kick_actors_and_edits(self):
        for actor, side, response in product((0, 1), "LR", ("block", "hit", "dodge")):
            p = plan_at("rush", 30)
            p["beats"] = [dict(actor=actor, side=side, move="air_kick", frame=30, response=response)]
            out = c.solve(p)
            with self.subTest(actor=actor, side=side, response=response):
                self.assertEqual([], out["report"]["warnings"])
                self.assert_flight(out, 30)
        p = c.default_plan("rush")
        p["beats"][0].update(adjust=[.02, .015, -.006], power=1.15, pressure=.25)
        p["beats"][-1].update(move="slash")
        out = c.solve(p)
        self.assert_flight(out, 30)
        self.assertLess(out["report"]["contacts"][0]["error_mm"], .01)
        self.assertAlmostEqual(.82, dist(out["frames"][26][0]["tip"], out["frames"][26][0]["grip"]), places=6)
        p["beats"][0]["adjust"] = [.4, .4, .4]
        out = c.solve(p)
        self.assertGreater(out["report"]["contacts"][0]["error_mm"], 150.)
        self.assertTrue(out["report"]["warnings"])
        self.assertLess(out["report"]["max_stretch_mm"], .01)

    def test_air_kick_spacing_and_support_handoffs(self):
        for fps in (24, 30, 60):
            lead, tail = (4*fps+4)//5, (3*fps+4)//5
            b = dict(actor=0, side="R", frame=lead, move="air_kick", response="block")
            p = dict(fps=fps, frames=lead+tail+1, beats=[b])
            self.assert_flight(c.solve(p), fps)
            for bad in (dict(p, frames=p["frames"]-1), dict(p, beats=[dict(b, frame=lead-1)])):
                with self.assertRaises(ValueError):
                    c.solve(bad)
            p["frames"] = 2*(lead+tail)+1
            p["beats"].append(dict(b, actor=1, side="L", frame=2*lead+tail))
            self.assert_flight(c.solve(p), fps)
            p["beats"][1]["frame"] -= 1
            with self.assertRaises(ValueError):
                c.solve(p)
            n = 2*fps
            p = dict(fps=fps, frames=4*fps, beats=[
                dict(b, frame=n-lead, move="kick", side="L"),
                dict(b, frame=n),
                dict(b, frame=n+tail, move="kick")])
            self.assert_flight(c.solve(p), fps)
            for index, shift in ((0, 1), (2, -1)):
                bad = copy.deepcopy(p)
                bad["beats"][index]["frame"] += shift
                with self.assertRaises(ValueError):
                    c.solve(bad)

    def test_evade_footwork_and_counter_line(self):
        p = c.default_plan()
        for b in p["beats"]:
            if b["response"] == "dodge":
                b.update(response="evade")
        out = c.solve(p)
        events, frames = out["report"]["contacts"], out["frames"]
        self.assertEqual([], out["report"]["warnings"])
        self.assert_geometry(frames, False)
        self.assertEqual([11, 18, 27, 37, 53, 64, 75], [e["frame"] for e in events])
        for index, first, lead, follow in ((1, 12, 15, 17), (5, 54, 60, 63)):
            e = events[index]
            n, defender = e["frame"], 1-e["actor"]
            self.assertEqual("evade", e["response"])
            self.assertEqual("R", e["step_side"])
            self.assertEqual(first, e["step_start"])
            self.assertEqual(dict(R=lead, L=follow), e["plants"])
            self.assertLess(e["lateral_shift_mm"], -400.)
            self.assertGreater(e["path_clearance_mm"], 50.)
            self.assertLessEqual(abs(n-e["clearance_frame"]), 3)
            for side, start in e["plants"].items():
                for key in ("toe."+side, "heel."+side):
                    goal = frames[n][defender][key]
                    self.assertGreater(dist(frames[start-1][defender][key], goal), .0001)
                    for j in range(start, n+2):
                        self.assertLess(dist(frames[j][defender][key], goal), .0001)
            self.assertEqual(defender, events[index+1]["actor"])
            self.assertLess(events[index+1]["error_mm"], .01)
        # Land the right kick directly into the step. Picking the other side
        # first used to send one boot through the planted foot around f58.
        for j in range(53, 65):
            body = frames[j][0]
            a, b = c.nearest_pair(body["heel.L"], body["toe.L"], body["heel.R"], body["toe.R"])
            self.assertGreater(dist(a, b), .12)

    def test_evade_sides_strikes_and_first_approach(self):
        for fps in (24, 30, 60):
            step = (fps+4)//5
            b = dict(actor=0, move="jab", response="evade", frame=step)
            p = dict(fps=fps, frames=fps, beats=[b])
            for resp in ("dodge", "evade"):
                frames = c.solve(dict(p, beats=[dict(b, response=resp, frame=fps//2)]))["frames"]
                foot_y = [sum(frame[1]["toe."+s][1] for s in "LR")*.5 for frame in frames]
                shift = abs(foot_y[fps//2]-foot_y[0])
                if resp == "evade":
                    self.assertGreater(shift, .30)
                else:
                    self.assertLess(shift, .02)
            p["beats"] = [dict(b, response="hit", frame=0), b, dict(b, response="block", frame=2*step)]
            self.assertEqual(step, c.solve(p)["report"]["contacts"][1]["frame"])
            for bad in ([dict(b, frame=step-1)],
                        [dict(b, frame=1, response="hit"), b],
                        [b, dict(b, frame=2*step-1, response="block")]):
                with self.assertRaisesRegex(ValueError, "Evade"):
                    c.solve(dict(p, beats=bad))
        for a, side, move in product((0, 1), "LR", ("jab", "cross", "hook", "kick", "air_kick", "slash")):
            with self.subTest(actor=a, side=side, move=move):
                p = single(actor=a, side=side, move=move, response="evade", frame=30)
                out = c.solve(dict(p, frames=60))
                self.assertEqual([], out["report"]["warnings"])
                e = out["report"]["contacts"][0]
                self.assertIsNone(e["error_mm"])
                self.assertEqual(side, e["step_side"])
                self.assertLess(e["plants"][side], e["plants"]["R" if side == "L" else "L"])
                self.assertGreater(e["path_clearance_mm"], 30.)
                self.assertLess(out["report"]["max_plant_drift_mm"], .01)
                if move == "air_kick":
                    self.assert_flight(out, 30)

    def test_evade_clearance_includes_recovery(self):
        p = single(move="kick", response="evade", adjust=[.13, .4, -.12])
        result = c.solve(p)
        e = result["report"]["contacts"][0]
        self.assertEqual(15, e["frame"])
        self.assertEqual(16, e["clearance_frame"])
        self.assertLess(e["path_clearance_mm"], 0)
        self.assertTrue(any("clearance" in w for w in result["report"]["warnings"]))
        self.assert_geometry(result["frames"], False)

    def test_compact_opener_starts_on_the_support_foot(self):
        for a, side, response in product((0, 1), "LR", ("evade", "block")):
            p = single(actor=a, side=side, move="kick", frame=12, response=response, windup=.88)
            out = c.solve(dict(p, fps=60, frames=60))
            opening = [pair[a] for pair in out["frames"][:13]]
            standing = ".R" if side == "L" else ".L"
            for x, y in zip(opening, opening[1:]):
                for part in ("toe", "heel"):
                    self.assertLess(dist(x[part+standing], y[part+standing]), 1.e-6)
                # Formerly the half-chambered boot snapped down on frame 1,
                # then rose twice as fast to reach the unchanged frame 12.
                self.assertLess(dist(x["ankle."+side], y["ankle."+side])*60, 12.)
            self.assertEqual(12, out["report"]["contacts"][0]["frame"])
            self.assertLess(out["report"]["max_contact_error_mm"], .01)

    def test_hit_offset_can_be_reachable_but_off_body(self):
        for actor in (0, 1):
            p = single(actor=actor, move="hook", response="hit")
            clean = c.solve(p)["report"]
            self.assertEqual([], clean["warnings"])
            self.assertNotIn("hit_body_gap_mm", clean["contacts"][0])
            p["beats"][0].update(adjust=[-.2 if actor == 0 else .2, 0., 0.])
            report = c.solve(p)["report"]
            event = report["contacts"][0]
            self.assertLess(event["error_mm"], .01)
            self.assertGreater(event["hit_body_gap_mm"], 140.)
            self.assertTrue(any("hit mark" in w and "mm" in w for w in report["warnings"]))

    def test_hit_stops_keep_marks_and_compress_only_safe_recovery_frames(self):
        for fps, style in product((24, 30, 60), ("hands", "sword", "rush")):
            with self.subTest(fps=fps, style=style):
                plan = plan_at(style, fps)
                result = c.solve(plan)
                original = copy.deepcopy(result)
                c.apply_hit_stops(plan, result, 4)
                src, out = original["frames"], result["frames"]
                report = result["report"]
                self.assertEqual(len(src), len(out))
                self.assertEqual(src[-1], out[-1])
                self.assertEqual(report["contacts"], original["report"]["contacts"])
                self.assertEqual(report["warnings"], [])
                self.assertEqual(report["fast_intervals"], [])
                self.assertTrue(report["holds"])
                marks = {m["frame"]: m for m in report["contacts"]}
                for n in marks:
                    self.assertEqual(src[n], out[n])
                for h in report["holds"]:
                    n = h["frame"]
                    self.assertIn(marks[n]["response"], ("hit", "block"))
                    self.assertNotEqual(marks[n]["move"], "air_kick")
                    self.assertEqual(marks[n]["actor"], h["actor"])
                    self.assertTrue(1 <= h["frames"] <= 4)
                    for i in range(n+1, n+1+h["frames"]):
                        self.assertEqual(out[i], out[n])
                        self.assertIsNot(out[i][0]["hand.R"], out[n][0]["hand.R"])
                # Audit every accelerated jump independently. An already
                # fast sword tip in the source may be preserved but cannot
                # jump across an omitted sample at the same speed.
                clock = 0
                for prev, now in zip(out, out[1:]):
                    if now == src[clock]:
                        continue
                    if now == src[clock+1]:
                        clock += 1
                        continue
                    clock += 2
                    self.assertEqual(now, src[clock])
                    self.assertFalse(c.fast_intervals((prev, now), fps))
                    self.assertLessEqual(max(dist(a[k], b[k])*fps for a, b in zip(prev, now) for k in a), 18.)
                self.assertEqual(clock, len(src)-1)
                elbow = max(dist(a["elbow."+side], b["elbow."+side])*fps
                            for p, q in zip(out, out[1:]) for a, b in zip(p, q) for side in "LR")
                self.assertEqual(round(elbow, 3), report["peak_elbow_speed_mps"])
                if style == "rush":
                    self.assert_flight(result, fps)
                else:
                    self.assert_geometry(out, style == "sword")

    def test_midstep_entry_and_held_recovery_respect_body_speed(self):
        for actor in (0,1):
            for side in "LR":
                take = c.solve(single(frame=5, actor=actor, side=side))
                self.assertFalse(take["report"]["fast_intervals"])
                self.assertLess(take["report"]["max_contact_error_mm"], .01)
        # The generator used to hold a jab through two rapid loading frames
        # and drop the hips by >10 cm in one frame on release.
        p = dict(fps=30, frames=130, beats=[
            dict(frame=107, actor=0, move="jab", response="block", side="L", power=.86),
            dict(frame=115, actor=0, move="cross", response="dodge", side="R", power=.96)])
        out = c.solve(p)
        original = copy.deepcopy(out)
        c.apply_hit_stops(p, out, 2)
        for n in (107,115):
            self.assertEqual(out["frames"][n], original["frames"][n])
        peak = max(abs(a[i]["pelvis"][2]-b[i]["pelvis"][2])*30 for i in (0,1)
                   for a,b in zip(out["frames"][107:112],out["frames"][108:113]))
        self.assertLessEqual(peak, 2.1)

    def test_hit_stops_protect_evasive_steps_and_run_up(self):
        for fps, jump in product((24, 30, 60), (False, True)):
            first = round(.3*fps)
            next_mark = first+((4*fps+4)//5 if jump else round(.45*fps))
            plan = dict(fps=fps, frames=2*fps, beats=[
                dict(frame=first, actor=0, move="cross", response="block"),
                dict(frame=next_mark, actor=1, move="air_kick" if jump else "jab",
                     response="block" if jump else "evade")])
            with self.subTest(fps=fps, jump=jump):
                result = c.solve(plan)
                original = copy.deepcopy(result)
                c.apply_hit_stops(plan, result, 4)
                event = result["report"]["contacts"][1]
                start = event["approach" if jump else "step_start"]
                self.assertEqual(result["frames"][start:], original["frames"][start:])
                self.assertEqual(event, original["report"]["contacts"][1])
                self.assertTrue(all(h["frame"] == first for h in result["report"]["holds"]))
                if jump:
                    self.assert_flight(result, fps)
                else:
                    beats = c.parse(plan)[2]
                    stops = c.choreography(beats, fps, len(result["frames"]))
                    measured = c.step_check(result["frames"], beats[1], stops, fps)
                    self.assertEqual({k: event[k] for k in measured}, measured)

    def test_held_parry_releases_inside_the_existing_crossing_window(self):
        p = plan_at("sword", 60)
        out = c.solve(p)
        c.apply_hit_stops(p, out, 4)
        # The original blade pair at frame 89 is still 10 mm apart. A
        # three-frame hold at 88 formerly moved that close pair to frame 92.
        holds = {h["frame"]: h["frames"] for h in out["report"]["holds"]}
        self.assertTrue(0 < holds[88] <= 2)
        crosses = [e["frame"] for e in out["report"]["contacts"] if e["response"] == "block"]
        for n, (a, b) in enumerate(out["frames"]):
            gap = dist(*c.nearest_pair(a["grip"], a["tip"], b["grip"], b["tip"]))
            if gap < .015:
                self.assertLessEqual(min(abs(n-mark) for mark in crosses), 3)

    def test_no_holds_for_misses_bad_contacts_or_the_last_frame(self):
        for fields in (dict(response="dodge"), dict(response="evade"), dict(adjust=[.4, .2, .3]),
                       dict(move="hook", response="hit", adjust=[-.2, 0., 0.]), dict(frame=29)):
            with self.subTest(fields=fields):
                plan = single(**fields)
                out = c.solve(plan)
                original = copy.deepcopy(out)
                c.apply_hit_stops(plan, out, 4)
                self.assertEqual(out["frames"], original["frames"])
                self.assertEqual(out["report"], dict(original["report"], holds=[]))
        p = single(frame=0)
        p["beats"].append(dict(frame=29, actor=1, side="L", move="cross", response="hit"))
        result = c.solve(p)
        first, last = copy.deepcopy(result["frames"][::29])
        c.apply_hit_stops(p, result, 1)
        self.assertEqual(result["report"]["holds"], [dict(frame=0, actor=0, frames=1)])
        self.assertEqual(result["frames"][1], first)
        result["frames"][1][0]["hand.R"][0] += .1
        self.assertEqual(result["frames"][0], first)
        self.assertEqual(result["frames"][-1], last)

    def test_contact_at_exact_error_limit_warns_and_gets_no_hold(self):
        # Use actual solved hand positions on both sides of the strict
        # 12 mm contact threshold shared by timing, highlights and audio.
        for x, error in ((.042878, 11.999), (.042879, 12.)):
            plan = single(adjust=[x, 0., 0.])
            result = c.solve(plan)
            c.apply_hit_stops(plan, result, 2)
            report = result["report"]
            self.assertEqual(report["contacts"][0]["error_mm"], error)
            self.assertEqual(bool(report["holds"]), error < 12.)
            self.assertEqual(any("misses" in msg for msg in report["warnings"]), error >= 12.)

    def test_hit_stops_require_a_matching_fresh_solve(self):
        p = single()
        out = c.solve(p)
        before = copy.deepcopy(out)
        c.apply_hit_stops(p, out, 0)
        self.assertEqual(before, out)
        for bad in (-1, 5, 2., True, "2"):
            with self.assertRaises(ValueError):
                c.apply_hit_stops(p, out, bad)
        for change in (dict(frame=16), dict(actor=1), dict(side="L"),
                       dict(response="evade"), dict(move="slash")):
            with self.assertRaises(ValueError):
                c.apply_hit_stops(single(**change), out, 2)
            self.assertEqual(before, out)
        c.apply_hit_stops(p, out, 2)
        with self.assertRaises(ValueError):
            c.apply_hit_stops(p, out, 2)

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
