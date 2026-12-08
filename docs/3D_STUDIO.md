# CAZY AI 3D Studio

Open **3D Studio** in the CAI menu bar. On first use choose **Set up local capture**, which uses 64-bit Python 3.11 and the Windows Python launcher to create an isolated environment and download Google's Heavy pose model. Install Blender 4.5 or newer separately. **Advanced > Locate Blender** can select a portable installation. Reference video, models and all inference stay on the PC.

1. Import one reference shot. CAI shows usable tracks with a thumbnail, ID and observed coverage. Exclude extras with **Include** and leave unused assignments empty.
2. Import rigged GLB, glTF, FBX or VRM and select a character per included track. You can reuse a character. A model needs one upright humanoid armature bound to a mesh. Keep external buffers and textures next to a glTF file.
3. Choose **Generate animation**. The reference and interactive 3D preview share playback and scrubbing. Drag to orbit and scroll to zoom. Toggle rendered review or open the scene in Blender if the interactive viewport is unavailable.
4. Export the animated GLB, packed Blender scene, optional baked FBX or transparent MOV. **Send to CAI timeline** saves an MOV and puts it at the editor playhead on the selected video track. Keep the saved MOV with your project media. Save the 3D files before exiting CAI.

Under **Advanced**, seek to a mistaken ID switch, pick the two IDs and choose **Swap IDs from playhead**. Swap again at the end of a mistaken segment, if needed. Regenerate to apply the changes. The simultaneous candidate budget defaults to eight and can be adjusted before running detection again. The number of assignable models follows the tracks found.

For unusual bone names, load a JSON map keyed by performer ID. Each entry maps role names to Blender's exact bone names. For example, {"3":{"hips":"pelvis","leftupperarm":"UpperArm_L"}} sets two overrides on Track 3. The required roles are hips, leftupperarm, rightupperarm, leftforearm, rightforearm, leftthigh, rightthigh, leftshin and rightshin. Spine, chest, neck, head, leftfoot, rightfoot, lefthand and righthand are optional. VRM supplies its own mapping. Its expressions, constraints, VRM spring physics and MToon materials are outside this importer. For PMX/PMD, use Blender with [MMD Tools](https://github.com/MMD-Blender/blender_mmd_tools) to convert to rigged GLB or FBX first. Model-specific licenses still apply.

Use a fixed-camera shot with visible full bodies. The generated scene estimates placement from apparent size and screen position. A stationary-foot cue can adjust vertical placement. Long gaps hide characters. Occlusion, cuts, cropped bodies, stylized anatomy and similar-looking performers can fragment tracks or lower reconstruction quality. Metric depth, moving-camera compensation, physical contact and collision solving, precise foot IK, facial expressions and articulated fingers remain outside this preview.

[Engineering decisions and verification](3D_STUDIO_RESEARCH.md)
