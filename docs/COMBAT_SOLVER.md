# Paired fight motion

`tools/motion-studio/combat_solver.py` produces a timeline of original two-person blocking. Supply the editable plan, keep it with the project, and solve a fresh copy after an edit. The solver uses only the Python standard library. It writes no files and has no dependence on a particular Blender scene.

```python
import combat_solver

plan = combat_solver.default_plan()          # or default_plan("sword")
plan["beats"][1].update(pressure=.35, windup=1.12)
take = combat_solver.solve(plan)
print(take["report"]["warnings"])
```

## Plan and coordinates

The top-level object has `fps` (24, 30 or 60), `frames` (one to 30 seconds) and a list of contact `beats`. Each beat specifies a zero-based `frame`, `actor` (0 or 1), `move` (jab, cross, hook, kick, slash) and `response` (block, dodge, hit). Leave at least 1/6 second between marks. The solver sorts a copy by frame and raises `ValueError` on invalid inputs. The marked frame is the target contact or closest approach. A dodge aims into the space the defender vacates. The solver preserves contact times even when an editor asks for impossible combinations.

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

## How the poses are built

1. Derive spacing from joint reach, strike type and opponent stance at each contact. Advance the line of action through combinations and carry a hit into the next step.
2. Plant heel and toe in world space. Coordinate each step with a planted support leg, peel the heel on push-off, and release a kick only when its supporting foot is down. Move and lower the pelvis if the foot target is too far away.
3. Drive pelvis, chest, neck and shoulders on separate arcs. Add anticipatory weight transfer, delayed reaction, recovery and an alternate counter line after a slip. Locate attack and guard surfaces together.
4. Solve two-link limbs in the pole plane with a small flex reserve. Swivel the elbows to clear approximate torso capsules. For swords, search wrist directions on a cone around the grip. For each wrist, position the elbow on the intersection of the two arm spheres. Use dynamic programming across both elbow branches to minimize discontinuities and preserve clearance through blade rotations.
5. Measure exported landmarks without altering their timing. Inspect the rendered view separately. Finite glove, boot and blade surfaces differ from the mathematical contact proxy.

The analytic limb solution draws on [Daniel Holden’s two-joint derivation](https://theorangeduck.com/page/simple-two-joint) and the [two-bone IK pole and end-effector workflow](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-blueprint-two-bone-ik-in-unreal-engine). The world anchoring and pelvis reach correction follow the problem framing in [Kovar, Schreiner and Gleicher’s footskate cleanup paper](https://pages.cs.wisc.edu/~kovar/footskateCleanup.pdf). The implementation uses original geometry and animation curves. No external clips, models or trained weights are required.

## Review and repeat

Run `python -B tests/combat_solver_test.py -v` from the repository. This covers each actor, side, move, response and three strengths across 180 isolated exchanges, both sample plans at 24/30/60 fps, mixed weapon continuity, reversed beat order, JSON round trips, malformed edits, unreachable marks, first and last frames, consecutive kicks and deliberate overspeed.

The report lists input marks, measured locations and estimated dodge clearance in mm. For blocks, error is the largest pairwise distance between proxy contact, guard and target. For hits, it measures deviation from the requested mark, which an edit may place away from the intended anatomy. For dodges, the mark has no required impact and `error_mm` is null. Inspect `fast_intervals` for edited combinations exceeding 6.5 m/s at the pelvis, 14 at an elbow, 15 at an ankle or 16 at a hand. These are editorial review thresholds. `grip_exceptions` identifies frames outside the target shaft angles of about 55–108° to the palm or 35–120° to the forearm. When warned, spread the adjacent beats or reduce the reach offset and inspect again.

### Development measurements

- All 180 isolated exchanges and both sample plans passed the checks above. In a separate deliberately dense randomized run of 100 three-second sequences, 854 marks retained contact and support within 0.01 mm at the landmark level. Of these 100 sequences, 78 triggered speed or grip review. The fastest ankle step was 35.18 m/s. Do not treat the minimum beat interval as a recommendation for large pose changes.
- Blender 5.3 workbench checks used the original cast with a stationary camera and no motion blur. Over all 90 frames of both samples, the maximum difference between the checked bone endpoints and solver positions was under 0.003 mm. The lowest deformed vertex of each actor was 0.047–0.749 mm above the floor. The most important defect was visible despite passing landmark tests. A vertex-to-triangle check near the contact showed a 33.19 mm gap between the boot and guard at frame 53. Accounting for the boot angle and closed glove reduced this to 0.33 mm. The frame 11 jab gap fell from 8.03 to 0.81 mm. The two hand dodges had local mesh separations of about 27 and 64 mm at their marks.
- Three sword parries meet at frames 12, 44 and 59 in the 30 fps sample. The actual blades have thickness, so centerline crossings briefly overlap. The sword strike at frame 76 passed within about 4 mm of the costume. The clearance and skinned-mesh checks are observations on the sample cast. They do not guarantee other costumes, weapons or body proportions will clear each other.
- The tool is a deterministic blocking and correction pass for two matched rigs. It does not solve arbitrary mesh collision, hand grasps, physically simulated momentum, video reconstruction or new skeletons. Review occlusion and costume contact from more than one angle before final export.
