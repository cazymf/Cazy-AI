# Cazy AI roadmap

## 0.9 release checks

- [x] Integrate adaptive review, the finishing tools and the two-character workspace in the same editor.
- [x] Exercise the optional single-processor exclusion and verify child inheritance and reset in isolation.
- [x] Verify the combined Windows build, installer and updater on the stable channel. [v0.9.0](https://github.com/cazymf/Cazy-AI/releases/tag/v0.9.0) passed the installed checks.
- [ ] Exercise additional codecs and longer sessions on other devices and look for interruptions around costly edits.
- [ ] Expand rig coverage, contact diagnostics and secondary motion beyond the current paired actions.

## Contact, timing and direction

- [x] Propose locally, optionally use motion timing, review and undo an exchange.
- [x] Preview hit accents, protect recovery, synthesize Foley and leave unverified contact as a review note.
- [x] Check expressive channels, bounded rear accessories and rig refusal with PMX and PMD test data.
- [ ] Extend the measured movement vocabulary and monitor costume clearance on imported characters.

## Timeline cues

- [x] Turn hand-placed or Fight Studio markers into editable impact layers on a selected image or video. Check timing, spacing and undo from the designer.
- [x] Extend cue placement across a deliberate multi-clip selection while preserving independent trims and layer limits.

## Timeline responsiveness

- [x] Honor uninterrupted playback across retimed clips, prepare short reviews while paused and reuse unchanged video for mix edits.
- [x] Provide a reduced-cost playback option with separate paused and export fidelity.
- [x] Start Smooth from bounded picture and sound streams, reuse exact scrubs and measure startup and stalls. See [review checks](docs/PLAYBACK_REVIEW.md).
- [x] Expand rolling playback to segmented compositions and stress grouped inspector changes in dense edits.
- [x] Measure parked-frame adjustments after seeking among several filtered clips.
- [x] Check warmed range boundaries, overlapped layers, variable picture sizes and off-range media.
- [ ] Recheck the packaged rolling player and late-frame recovery with busy decoders.

## Fight Studio

Two-actor contact editing, pose previews, fixed and directed Blender output, local PMX/PMD selection and timeline marker handoff are integrated. Local outlines, timing cues and optional rig expression are in testing. Verify weapon spacing, fast evasive movement and short continuous scenes. Keep all imported assets optional.

## Highlights and action editing

The editor reliability checklist now has a combined local build. Named cue points, ranges and reversible highlight assembly are integrated. Q and W ripple trims and short delivery tests have joined the editing build. The [finishing preset](docs/FINISHING_PRESETS.md) workflow saves and reapplies the grade, mix and Quality Lab delivery recipe. Extend action editing with coordinated poses and contact timing. Keep playback and delivered frames measurable, including a fixed view for motion checks. Retain the existing playback, director, export and MMD workflows.

## Quality Lab delivery checks

The [short test render](docs/QUALITY_TEST_RENDER.md) prepares only the selected part of the edited timeline and keeps each result independently. Native / Duplicate now keeps exact half-frame ties for complete integer-rate timeline masters. The [delivery check](docs/QUALITY_TEST_RENDER.md#checking-delivery-cadence) compares every picture and audio window to a full render. Extend the same comparison to model-backed paths when available.

## Timeline source previews

Visible source filmstrips, variable-speed sampling and replacement invalidation are implemented. Single-frame edits, numeric offsets, linked media, reopening and native renders are covered at 24, 30, 60 and 120 fps. The synthetic preview marker now has explicit color encoding. Check both decoding paths on Windows and repeat the full suite. Complete merged Quality Lab, audio and preview regression checks before a stable build.

## Timeline command and file browser checks

Q/W trim to the playhead is implemented for unambiguous selected tracks and linked sections. Nonlinear native ramp seeks retain fractional source timing after an earlier off-grid trim. Keep the one-frame, mixed-layer, linked sound and keyboard focus regressions in release testing.

The linked-edit safety cases are covered by timeline-integrity. New timeline visuals must avoid blocking seeks or adding unbounded work to long sequences. Next verify visible-source changes, speed map sampling and automatic cache expiry, plus mixed media export and app recovery.

## Editor reliability pass

Start with the [editor audit](docs/EDITOR_AUDIT.md). Split-title timing is covered. Verify linked audio, timeline edits, seek accuracy, high-zoom playback, media browsing, speed controls, Quality Lab and the integrated export in one build. Preserve old project reads and run native graphics checks before delivery.

## Visual editing and defaults

[0.8.1](https://github.com/cazymf/Cazy-AI/releases/tag/v0.8.1) shipped thumbnails in the import chooser, paused frame seeking, continuous playhead dragging, preview-size changes during playback, live inspector feedback and scoped resets. The Windows installer and both update channels passed verification. See the [guide](docs/VISUAL_EDITING.md) and [measurements](DEVELOPMENT_LOG.md).

The development build now reuses source samples for supported paused effects and checks reordered AVC preroll. The [cold seek benchmark](docs/PAUSED_SEEK.md) measures first pictures and final effects separately, including a 55-second recording, variable-rate and rotated material, repeated shutter edits, overlapping tracks and Maximum. Next validate a multi-minute recording and the full edit below, with special attention to retiming and transitions that still take the independent file path.

The Fit sampler now keeps available detail through static zoom, crop, pan and point colour changes. Limited live playback also samples a fully covered matching-aspect pan directly. Eligible paused edits can use the bundled software filters without launching a separate process. The viewer retains two recent edits under one image budget, including different resolutions of each. See the [zoom and playback checks](docs/PAUSED_SEEK.md#pan-crop-and-colour-controls). The [indexed seeks](docs/PAUSED_SEEK.md#first-filter-and-indexed-scrubbing) now show one draft before a local grade, including cold filter startup. The [clipped speed curve regression](docs/PAUSED_SEEK.md#clipped-speed-curves) covers a failed first frame at a 211 ms trim. The [single-frame optical flow check](docs/PAUSED_SEEK.md#single-picture-optical-flow) now covers 19 edits. Sparse 0.10× holds now retain up to 250 ms of additional source history. The [animated zoom comparison](docs/PAUSED_SEEK.md#paused-colour-on-animated-clips) now covers 12 reopened edits and 1,500 decoded movie frames. Continue profiling longer edits with stacked layers and animated transparency.

[Complete SDR signalling](docs/COLOR_DELIVERY_CHECKS.md#native-delivery-and-playback-cache) now covers consistently declared BT.709 footage in standard delivery and playback caches. Next verify the monitor's CPU readback against the reference patches. Keep the unknown and mixed colour policies unchanged.

## Precision editing release

0.8.0 shipped the [updated workspace](docs/PRECISION_EDITING.md), fixes for the initial [33 regression cases](docs/EDITOR_QA_080.md), HDR source handling on SDR timelines and Character Replacement cut isolation. See the [delivery results](DEVELOPMENT_LOG.md).

## Next editing benchmark

1. Use a fixed 1080p60 action edit with an overlapping title, an eased 20% burst, a whip pan, two animated GPU layers and a trailing glass transition. Compare unrendered Auto, Native paused at project rate, and a pre-rendered range. Log input time, decoder PTS, the actual picture and cache state. The same short edit should reopen, seek and export without a timing change.
2. Reduce switch time on a cold effects-heavy seek. Check whether work before the active temporal window can be reused. Retain the last valid picture until the new frame arrives. Check invalidation after trim, effect adjustment, proxy refresh and same-path source replacement. Do not trade away the last frame or let an earlier job replace a newer seek.
3. Verify automatic preview sampling against a full export at 24, 30, 60 and variable source rates. Include cuts between frames, tiny clips, several audio tail lengths and a marker immediately outside each edit. Compare counted frames with visible frame content and audio timing.
4. Keep timeline cut suggestions on a separate development cycle. A local research scanner has controlled cut and flash fixtures. Independently test unseen footage, same-palette edits, pans, variable-rate timing and linked tracks. Require a review step before any split and one undo for the whole edit.

## Slow motion and speed ramp discoverability

An editor slowed a burst to 0.20×, returned to 1× and found no Video FX results for “slow” or “flow”. Both tools live under Edit. **Speed / Smooth slow motion** has a clip-level optical flow checkbox. **Advanced velocity curve** accepts source-time and speed pairs with an optional motion-compensated interpolation checkbox. The curve applies to source time in seconds, even on trimmed clips. Normal Quality Lab frame generation operates on the rendered timeline and cannot replace clip-level interpolation when frames have already been duplicated.

The current release links Video FX to speed commands, supports draggable source-time keys and per-clip RIFE, preserves linked audio and checks transforms near the end of a ramp. Read the [editing guide](docs/PRECISION_EDITING.md) for transition editing, impact recipes, scopes, title motion and multi-clip Paste attributes. Both the clean installer and the stable updater passed delivery checks.

The development build adds [local slow sections and interpolation across a selection](docs/PRECISION_EDITING.md#slowing-just-part-of-a-shot), precise source stepping and a bounded ramp thumbnail cache. Next compare optical flow with clip-level RIFE on licensed footage containing cut boundaries, fine foreground detail and occlusions. Keep rendered timing checks separate from judgments about artifacts.

## Clip audio automation

The development build includes [a gain graph and timed volume changes](docs/PRECISION_EDITING.md#making-room-for-an-impact-or-a-line-of-dialogue). Validate large compressed multichannel recordings and long sessions separately from the stereo pulse tests. Track-wide automation and automatic dialogue detection remain separate work.

## MMD Studio 0.7.0

Shipped workflow scope includes direct body VMD, single-performer capture, editable motion, model-supplied rigid body simulation, toon materials, camera framing, 60 fps and alpha rendering. Next validation targets are varied PMD stages, sustained hand tracking and acrobatic pose recovery.

## Character Replacement v0.5.5

Relative foreground depth, similarity camera registration, editable camera keys, shape keys and finger tracking for one assigned track. Next evaluate temporal consistency on longer footage and richer occlusion handling. Perspective camera reconstruction, metric depth and cloth remain open.

## Character Replacement beta v0.5.4

Single-performer compositing for fixed shots is in 3D Studio. Next evaluate moving camera registration, editable occlusion masks and temporal reconstruction on longer clips. Body capture does not infer face, fingers or cloth physics.

## Preview performance v0.5.3

Bounded filtered-frame caching, optional automatic CPU or NVIDIA proxies, paused effects preparation, adaptive sizing, stream diagnostics and subframe optical-flow blending. Next measure interactive latency on longer mixed projects and investigate precise presentation timestamps and a GPU compositor for additional effects.

Cazy AI is a native C++ and Qt editing workstation for Windows. The goal is to produce a finished video through the editor and eventually let an AI director operate the same editing tools.

Phases 1–3 advance together. Each editor milestone connects a timeline capability to its preview, effects, and export behavior. Phases 4–6 begin after the editing workstation is ready.

## Editor checkpoints

### v0.2.0 — First complete editing workflow

Import audio and video, trim, split, and reorder on a single track, adjust clip speed and volume, apply warm or monochrome looks, preview the sequence, and save or reopen a project. Export was fixed at 1080p/30 H.264/AAC MP4, with NVIDIA hardware encoding and a software fallback.

### v0.3.0 — Multitrack editing and shared rendering

- Video, audio, and still-image import, with overlapping tracks, gaps, drag placement, snapping, edge trimming, split, track-local ripple delete, and undo/redo. Projects from v0.1 and v0.2 open in the newer editor.
- Clip volume, pan, and audio fades, plus separate track and master gain in the mixer.
- Titles, transform keyframes, crop, basic color adjustments, rectangle and ellipse masks, blend modes, motion blur, and a small effects library. Transition presets include Cross dissolve, Slide from right, and Fade out / in. Point tracking can move an overlapping title or clip on a higher track.
- Adaptive 480p preview sections use the same composition pipeline as export and prepare upcoming sections during playback. Preview can pause while a section renders. Compatible layers can composite on NVIDIA CUDA, and NVENC can encode the output. Software paths cover unsupported operations or hardware. Export is H.264/AAC MP4 with 720p through 4K, frame rate up to 60 fps, and quality options.

The v0.3.1 maintenance patch keeps new projects and cache files beside a relocated installation using the `CazyAI/App` layout.

## Phases 1–3 — Editing workstation

The complete creative-engine backlog and verification status live in [FX_MASTER_CATALOG.md](FX_MASTER_CATALOG.md). Research and license decisions live in [THIRD_PARTY_CATALOG.md](THIRD_PARTY_CATALOG.md). Extend the shared renderer and action registry together. Use the packaged FFmpeg filter inventory first, then evaluate reusable effect ecosystems against preview/export parity, Windows support, GPU performance and redistribution terms.

| Phase | Remaining work | Finish criteria |
| --- | --- | --- |
| **1. Native Editing Engine** | Refine frame-accurate navigation and trimming, multi-clip operations, linked audio/video sync, and ripple behavior across tracks. Improve source relinking and editing long projects. | A mixed-media project can be assembled, revised, saved, reopened, and exported with cuts, gaps, audio sync, and undo history behaving predictably during editing. |
| **2. GPU Rendering Engine** | Reduce waits on multilayer previews and heavy footage. Extend GPU coverage for effects and blends, improve decode and cache use, and broaden export and color controls. | Stress-test sustained preview and export on representative layered projects. Verify visible composition, timing, and audio against the preview, and verify software fallback when acceleration is unavailable. |
| **3. Effects Library** | Expand transitions, text and overlays, grading, masks, blend modes, and shader effects. Improve motion blur controls and add more robust tracking with correction when a point is lost. | Build and reopen a sequence that combines transitions, grades, animated layers, masks, and a tracked overlay, then verify those edits survive preview and export. |

The next combined milestone is a longer editing workflow with linked audio and video, layered effects, and a preview that stays responsive as the sequence changes. The editor is ready for AI integration when the three finish criteria hold together on the same kinds of projects.

## Phases 4–6 — AI Director

| Phase | Scope | Finish criteria |
| --- | --- | --- |
| **4. AI Action Engine** | Give AI programmatic access to timeline, effects, audio, project, and render commands. Validate targets and values, surface the proposed edits, and apply accepted changes through undoable operations. | A saved project can replay the same validated edit actions with the same result, and a user can inspect or undo those actions in the editor. |
| **5. Cazy Intelligence** | Add scene recognition, beat synchronization, automatic edit suggestions, and natural-language commands through the action engine. | A user request can produce a reviewable sequence of cuts and beat-aligned choices from real footage that the user can adjust in the editor. |
| **6. Autonomous Editing** | Let the director plan an edit, execute it, review the resulting sequence, revise the project, and render the finished video. | A request such as “Turn this gameplay into a cinematic edit” produces an editable project and a finished render, with the edit history available for review and revision. |

## Storage infrastructure

The dual-drive layout, migration status and remaining resource-management work are tracked in [STORAGE_ARCHITECTURE.md](STORAGE_ARCHITECTURE.md). It supports the creative-engine roadmap without replacing it.

## Experimental testing pause

The verified private test build is documented in [EXPERIMENTAL_RELEASE.md](EXPERIMENTAL_RELEASE.md). Major feature development is paused for hands-on testing. Resume from the feedback and the existing FX catalog after the user requests further development.

## Editing copilot priority

Feature work resumed after the experimental checkpoint. Finish scoped, undoable natural-language edits first. Then connect source-audio analysis and editable beat markers to cuts, sync, transitions, and effect timing. Build smooth retiming and interpolation into the shared renderer before adding beat-aware speed commands. Integrate local transcription and editable timed lyrics, then expand typography controls and word and character animation. Continue to track full FX coverage and defer autonomous montage planning and refinement until these individual commands work reliably.

## Studio manual editing migration

The [Studio parity inventory](CAZY_STUDIO_PARITY.md) tracks the released Studio features against the Qt editor. Quality Lab is the first migration milestone, followed by project canvas and project/template compatibility, direct preview editing, audio workflows, and remaining FX and rendering parity. An experimental install follows verified parity. The unfinished local vision pipeline remains in the creative engine plan.

The development preview now has Studio Visual FX, Vector Motion, editable templates, direct preview framing, audio waveforms and gameplay audio relink. Quality Lab keeps the pinned processing code and has verified local RIFE, Real-ESRGAN and RealBasicVSR paths. Finish the exact Studio Standard, NVIDIA Fast and Ultra editor render recipes and the separate analysis, Creative Lab and music workflows listed in the parity inventory. The optional EGVSR adapter and broader verification remain tracked there. The private experimental.2 edition is installed for preliminary testing. Resume Copilot and multimodal development while tracking remaining Studio parity separately. Prioritize conversational execution and correction, local footage understanding, audio and beat edits, continuous retiming, and word-timed typography.

## Copilot velocity and lyrics

The private experimental.3 build delivers continuous speed ramps, automatic beat and bass-hit detection for ramps, CPU motion-compensated interpolation and dense vector blur, local word-timed lyrics, kinetic typography, reference-guided character review and sampled gameplay action detection. [Experimental release notes](EXPERIMENTAL_RELEASE.md)

Next, review the user's hands-on results. Remaining priorities include faster motion processing, an interactive velocity graph, independently referenced character validation, continuous subject tracking, timed lyric-file import and text correction, and musical-drop detection beyond bass onsets. The master catalog continues to track the rest of the creative engine.

## Manual editing and gameplay review

The editor has the released Studio shortcut defaults, configurable bindings, grouped clipboard and selection operations, adjustable playback quality and full-resolution paused inspection. Director supports an adaptive source scan, party continuity across transient HUD loss and source-frame confirmation of gameplay markers before beat alignment.

Next, validate more HUD sizes and languages, additional reference portraits and Abyss rotations. Extend action timing beyond the tested footage and evaluate stronger compatible local vision models. The usability audit tracks remaining Studio-specific behaviors and export recipes.

## Primary installer and channels

The supported personal installation is G:/CazyAI/App with one Cazy AI shortcut. Ship experimental and stable updates through the same registered product. Verify the first higher-version prerelease end to end when it becomes available and test rollback restoration. Permanent projects and shared resources remain outside the application directory.

## Playback and workspace stabilization

Prioritize continuous preview playback and a 60-second real-media verification run before expanding the effect catalog. Complete the resource browser, dock layout presets, clip drops and conservative automatic editing workflows. Keep Quality Lab and the registered G:/CazyAI/App installation independent of preview experiments.

## Manual editing priority

AI Director development is paused. Preserve the existing Director features and Quality Lab. The current render-ahead option avoids decoder switches after preparation. Next, measure startup and video and audio delivery on real gameplay, then develop a persistent transport with bounded preroll and cancellation for obsolete scrubs. Keep the full manual workspace, effect and timeline usability work in scope while leaving the effect catalog unchanged.

## Visual preset browsing

Video FX, transitions, title styles, generators and profiles now have searchable cached preview grids. Additional preset authoring controls, hover animation and cut-point-specific transition drop targeting remain separate work.

## VEGAS manual workflow audit

See VEGAS_MANUAL_PARITY.md for the current implementation status. Prioritize bounded-startup continuous playback, timeline interaction regressions, track controls and linked source events. Advance graph editing, audio automation and workspace improvements after these core paths are verified.
- Measure live multitrack decoder timing across more codecs, devices and cut densities. Expand verified effect coverage, make expensive range caches reusable, and validate end-to-end synchronization before closing the playback milestone.

## Stable v0.3.2 checkpoint

Direct playback for supported multitrack edits and selected-clip time-range export are included. Remaining playback work includes sample-accurate mixing, frame-perfect timing, and fast handoffs between live and rendered ranges. Titles, velocity curves, transitions and most effects use rendered previews. See VEGAS_MANUAL_PARITY.md for the remaining manual editing work.

## v0.4.4 timeline selection and export workflow

Quality Lab is the primary export interface with a dedicated top-level menu. Timeline time-range handles and upper-band movement connect one visible range to playback, looping, Shift+B and Quality Lab export. Verify mouse interaction and export routing in Windows CI before release. Continue gathering manual editing feedback after this scoped release.

## v0.4.5 audio continuity and AI dependencies

Normalize two-channel audio before timeline mixing to tolerate mid-stream AAC speaker-label changes without resetting audio/video clocks. Share safe index-based stereo decoding with waveform, beat and lyric analysis. Verify channel separation, source offsets, tempo and duration before release. Local vision and instruction models are now downloaded; full reference-style planning and automatic visual correction remain a separate milestone.

## Reference-guided lyric workflow

The scoped Director workflow analyzes a single attached local video for typography, transcribes selected timeline audio locally and proposes editable word titles. Style matching is an estimate from sampled frames, reviewed before Apply. Exact reference reconstruction, continuous tracking, automatic text correction/forced alignment and inferred per-character animation remain separate work. Preserve the existing timeline and apply new lyrics through one undo step. Verify real-media behavior and Windows release checks before promotion.

## Next editor completion milestones (December 2026)

- v0.4.7 scope: empty-space box selection, additive selection and group movement; visible draggable fade handles with linked A/V and undo; rendered previews spanning short lyric boundaries.
- Next playback work: bounded recent-range cache, longer-project stress testing, proxy management and clearer background preparation status.
- Next timeline work: dedicated slip/slide and ripple tools, trim feedback and configurable familiar shortcuts.
- Following milestones: graph editor for animated properties; audio envelopes and metering; caption timing/correction workspace; autosave/recovery and source relinking; coordinated finishing/export workspace.
- These are incremental milestones. v0.4.7 does not mark the complete workstation or autonomous editing phases finished.

### v0.4.8 checkpoint

Recent preview reuse, periodic recovery and manual missing-media relinking are implemented. Longer layered playback verification, proxy management, background preparation feedback, advanced trim tools, graph editing, audio automation, lyric correction and final review remain open.

### v0.4.9 checkpoint

Manual lyric text/timing correction and phrase shifts are available in one dialog, with a waveform reference. Source slip is available for fixed-speed media with known source length, including linked events. Slide, ripple trim and deeper waveform editing remain open.

### v0.4.10 checkpoint

Added slide and ripple end trim for supported cuts, a transform graph with table editing, preview preparation percentages and Quality Lab range review. Editable proxy storage, audio envelopes and meters, automatic lyric alignment, drag curve editing and more codec coverage remain open.

### v0.4.11 checkpoint

Session proxies, per-clip audio gain envelopes, preview/live audio meters and reviewed transcript-based lyrics alignment are implemented. Remaining refinements include persistent proxy management, direct curve dragging, track-level gain automation, phoneme-level alignment and more dense real-media playback testing.

### Director roadmap

Reviewed project drafts and outcome counts are implemented. Next benchmark character/action grounding and lyric onset errors on labelled footage, followed by reference-style scoring and preference learning.

## 3D Studio preview

Body capture, multi-character rig assignment and timed ID correction are implemented. Next evaluate moving cameras, occlusion, stylized footage and performance beyond two performers. Compare world-space reconstruction and foot IK on permissioned contact footage. [Engineering record](docs/3D_STUDIO_RESEARCH.md)


## Native motion graphics and compositing

The goal is to create and revise character motion, camera motion, impact effects and other compositions inside CAI with editable project data. The existing editor, renderer, transform graph and 3D Studio provide the starting point.

1. **Animation curves:** Directly drag transform keys in the graph, then implement editable easing and tangent handles. Require identical preview and export curves, persistence, and preservation through trimming and splitting.
2. **Layer hierarchy and nested compositions:** Introduce stable layer IDs, parent transforms, composition time and cycle detection. Verify save/reopen, undo, preview and nested export.
3. **Shape layers and masks:** Editable vector paths, strokes, fills, path animation, mask keyframes and tracked masks. Verify alpha compositing and render parity.
4. **3D scene editing:** Integrate the existing rigged 3D Studio scene with editable scene objects, cameras, lighting and skeletal keys. Keep imported assets and generated animations editable.
5. **Procedural animation and particles:** Bounded deterministic expressions, seeded particle systems, editable emitters and time-remapping/motion blur.
6. **AI-directed compositions:** Generate validated editable scene and animation data, review and revise specific layers, and verify a complete original fight composition from a saved CAI project.

Each stage requires a real editable project fixture and matching rendered output before publication.

### v0.5.0 composition checkpoint

Integrated the initial 2D scene workspace, easing, layer hierarchy, shapes, masks, procedural particles, local AI generation and 3D scene edits. Remaining scope and validation are documented in DEVELOPMENT_LOG.md.

v0.5.1 adds direct polygon and manual roto mask vertex editing in Composition Studio, including parent-aware coordinates and key insertion. Automatic subject extraction and fully editable nested timeline rendering remain open.

## Montage Replicator

The workspace supports reference analysis, reusable Edit DNA, manual shot and title corrections, an editable timeline, and rendered comparisons. Further work includes separating baked motion from editor transforms and improving transition classification, semantic matching, and stylized text recognition.

## Anime action workflow

The first stage is optional RTMW pose review in MMD Studio. Next steps are editable pose anchors, within-shot point tracking, contact constraints and optional motion in-betweening. The benchmark needs labeled joints and contact frames to evaluate those stages.
