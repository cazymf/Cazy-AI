# MMD Studio

Choose **MMD Studio** on the CAI menu bar. Pick the character's extracted PMX or PMD file with its textures alongside it. Use an existing body VMD for authored choreography, or choose **Capture from video** for a single dancer. A stage PMX, camera VMD and soundtrack are optional.

- **Build Blender scene** saves an editable scene and skips video encoding. Open the scene for pose, timing and material corrections. Use the same version of MMD Tools in interactive Blender to edit its custom properties.
- **Render video** runs Cycles at 60 or 30 fps, encodes MP4 or transparent ProRes 4444 MOV, and checks the resulting media. Use Preview resolution and a short duration to check new rigs. Render frames remain alongside the project, so allow disk space.
- **Send to CAI** places the result at the current playhead. **Open in Quality Lab** loads the rendered performance for finishing. Keep the transparent MOV for compositing.
- **Output folder** contains the Blender scene, job logs and scene metadata. Video capture adds the pose data, a standard VMD and a tracking summary. Show VMD file also lets you locate an imported motion.

## Setup and compatibility

Use 3D Studio → Set up local capture for CAI's Python runtime and detail models. Select Blender in 3D Studio if automatic discovery misses it. Tested with Windows, Blender 5.3 and MMD Tools 4.5.14. The first MMD job downloads the pinned upstream add-on and verifies SHA-256 before extraction. It runs in a separate Blender process. Only override the add-on directory with a trusted installation containing mmd_tools and its OpenCC dependency.

The video solver samples up to 30 poses per second, estimates standard Japanese MMD bone channels and emits 30 Hz VMD keys. Blender evaluates the rig at the chosen output rate. Its renderer uses Cycles GPU support where available. The optional solver applies to PMX rigid bodies and joints supplied by the model. A rig without them requires manual setup for dynamic clothing and hair. The anime material replaces the imported surface connection and suppresses matching additive shells in the working scene. Disable it to retain custom materials.

Use a continuous shot with the dancer's full body visible. Single-performer mode follows one candidate across fragmented tracks. It can change subjects with multiple people in view. Facial and finger curves depend on visible detections and matching morphs and bones. Review fast spins, handstands, cropped limbs and long gaps in Blender. Estimated depth and ground contacts can drift. An inverted or heavily occluded pose may need replacement keys. Extra motion-specific bones, camera axes and texture availability vary by model. PMD and custom stages still need broader validation.

## Verification

Run tests/mmd_motion_test.py with the Motion Studio Python runtime. The Windows app's --mmd-studio-test takes a local model and body VMD, builds a half-second transparent render through the workspace, inserts it on the timeline and verifies undo. The integration fixture stays local.

References include [MMD Tools 4.5.14](https://github.com/MMD-Blender/blender_mmd_tools/releases/tag/v4.5.14), [Blender rigid body world](https://docs.blender.org/manual/en/latest/physics/rigid_body/world.html) and [FFmpeg ProRes](https://ffmpeg.org/ffmpeg-codecs.html#ProRes).

## Optional reference pose review

In MMD Studio, choose **Capture from video**, load a reference, then use **Review reference poses**. Advanced controls set the start and length of the range. CAI samples up to 24 frames and saves a contact sheet and per-joint scores. The colored skeletons are 2D candidates for inspection.

This review requires an optional local pack. Place rtmlib 0.0.16 and tqdm in anime-review/packages within the Motion Studio runtime. Place the extracted HumanArt YOLOX Tiny and RTMW lightweight ONNX checkpoints in anime-review/models. The backend uses the existing OpenCV and ONNX Runtime providers and currently runs on CPU. Keep model files local.

For reference capture, **Shot start** and **Shot length** also control motion input when **Capture only this shot range** is enabled. Capture uses the selected interval and its matching reference audio. Pose review can switch between the optional lightweight and large RTMW model packs. Check the sheet for false positives.
