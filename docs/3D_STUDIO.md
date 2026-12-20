# CAZY AI 3D Studio

Open **3D Studio** in the CAI menu bar. On first use choose **Set up local capture**, which uses 64-bit Python 3.11 and the Windows Python launcher to create an isolated environment and download the pose, face, hand and relative depth models. Existing v0.5.4 installations can run **Set up local capture** again for the additional models. Install Blender 4.5 or newer separately. **Advanced > Locate Blender** can select a portable installation. Reference video, models and all inference stay on the PC.

## Character Replacement (beta)

1. Choose **Character Replacement (beta)** at the top of 3D Studio. Import one short, constant-frame-rate shot with the dancer visible throughout. Gentle pans, roll and zoom are supported. The first candidate thumbnail appears during analysis. Switching modes runs detection again and resets assignments and ID swaps.
2. **Import rigged model** and assign it to one included track. Leave other tracks empty. Seek through coverage and use the timed ID swap in Advanced if needed.
3. Choose **Replace character**. CAI estimates the hidden background from other frames, fills remaining holes, then renders the rig with Blender. Review the right-hand composite with the shared playhead. Increase **Mask padding** under Advanced if limbs remain visible. **Keep original bottom** preserves a horizontal strip in front of the character. Regenerate after changes.
4. **Export replacement MP4** or **Send to CAI timeline**. This creates a flattened 30 FPS H.264 video with a 1280-pixel long edge and the first audio track if present. Save the Blender scene or GLB separately to retain editable motion. Use **Motion copy / transparent** for multiple performers or an isolated character.

Camera motion, fast spins, crowds, long occlusions, loose clothing and stylized anatomy can cause visible seams or pose errors. More than 110 ms to the nearest observed pose stops processing. Use a shorter clip or correct IDs. Cloth simulation and physically accurate contact remain unsupported. The tool stores masks and intermediate images in CAI temporary storage. Allow several GB for short shots and keep the input unchanged until finished.

### Automatic details

All three switches are under **Advanced**. They start enabled in Character Replacement. If the extra models are unavailable, the app indicates that only body capture is available and can still track the camera. Setup uses the configured storage location.

- **Foreground depth** uses relative depth to preserve people or objects nearer than the dancer's torso. Check hands, thin details, hair and object boundaries for errors. Turn it off and adjust **Keep original bottom** to override problematic shots.
- **Track pan, roll and zoom** estimates background motion separately from the body. Blender stores an editable orthographic camera. Textureless walls, large perspective changes, cuts and moving backgrounds can cause drift. Turn tracking off for a locked shot if the camera wanders.
- **Face and fingers** uses visible face and wrist regions. Use a sharp, well-lit source and a rig with matching shape keys and finger bones. ARKit-style names such as jawOpen, eyeBlinkLeft and mouthSmileLeft work directly. Simple blink, smile and mouth-open aliases are recognized. Mixamo and VRM naming are supported for fingers. Map leftindexproximal, leftindexintermediate and leftindexdistal to exact bone names in the existing bone map. Thumb, middle, ring and little use the same suffixes.

The report shows camera pairs accepted, frames with foreground, face samples, samples with at least one hand, and matched rig controls. Zero measurements means no reliable capture. Brief gaps up to 135 ms between measurements may be interpolated. Save the Blender scene to retain editable camera and rig animation.

## Motion copy and transparent overlays

1. Import one reference shot. CAI shows usable tracks with a thumbnail, ID and observed coverage. Exclude extras with **Include** and leave unused assignments empty.
2. Import rigged GLB, glTF, FBX or VRM and select a character per included track. You can reuse a character. A model needs one upright humanoid armature bound to a mesh. Keep external buffers and textures next to a glTF file.
3. Choose **Generate animation**. The reference and interactive 3D preview share playback and scrubbing. Drag to orbit and scroll to zoom. Toggle rendered review or open the scene in Blender if the interactive viewport is unavailable.
4. Export the animated GLB, packed Blender scene, optional baked FBX or transparent MOV. **Send to CAI timeline** saves an MOV and puts it at the editor playhead on the selected video track. Keep the saved MOV with your project media. Save the 3D files before exiting CAI.

Under **Advanced**, seek to a mistaken ID switch, pick the two IDs and choose **Swap IDs from playhead**. Swap again at the end of a mistaken segment, if needed. Regenerate to apply the changes. The simultaneous candidate budget defaults to eight and can be adjusted before running detection again. The number of assignable models follows the tracks found.

For unusual bone names, load a JSON map keyed by performer ID. Each entry maps role names to Blender's exact bone names. For example, {"3":{"hips":"pelvis","leftupperarm":"UpperArm_L"}} sets two overrides on Track 3. The required roles are hips, leftupperarm, rightupperarm, leftforearm, rightforearm, leftthigh, rightthigh, leftshin and rightshin. Spine, chest, neck, head, leftfoot, rightfoot, lefthand and righthand are optional. VRM supplies its own mapping. Its expressions, constraints, VRM spring physics and MToon materials are outside this importer. For PMX/PMD, use Blender with [MMD Tools](https://github.com/MMD-Blender/blender_mmd_tools) to convert to rigged GLB or FBX first. Model-specific licenses still apply.

Use a fixed-camera shot with visible full bodies. The generated scene estimates placement from apparent size and screen position. A stationary-foot cue can adjust vertical placement. Long gaps hide characters. Occlusion, cuts, cropped bodies, stylized anatomy and similar-looking performers can fragment tracks or lower reconstruction quality. The separate motion-copy mode focuses on the body. Camera estimation and facial and finger details are available in Character Replacement.

[Engineering decisions and verification](3D_STUDIO_RESEARCH.md)
