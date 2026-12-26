# Changelog

## v0.9.0 · Smooth playback and Fight Studio

- Choose **Smooth** above the viewer to start with the first pictures while the next sections load. Check a speed ramp with the real mix, seek into a prepared section and change audio without discarding matching picture data. New installs start on Smooth and upgrades keep previous settings. See [playback details](docs/PLAYBACK_REVIEW.md).
- Smooth trades detail for continuity. It can step from 720p to about 240p on complex sequences, approximate RIFE and optical flow with blends, and skip Studio finishing and vector shutter. Use Maximum when paused or Full FX for closer review. Some sources, unsupported edits and heavy effects still require preparation. Export keeps the requested quality.
- Adjust waveform gain and watch stereo levels, identify shots by their filmstrips, mark moments during playback, trim at the playhead with Q and W, and apply a [finishing preset](docs/FINISHING_PRESETS.md) in one undoable edit. Check a [short Quality Lab render](docs/QUALITY_TEST_RENDER.md) before committing to a long export.
- Improve timing at cuts, grouped transforms, ramps, title trims, crop, transitions, silent tracks and source replacements. Correct cadence through Quality Lab, color signaling and sparse optical-flow holds. Guard the audio meter during shutdown.
- Create an editable exchange in **Studios → Fight Studio**. Edit moves, hand targets and reactions. Inspect reach and footwork with a fixed camera. Direct a take with animated environments, held impacts, trails, fragments, camera cues and generated Foley. Send a verified movie and optional markers to the timeline. See [Fight Studio](docs/FIGHT_STUDIO.md) for supported rigs, local Blender setup and optional local direction. Plans use a bounded vocabulary of paired actions. Review contact and costume clearance for each rig.
- **Settings > Processor compatibility** can skip one logical processor on restart when independent diagnostics identify a recurring problem. Default scheduling stays unchanged unless you opt in. See [compatibility and reset](docs/UPDATE_SAFETY.md#processor-compatibility).
- Protect saves, recovery and updater settings. Keep an original copy for older editors. Projects with markers, embedded finishing recipes or retained timing for trimmed titles use schema 5. Other edits stay on schema 4. See [update and rollback notes](docs/UPDATE_SAFETY.md).

## v0.8.1 · Visual import and responsive editing

- Choose clips by picture in **Import media**. Start with large thumbnails, right-click to change sizes or switch to Details, and use Ctrl + wheel to zoom the grid.
- Jump to a timeline frame without preparing a whole playback segment. Superseded requests are discarded. Demanding effects can show an initial picture while the final view finishes. Supported NVIDIA systems can build a temporary seek cache for slow recordings.
- Drag the red playhead handle or the viewer slider to scrub. Fast pointer movements share the decoder so the picture can keep changing. Releasing the mouse requests the exact stop.
- Change paused and playing resolution from the same selector. An independent pause override is visible in the selector. Scale and other valid inspector edits refresh while paused. Multi-track playback waits for the initial picture before starting the clock.
- Reset a value, a section, a clip or a group of app preferences. Revert returns to the applied clip. **Reset Motion** returns to 100% scale. The app-wide command preserves media, folders, favorites, saved presets and projects.
- Improved paused frame selection at half-frame boundaries and variable-rate holds, crop detail, phone display orientation and wide-gamut warnings. See [how to use the new controls and when refinement takes time](docs/VISUAL_EDITING.md).

## v0.8.0 · Precision editing

- Find commands with **Ctrl+Shift+P**, toggle **F11** to focus on the picture, filter media, and locate every use of a source on the timeline. The redesigned workspace leaves more room for the viewer.
- Search **slow**, **flow** or **RIFE** in Video FX. Place a 20% burst, drag speed keys and choose interpolation on the clip. Move linked audio with ripple or review overlaps first. The separate RIFE runtime is optional.
- Preview a transition on hover, edit the overlap and choose from nine additional styles. Use Impact designer for editable zoom, shake, glow, manga lines and shock rings on a single frame or on detected beats. Some layers need OpenCL.
- Use **Ctrl+Shift+V** to copy selected attributes to multiple clips. Keep the destination timing or scale the keys to fit. Pick a center directly on the layer input, compare effects with the original, check four color scopes and edit title text without losing custom keys.
- Fixed wrong paused frames, black flashes between media, stale thumbnails, repeated frames during stacked GPU processing and empty or short Quality Lab exports. Preview decoder changes can briefly retain the last picture. Preset lookup on a timeline skips the temporary render. Older media filters have a separate, optional installer.
- Convert supported PQ and HLG clips to SDR for both proxy playback and timeline export. At normal speed audio bypasses the time stretcher, keeping short sounds and the ends of clips in place.
- New Character Replacement captures reset motion and background history at strong visual cuts. Review the source and output around uncertain cuts.
- Fixed a final-frame loss when combining Ultra, RIFE and Anime / Vibrant. Short trims keep the last in-range picture before the cut.

[Editing guide, requirements and limits](docs/PRECISION_EDITING.md) · [Regression checks](docs/EDITOR_QA_080.md) · [All release notes](https://github.com/cazymf/Cazy-AI/releases)

## v0.5.5 - Character Replacement tracking

- See an early performer thumbnail, capture counts and rig coverage.
- Automatically preserve estimated foreground regions, track pan, zoom and roll, and animate compatible facial controls and articulated fingers. Advanced switches let you disable each stage.
- On an existing installation run Set up local capture once to add the new models.

## v0.5.4 - Character Replacement beta

- Choose Character Replacement inside 3D Studio to replace one dancer in a fixed shot with a rigged model. Review the composite, save MP4 with source audio and send to the timeline.
- Advanced includes mask padding, bottom foreground preservation and the existing timed ID corrections. Standard motion copy and transparent export remain available.

## v0.5.3 - Preview performance

- Playback can prepare effects while paused, build temporary proxies automatically and display stream FPS, estimated frame gaps, filtered image memory, cache hits and NVIDIA VRAM where available.
- Auto quality can step down to a 480-pixel long edge under load. Normal hardware preview encoding uses the faster NVENC p3 preset.
- Optical flow with clip frame blending now uses intermediate samples for eligible full renders through 60 FPS. See [preview controls](docs/PREVIEW.md).

## v0.5.2 — Preview playback

- Hide the Windows console for timeline source probes.
- Delay rebuilding a paused preview during rapid Play and Stop clicks.
- Set up 3D Studio capture dependencies on the configured primary storage drive and keep existing runtimes usable.

## v0.4.19 - CAZY AI 3D Studio preview

- Import a video into a dedicated animation workspace, review detected performers and assign rigged characters.
- Generate one synchronized 3D scene, correct track IDs, preview it interactively and export animated GLB, Blender, FBX or transparent MOV.
- Send transparent renders directly to the CAI timeline. Initial capture is for visible full bodies in a single shot. See the [workspace guide](docs/3D_STUDIO.md).

## v0.4.18 - In-app update downloads

- Help > Check for updates downloads available updates inside CAI and asks before closing the editor to install.

## v0.4.17 - Quality Lab render bounds

- Full timeline exports begin at the first timeline event and preserve the spacing between edits.

## v0.4.16 - Stable updater recovery

- Check stable release metadata through GitHub release assets if the GitHub API is unavailable. Installer size and SHA-256 verification still apply.

## v0.4.15 - Update recovery

- Fall back to the latest stable release if the experimental release list cannot be fetched or parsed. Preserve installer SHA-256 and size verification.
- Include HTTP status and API rate-limit context in update errors, with a direct releases-page action in the error dialog and Help menu.

## v0.4.14 - Explicit timeline export scope and canvas framing

- Quality Lab defaults to the full edited timeline, with an explicit option for marked ranges or selected events. Prevent double trimming and never delete an original source when replacing a generated timeline master.
- Make canvas move and zoom controls discoverable and keep framing active when selecting another video or title outside the playhead.
- Extend timeline export scope smoke coverage.

## v0.4.13 - Title generator and Director context fixes

- Right-click a title event to open the four-tab title generator: Edit, Placement, Properties and Effects. Edit text, typography, position, scale, colors, opacity, shadow, glow and shear with a draggable preview.
- Add quoted text overlays directly through Director without invoking the local model. Large model-planned projects prioritize the selected clip and nearby events while preserving original clip indexes.
- Add eight fixed-strength color and stylization looks to the shared creative registry.

## v0.4.12 - Reviewed Director drafts

- Director proposals for model edits, lyric placement, visual keep ranges and velocity changes now show the resulting event count and duration. Apply commits the reviewed project in one undo step.

## v0.4.11 - Audio envelopes, proxies and lyric timing alignment

- Edit source-time gain points, preview them and render the same envelope through Quality Lab. The mixer shows playback and live track peaks.
- Create lower-resolution preview copies for selected video sources from Playback. They are available during the editing session and timeline exports use the original media.
- Match selected lyric rows to local vocal timestamps and review the proposed timing changes before applying. Unmatched words keep their existing timing.
- Bound the number of expensive blend layers evaluated together in preview render windows.

## v0.4.10 - Trim tools, transform graph and export review

- Slide a clip between touching neighbors or ripple-trim a clip end by project frames. The editor checks source handles and linked tracks before applying an undoable edit.
- Edit transform key values in a table with a live graph for position, scale, rotation and opacity.
- Show preview preparation progress once the renderer reports it. Quality Lab displays the edited range and source canvas and reports missing media before starting a timeline master.

## v0.4.9 - Title timing and source slip

- Edit lyric text and title start/end times together, seek the existing title and waveform timeline, and shift selected rows by an offset. Apply all changes in one undo step.
- Slip fixed-speed source media in project-frame increments. Linked audio and video use the same source offset.

## v0.4.8 - Preview reuse and project recovery

- Reuse recently rendered timeline previews when scrubbing or replaying. Project edits invalidate old previews.
- Recover periodic autosaves from the File menu. Recovery opens a separate unsaved project.
- Locate missing sources from the File menu and update matching timeline clips and media library entries in a single undo step.

## v0.4.7 - Timeline selection and fades

- Drag empty timeline space to box-select events. Ctrl/Shift adds events; drag a selected event to move the selection together. Escape cancels the selection gesture.
- Drag the small top-edge fade handles to set event fade in/out. Matching linked audio/video fades move together, with undo/redo and saved-project persistence.
- Keep rendered preview windows spanning short title events instead of forcing a new preview at every lyric boundary. Existing live playback and shared export composition remain in use.

## v0.4.6 - Reference-guided lyrics

- Attach one example video and ask Director to add lyrics like the reference. The local vision model estimates font category, capitalization, size, placement and Normal/Difference blending from decoded frames and enlarged lettering details.
- Transcribe the selected timeline audio with local Demucs/Whisper, then review and apply editable word titles in one undo step. Preserve existing cuts, speed changes, audio and effects.
- Added Difference blending to the shared preview/export path and clip inspector. Sparse reference frames guide appearance; exact motion reconstruction and perfect transcription are not claimed.
- Reuses installed local models. No model weights or additional AI runtime are bundled.

## v0.4.5 — Continuous stereo decoding

- Fix exports failing when AAC speaker labels change mid-stream despite retaining two audio channels.
- Prepare bounded, continuous stereo audio before mixing, preserving channel order, retiming and output duration.
- Apply index-based stereo decoding to waveform, beat and lyric analysis. Mono and multichannel downmix behavior is unchanged.


## v0.4.4 — Timeline range handles and Quality Lab export

- Double-click a clip, then drag the highlighted ruler range handles across other cuts. Drag its upper band to move the whole range.
- Updated time ranges drive playback, looping, Shift+B pre-render and Quality Lab export.
- Quality Lab has its own top-level menu and is the main Export / Render interface for the export button, File menu, Ctrl+E and Ctrl+L.


## v0.4.2 — Edited timeline Quality Lab and render completion

- Ctrl+L opens the edited timeline workflow by default, with the selected clip time range selected when available. Original-footage Quality Lab remains an explicit separate workspace action.
- Quality Lab identifies original footage versus an edited timeline snapshot, including a reminder to prepare a new snapshot after edits. Project Visual FX are not applied a second time to a composited master.
- Timeline export, neural timeline export, Quality Lab video and sample renders offer Open output folder, Play video, and Close after successful delivery. Temporary caches do not trigger completion pop-ups.
- Regression test checks selected slow-motion timeline master duration against source trim duration (25% playback speed).

## v0.4.1 — Render and playback reliability

- Persistent Shift+B progress below the preview, including stage, percentage, elapsed time, estimated remaining time and cancellation. Ready and failure states remain visible.
- Play during pre-render resumes the selected range when ready; cached media can be used for shorter selected ranges, and edited clip timing updates the selected range. Expensive motion processing uses shorter automatic playback batches.
- Configurable Render RAM protection defaults to 48 GiB on a 64 GiB PC. Native export, automatic preview, Shift+B and Quality Lab workers check total physical memory and stop on pressure; Windows job limits also protect worker processes and their descendants when available. This is a best-effort threshold, not a hard cap on other applications.
- Actual optical-flow/retiming and vector-motion frame progress, stage-aware display and approximate ETA in render progress bars. Motion processing stops if no frames are reported for five minutes. FFmpeg retiming and OpenCV use bounded thread counts.
- Quality Lab keeps ETA alongside progress and displays terminal failures rather than leaving an indefinite rendering state. Unknown or stale estimates are explicitly marked as estimating.
- RealBasicVSR uses a shorter temporal inference sequence (2 frames) to reduce peak memory. This can change temporal output; the model is not silently replaced. Full-resolution inference can still exceed available RAM/VRAM; actual hardware verification remains necessary.

## v0.4.0 — Studio Quality Update

- Simplified clip speed controls with natural slow motion, optical-flow interpolation and vector shutter presets. Ctrl-drag right slows and stretches; left speeds up and compresses, including linked audio.
- Double-click selects a clip time range for playback; multi-selection supports group ranges. Frame-step buttons repeat while held.
- Shift+B pre-renders selected ranges at project resolution and FPS using the native encoder fallback chain, reuses cached composite preview media, marks cached ranges in green, and invalidates the session cache after edits.
- Project properties include Video/Canvas tabs, custom dimensions, FPS and saved/deletable templates. Normal editing does not require TikTok Auto Fill.
- Timeline export supports Studio HQ encoding, lossless multi-window assembly, NVIDIA/CPU, Real-ESRGAN Anime/General and RIFE + Anime via the original Quality Lab worker. Neural export uses an intermediate quality-12 timeline master; optional addons are required.
- Full timeline master can be opened in Quality Lab. Quality inspector, automatic recipe persistence, trim toggle, recipe display, preset deletion, and managed RIFE/Real-ESRGAN setup are available.
- Export settings can be saved without rendering; file-size estimates for target-bitrate profiles, progress and approximate ETA are shown.
- Original Studio standalone tools are bundled as separate Python/Tk windows: AutoDirector/Abyss Full Run, Creative Lab (montage, thumbnails, music sync), Highlight Finder and Music Hunter. Local Python/Tk, Pillow and tool-specific dependencies remain required; native Qt replacements are not claimed.
- Existing projects and releases are retained. Exact timeline pixel parity, GPU performance, and optional AI/OCR/music tools require real-hardware and dependency-specific verification.

## v0.3.7

- Portrait export offers Fit, Fill/Crop, and Studio-style Auto Fill with a blurred background. Content-only export skips leading empty timeline space by default when present.
- Ctrl-drag horizontally changes video and audio speed, preserves linked timing, and supports undo.
- Preview controls offer Studio Filters, one-click TikTok Auto Fill, and reusable named editing templates.
- Studio HQ export uses Lanczos scaling; Quality Lab includes an interactive still-frame comparison.
- Existing rendering presets and earlier releases are retained. Full neural timeline rendering and hardware-specific visual parity remain unverified.

## v0.3.2

Stable promotion of experimental.11. The existing v0.3.1 release remains available.

- Play compatible multitrack edits directly from original media, including separate music, reordered cuts, transforms, opacity, mirror and flip.
- Export the entire timeline, a marked range or the selected clips’ time span.
- Includes the existing visual preset browser, keyframes, Quality Lab, local AI Director and configurable storage.
- Titles, velocity curves, transitions and most effects still require rendered previews. Frame-perfect playback and sample-accurate mixing remain open.

### Installation

Windows 10 or 11 x64 with current graphics drivers. NVIDIA acceleration is optional where supported. Local AI and optional Quality Lab models require their own compatible runtimes and weights.

Run `CazyAI-Setup.exe`. The per-user setup bundles the required editing runtime and media tools. It reuses the registered install folder on upgrades. Keep projects, source media and reusable resources in their existing storage locations. Existing users can also use **Help → Check for updates**. Compare the installer hash with `CazyAI-Setup.exe.sha256` using Windows `Get-FileHash`.

## v0.3.3

- Fixed Play after clicking inside a timeline event.
- Video placement separates embedded audio into a linked waveform event. Use **Edit → Unlink gameplay events** for independent editing or **Edit → Detach gameplay audio** for an existing event.
