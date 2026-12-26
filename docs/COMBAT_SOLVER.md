# Paired fight motion

`tools/motion-studio/combat_solver.py` produces a timeline of original two-person blocking. Supply the editable plan, keep it with the project, and solve a fresh copy after an edit. The solver uses only the Python standard library. It writes no files and has no dependence on a particular Blender scene.

```python
import combat_solver

plan = combat_solver.default_plan()          # or default_plan("sword"), default_plan("rush")
plan["beats"][1].update(pressure=.35, windup=1.12)
take = combat_solver.solve(plan)
print(take["report"]["warnings"])
```

## Plan and coordinates

The top-level object has `fps` (24, 30 or 60), `frames` (one to 30 seconds) and a list of contact `beats`. Each beat specifies a zero-based `frame`, `actor` (0 or 1), `move` (jab, cross, hook, kick, slash, air_kick) and `response` (block, dodge, evade, hit). Leave at least 1/6 second between ordinary marks. Side steps and aerial kicks need longer intervals, detailed below. The solver sorts a copy by frame and raises `ValueError` on invalid inputs. The marked frame is the target contact or closest approach. A dodge aims into the space the defender vacates. The solver preserves contact times even when an editor asks for impossible combinations.

| Optional beat field | Bounds | Effect |
| --- | --- | --- |
| `side` | L or R, default R | Anatomical attacking side |
| `power` | 0.5–1.5, default 1 | Anticipation, recoil, follow-through and rising versus overhead cut |
| `adjust` | Three world offsets, each ±0.4 m, default zero | Move the intended contact by this XYZ displacement, within physical reach |
| `pressure` | −1 to 1, default zero | Advance or retreat both action anchors by up to 14 cm along the attacker’s axis |
| `stance` | 0.8–1.2, default 1 | Scale the attacking foot spread and step width |
| `windup` | 0.75–1.25, default 1 | Adjust anticipation time with a cap at the preceding mark |

The result contains `frames` and `report`. A frame is an array of two actors. Each actor maps point names to world XYZ arrays in metres. The floor is Z=0. From a camera at negative Y, actor 0 starts on the left facing +X, with the anatomical left shoulder on the +Y side. Actor 1 starts opposite. Each actor has pelvis, spine, chest, neck, head center and nose, plus shoulder, elbow, wrist, hand center, hip, knee, ankle, heel and toe with `.L` and `.R` suffixes. Heel and toe are internal boot markers 34 mm above the sole in flat stance.

One slash equips both fighters for the entire take. Each actor keeps the side of their first slash or the right hand if they never slash. A change of sword hand is rejected. Grip stays at that hand, with an 820 mm blade ending at `tip`. On unarmed beats the weapon angles away from the exchange. For best results use the free hand for punches in armed takes.

## Lateral evasion

Choose `dodge` for a slip with a low upper body. Choose `evade` to step away from the incoming line and plant into a counter. To try it on both sides, change the responses at frames 18 and 64 of the 30 fps hand plan. Use a raised three-quarter view to see lateral space. A straight-on camera can project the fist and face on top of each other even while they are separated in depth.

Allow at least 0.2 seconds between an evade and the start of a take, and between that mark and each neighboring contact. That is 5, 6 or 12 frames at 24, 30 or 60 fps. The longer jump margins still apply. A tight opening ground kick starts on its support foot with the striking leg already in the appropriate phase of its windup. For a visible full step into the kick, allow at least half a second.

The defender shifts the stance diagonally while the strike still aims down the vacated line. The outside boot normally leads. The solver favors landing a preceding kick on its own side of the body, avoids crossing the planted foot, and turns the next line of action toward the new stance. The near glove rises to clear a kick. A slash follows through away from the escape lane. Planning from timed foot positions was inspired by [From Footprints to Animation](https://onlinelibrary.wiley.com/doi/abs/10.1111/1467-8659.00181).

Each evade contact reports the following extra values.

| Field | Meaning |
| --- | --- |
| `step_start` | First sample of the measured weight transfer |
| `step_side` | Planned anatomical side of the defender’s step |
| `plants` | First frame each heel and toe hold within 0.1 mm of their marked positions |
| `lateral_shift_mm` | Signed movement of the weighted center along the defender’s left axis at the mark |
| `path_clearance_mm`, `clearance_frame` | Smallest estimated strike-to-guard or body gap and its frame, sampled within about 100 ms either side of the mark |

The clearance test compares capsules around the active boot, forearm and glove, or blade against the other actor’s arms, head and trunk. A near miss under 15 mm, a centerline miss under 20 mm or a weight shift under 100 mm flags the step for review. These tests do not model costume, leg or accessory contact, or collisions between samples. Review the complete swing when changing target offsets.

## Running jump and aerial strike

Use `default_plan("rush")` or add an `air_kick` to a custom plan. The attacker steps into a low load, pushes off one toe, chambers the knee, kicks during free flight and lands into a counter. The opponent remains independently grounded. The move accepts the same side, power, offset and response fields as a kick. The stance controls the lateral strike angle, windup controls the run-in crouch and pressure influences horizontal velocity.

| fps | Reserved before | Reserved after | Minimum interval between air kicks |
| --- | ---: | ---: | ---: |
| 24 | 20 | 15 | 35 |
| 30 | 24 | 18 | 42 |
| 60 | 48 | 36 | 84 |

Keep the reserved frames inside the take. A preceding ordinary contact may coincide with the first reserved frame and a subsequent ordinary contact may coincide with the last. The solver can shorten the run-in or exit to retain the adjacent contact hold. Jumping immediately after a kick requires the airborne foot to land before its partner lifts. The inverse rule applies to a kick on recovery.

The `contacts` entry reports the actual zero-based `approach`, `launch`, `frame`, `landing` and `recovery` marks. The launch is the last toe-supported sample. Landing is the first sample back on the floor. Only the open interval between them is allowed to leave the floor, and only for the attacking actor. `apex` marks the greatest lower-boot clearance. `boot_clearance_mm`, `min_flight_clearance_mm`, `mass_arc_error_mm` and `pivot_drift_mm` measure those markers and the weighted path. They are independent of the camera.

The flight follows a projectile with downward acceleration 9.81 m/s² at a weighted landmark center. This approach was informed by [PhysIK](https://graphicsinterface.org/wp-content/uploads/gi2016-19.pdf) and [Editing Dynamic Human Motions via Momentum and Force](https://la.disneyresearch.com/wp-content/uploads/Editing-Dynamic-Human-Motions-via-Momentum-and-Force-Paper.pdf). Cubic curves carry the velocity into push-off and out of landing. The free arm uses forward-kinematic arcs instead of a swiveling pole. The contact leg uses IK with a reach limit. If a weapon grip adjustment shifts an elbow, a final projection restores the center path and the contact ankle. The mass distribution is an approximation for the demonstration rig. The block animates a reaction while preserving the flight arc. It does not solve force exchange between bodies.

At 30 fps the rush plan uses approach 2, takeoff 19, boot block 26, landing 33 and recovery 44, followed by a dodge at 48, block at 57 and hits at 66 and 77. In a stationary Blender check across all 90 frames the airborne character’s lowest mesh vertex rose 600.49 mm above the floor. The local contact probe showed about 2.4 mm of boot and glove overlap at frame 26. Checked the mark from side, overhead and rear views. The largest trailing-wrist direction change during the move fell from 47.63° to 27.76° per 30 fps frame. The original hand and sword sample JSON was byte-identical before and after adding flight.

## How the poses are built

1. Derive spacing from joint reach, strike type and opponent stance at each contact. Advance the line of action through combinations and carry a hit into the next step.
2. Plant heel and toe in world space. Coordinate each step with a planted support leg, peel the heel on push-off, and release a kick only when its supporting foot is down. Move and lower the pelvis if the foot target is too far away.
3. Drive pelvis, chest, neck and shoulders on separate arcs. Add anticipatory weight transfer, delayed reaction, recovery and an alternate counter line after a slip. Locate attack and guard surfaces together.
4. Solve two-link limbs in the pole plane with a small flex reserve. Swivel the elbows to clear approximate torso capsules. For swords, search wrist directions on a cone around the grip. For each wrist, position the elbow on the intersection of the two arm spheres. Use dynamic programming across both elbow branches to minimize discontinuities and preserve clearance through blade rotations.
5. Measure exported landmarks without altering their timing. Inspect the rendered view separately. Finite glove, boot and blade surfaces differ from the mathematical contact proxy.

The analytic limb solution draws on [Daniel Holden’s two-joint derivation](https://theorangeduck.com/page/simple-two-joint) and the [two-bone IK pole and end-effector workflow](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-blueprint-two-bone-ik-in-unreal-engine). The world anchoring and pelvis reach correction follow the problem framing in [Kovar, Schreiner and Gleicher’s footskate cleanup paper](https://pages.cs.wisc.edu/~kovar/footskateCleanup.pdf). The implementation uses original geometry and animation curves. No external clips, models or trained weights are required.

## Review and repeat

Run `python -B tests/combat_solver_test.py -v` from the repository. This covers each actor, side, move, response and three strengths across 180 isolated ground exchanges plus side steps, opening kicks, near misses, three sample plans at 24/30/60 fps, mixed weapon continuity, reversed beat order, JSON round trips, malformed edits, unreachable marks, first and last frames, consecutive kicks and deliberate overspeed.

The report lists input marks, measured locations and estimated dodge clearance in mm. For blocks, error is the largest pairwise distance between proxy contact, guard and target. For hits, it measures deviation from the requested mark, which an edit may place away from the intended anatomy. If a hit reaches the requested mark within 12 mm but remains more than 45 mm away from the other actor’s head, trunk, arms, hands, legs and boots, a warning and `hit_body_gap_mm` identify the approximate remaining gap. This is a check of the applied point against body capsules. A weapon can still touch the opponent somewhere else along the blade. The check preserves the authored position and timing. For dodges, the mark has no required impact and `error_mm` is null. Inspect `fast_intervals` for edited combinations exceeding 6.5 m/s at the pelvis, 14 at an elbow, 15 at an ankle or 16 at a hand. These are editorial review thresholds. `grip_exceptions` identifies frames outside the target shaft angles of about 55–108° to the palm or 35–120° to the forearm. When warned, spread the adjacent beats or reduce the reach offset and inspect again.

### Development measurements

- All 180 isolated grounded exchanges and both ground plans passed the checks above. In a separate deliberately dense randomized run of 100 three-second sequences, 854 marks retained contact and support within 0.01 mm at the landmark level. Of these 100 sequences, 78 triggered speed or grip review. The fastest ankle step was 35.18 m/s. Do not treat the minimum beat interval as a recommendation for large pose changes.
- Blender 5.3 workbench checks used the original cast with a stationary camera and no motion blur. Over all 90 frames of both samples, the maximum difference between the checked bone endpoints and solver positions was under 0.003 mm. The lowest deformed vertex of each actor was 0.047–0.749 mm above the floor. The most important defect was visible despite passing landmark tests. A vertex-to-triangle check near the contact showed a 33.19 mm gap between the boot and guard at frame 53. Accounting for the boot angle and closed glove reduced this to 0.33 mm. The frame 11 jab gap fell from 8.03 to 0.81 mm. The two hand dodges had local mesh separations of about 27 and 64 mm at their marks.
- Three sword parries meet at frames 12, 44 and 59 in the 30 fps sample. The actual blades have thickness, so centerline crossings briefly overlap. The sword strike at frame 76 passed within about 4 mm of the costume. The clearance and skinned-mesh checks are observations on the sample cast. They do not guarantee other costumes, weapons or body proportions will clear each other.
- A follow-up sweep covered 108 air kicks across the two actors, both sides, three responses, three strengths and three frame rates. All had supported launch and landing, and their center acceleration residuals were below 0.001 m/s². In 80 dense combinations of a jump and other kicks or strikes, unsupported transfers fell from 13 to zero. Three cases retained fast-ankle warnings at the minimum spacing.
- In 216 single evades varying actor, side, strike, power and frame rate, the minimum sampled guard gap was 51 mm. In 120 dense three-beat edits, a separate ±3-frame check found ten cases of the guard entering the strike path. Adjusting the boot spacing, forearm guard and blade follow-through brought this count to zero. The closest such case was still only 6 mm away. Of these 120 edits, 28 showed high speeds and four needed blade review. A tight opening kick had a visible snap at frame 1 and an ankle speed peak of 39.83 m/s. Planting the support foot before frame 0 reduced this example to 7.44 m/s without moving the contact.
- In the hand plan with both slips changed to side steps, the weight transferred 455 mm at frame 18 and 518 mm at frame 64. Estimated sweep clearances were 62 mm and 161 mm. The sample cast was reviewed from fixed side and raised angles. Across the three modified plans, paired triangle crossings only occurred at authored contact frames. The original hand, sword and rush outputs were byte-identical after adding the side step.
- In a separate sweep of 149 timing and action variants, the wrist clearance reserve removed five grip exceptions without changing the contact marks. A low recovery guard outside the active slash interval made the blades easier to read. An earlier version produced a fast elbow on the approach to a heavy slash. The shorter guard dip reduced that example from 16.34 to 13.89 m/s against the 14 m/s warning threshold. The sweep still had 28 fast intervals. Inspect flagged beats in a fixed view before delivery.
- The tool is a deterministic blocking and correction pass for two matched rigs. It does not solve arbitrary mesh collision, hand grasps, physically simulated momentum, video reconstruction or new skeletons. Review occlusion and costume contact from more than one angle before final export.

## Guard clearance and approach steps

The free blade is still part of the pose during a punch or a kick. Reserve the length of the pommel behind the hand. Test clearance from that segment to the neck and shoulder and let the correction fall away near a marked contact. The wrist choice also accounts for the local grip plane so a stable blade direction cannot mask a sudden roll. The solver keeps hand and blade sides fixed.

An approach step uses elapsed time for the lift arc. Pitch follows actual clearance. During kick recovery, lift follows the chamber directly. To check these changes, run the guard and step cases in `tests/combat_solver_test.py` at 24, 30 and 60 fps. The tests compare contact frames, the local grip plane, the near-floor horizontal motion of toes and heels and flight clearance. The thresholds apply to those measured fixtures. They do not guarantee collision-free costumes, hands or weapons on arbitrary rigs.
