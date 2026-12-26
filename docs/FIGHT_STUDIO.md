# Fight Studio

Choose **Studios → Fight Studio** or open **Fight Studio** from MMD Studio. The first exchange loads with two original rigged characters. You can also choose an extracted, trusted local PMX or PMD separately for A and B. The pose preview is a fast skeleton view. Building the scene applies character proportions, materials and retargeting in Blender.

## Try a shot

1. Under **New**, choose **Air kick and counter**. Press Space or scrub below the pose preview. Try **Fixed side**, **Overhead**, quarter speed and **Paths** to see the reach and return.
2. Click the first diamond. At 30 fps the block is frame 26. The **Checks** tab reports takeoff at 19 and landing at 33. Drag the diamond or change **Frame** to move the whole maneuver. Use Left and Right to step the preview.
3. Under **Exchange**, change the attacking side, move, response, intensity or shot. Dodge moves the upper body. Side step moves both feet and reports clearance during the pass. **Adjust contact** changes stance, advance, wind-up and the shared target in centimetres. Watch the error readout after a large move. Ctrl+Z and Ctrl+Y undo and redo choreography and scene controls.
4. Use **Scene** to set the clock, duration, actors, camera, background, resolution and samples. A fixed camera turns off effects. **Clean review** gives a steady side view and a neutral grid. **Build scene** writes the editable Blender file. **Render MP4** also draws the pictures and verifies an H.264 movie. A positive Foley level adds stereo audio. You can cancel a job. Previous deliveries keep their own folders.
5. **Send to timeline** places the movie at the edit playhead. Leave **Markers** checked for points at the nearest project frames. The editor keeps any existing markers. If two marks would coincide, move the playhead or turn off Markers. The movie and points undo together. Save the CAI project as usual.

## Direct an exchange

Choose **Direct**. Guided mode works without an AI service. Pick a style, pace, duration and variation. In prompt mode, describe actions in order, including which fighter attacks and how the other responds. For example, ask for a jab from A, a block by B, then a left hook from B that A ducks. Try adding "ink impacts with sound and 2-frame hit stop". The proposal lists the controls it recognized. Only **Use exchange** changes the current take. Undo restores the previous plan and settings together.

The local Ollama model supplies a constrained action outline. The local planner assigns timings, plans the grip, checks movement and can try alternate connecting moves. Disable linking to keep just the requested actions. A prompt can be misunderstood and there are six attack families, four defenses and a bounded camera vocabulary. Use the table to check order, roles and number of actions before accepting. There is no arbitrary code execution from the outline.

**Reference timing** analyzes a chosen local interval. It separates likely camera moves and cuts from bursts of movement, then fits the contact schedule without breaking required spacing. Green frames matched a burst. Bold moves came from the outline. A match is a timing suggestion. This workflow does not extract character poses, audio or original image layers. Keep manual timing where reference detail is ambiguous.

## Choose a stage

In **Scene → Stage**, use **Solstice terrace** for daylight, **Lantern port** for a moonlit river, or **Neutral grid** for inspection. Lantern port includes animated river reflections, moored ferries and moving lights. These objects live in the Blender file and appear in the rendered movie. The editor poses stay on a simple grid. The port is built for the directed audience-side angles. A free camera flown behind the scenery may reveal the set edge.

Stage choices are undoable and save with the plan. Switching stages retains the solved motion. **Clean review** selects the neutral stage and steady camera. Undo restores the shot, sound and previous stage.

## Read and hear the contact

- **Shot camera** shows a lightweight contact accent guide. **Fixed side** and the overhead pose view stay clear for checking spacing. Automatic cameras favor a readable gap for misses, show footwork on sidesteps and can follow a final recoil. Explicit shots stay under your control.
- In **Scene**, try Surge for pressure lines and fragments, Ink for directional strokes, Classic for small glints or Trails only. Set Accents to zero for a clean pass. Marks do not cross cuts. A movement path in the editor is a guide and will not be drawn into the movie.
- **Hit stop** sets the maximum number of frames to hold a grounded contact. Approaches, jumps, crowded exchanges and later contact times are protected. The solver can shorten or omit unsafe holds.
- **Foley** sets the level of original movement sounds, contact sounds and landings. A positive level produces a stereo 48 kHz WAV and AAC in the MP4. It also embeds that WAV in a sound strip on frame 1 of the Blender file. Use the Video Sequencer to mute or adjust it. You can move the file without losing this sound. External MMD textures still depend on the original model package. A silent pose preview is intentional. Older plans without impact settings retain their classic look and silent output.
- At a miss or unverified reach, the renderer suppresses the contact burst and hit sound. A swing can still be heard. When sending to the timeline, unverified contacts become review notes. The render report records contact, rig, timing, sound and delivery checks.

## Where the work lives

**Save plan** writes a portable `.cazyfight` timing and scene document. It stores no external paths or commands. Reselect any local MMD files on reopen. Model choices and the current preview angle are session controls and stay outside choreography undo. Recovery keeps unsaved plans separate across editor windows. **Recover draft** lists available copies after an interruption.

**Files** opens the latest attempt under **Projects / Fight Studio** on your configured CAI storage. A successful render includes `Fight.cazyfight`, `Fight.blend`, `Report.json` and `Fight.mp4`. Individual logs are in the same folder. Failed and cancelled attempts can leave a plan, Blender scene and diagnostic files. Keep imported texture folders accessible. The movie is baked. Change the plan and render a new take to revise it. Later work inside Blender stays in that Blender file.

## Requirements and limits

- The pose solver uses standard Python. CAI looks for its 3D Studio runtime, Blender's bundled Python or a local interpreter. Use **Locate Blender** in Scene if it isn't detected. The renderer checks for Blender 4.5 or newer. Windows Blender 5.3 with EEVEE is the tested configuration. No new third-party runtime is shipped.
- Optional MMD actors require CAI's verified MMD Tools 4.5.14 installation. The loader checks the package, the local model and required bones. Incompatible skeletons and missing texture files can stop the job. Never import an untrusted model. Use original actors or check the rig in MMD Studio when a mapping fails.
- The optional **Face, grip and hair** pass uses compatible blink and brow morphs, eye pivots and complete finger chains. It keys gestures from incoming strikes and opponent direction. **Checks** lists keyed channels. It can also bake lag for one unambiguous rear hair or ribbon chain with 3 to 8 sequential free bones attached to the head. The anchor stays fixed. The deformation, weight and clearance tests reject unsafe chains independently of the other channels. This is bounded follow-through, without full cloth or rigid-body simulation. It leaves unsupported controls at rest. This is a grip pose with no collision solve. The choice is session-only and off by default.
- An exchange lasts 1–30 seconds at 24, 30 or 60 fps. A slash equips blades for that take. Each fighter keeps the sword in one hand. Keep at least 1/6 of a second between ordinary contacts. A side step needs at least 0.2 seconds of lead and spacing from adjacent contacts. Give an aerial strike at least 0.8 seconds before and 0.6 seconds after. Rapid or anatomically difficult combinations may need manual adjustment.
- The solver uses arm, foot and blade landmarks. **Checks** reports misses and drift. A small landmark error cannot guarantee collision-free skin, hair or clothes. Local retargeting checks use actual evaluated grips and feet. Restricted reach can suppress a contact flash. Imported physics are disabled. Inspect close shots and adjust the Blender action before final production.
- Blender's first frame is 1. CAI uses frame 0. Each camera is separate and has an explicit cut. The fixed diagnostic camera remains in the saved scene. The optional accent collection can be hidden independently.
- Encoding tries NVENC first, then the local FFmpeg OpenH264 encoder. An independent decode checks count, timestamps, dimensions and video signal tags before the movie is offered to the editor. Rendering needs scratch space on the chosen drive. Full resolution long takes can need multiple gigabytes.

## Verification

Run the CMake test named `fight-studio` with the offscreen Qt platform. The test uses separate settings and temporary storage. Set `CAZY_TEST_FIGHT_OUTPUT` to an absent absolute directory to retain screenshots and project files. Add `CAZY_TEST_FIGHT_RENDER=1` for live cancellation, Blender, FFmpeg, playback, timeline placement, marker conflicts, save/reopen and undo/redo. `CAZY_TEST_FIGHT_SIZE` accepts 360, 720 or 1080. `CAZY_TEST_FIGHT_60=1` selects 60 fps. Add `CAZY_TEST_FIGHT_LANTERN=1` to exercise the night stage with the same actions.

```powershell
python -B tests/combat_solver_test.py
python -B tests/combat_job_test.py
python -B tests/combat_director_test.py
python -B tests/combat_foley_test.py
python -B tests/combat_rhythm_test.py
blender --background --factory-startup --disable-autoexec --python-exit-code 1 --python tests/combat_accents_test.py
ctest --test-dir build --output-on-failure -R '^fight-studio$'
```

Set CAZY_TEST_FIGHT_AI=1 with a compatible local model to exercise live outline interpretation. CAZY_TEST_FIGHT_REFERENCE accepts a local timing fixture with movement bursts in seconds 16.8 to 22.8. The optional checks have extra runtime and model requirements. A trained model can vary between versions.

For a portable scene check, set CAI_BLENDER, CAI_FFMPEG and CAI_FFPROBE to your local executables and run `python -B tests/combat_job_test.py`. The suite moves the Blender output, inspects its sound strip and checks the mix against the authored samples. With a silent plan there is no sound strip. A cancellation can leave the editable plan and logs, but the work folder does not publish unfinished frames.

The optional Blender test in [combat_mmd_test.py](../tests/combat_mmd_test.py) builds its own skinned fixtures and checks original, repeated, mixed and unsupported rigs after saving and reopening. [Paired fight motion](COMBAT_SOLVER.md) describes the body model, timing limits and geometric checks. No user reference, commercial character, animation library or third-party model weights are in these tests.
