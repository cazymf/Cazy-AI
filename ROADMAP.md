# Cazy AI roadmap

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

Editable continuous velocity curves and reviewable nearest-beat ramps share source timing across the timeline, preview, and export. Next, add motion-compensated interpolation and motion blur specifically for retimed video, enable beat analysis from the ramp command, then integrate local vocal separation and word-timed transcription. Build editable kinetic lyric layers, add prompt controls for typography, and validate reference-guided character and gameplay action recognition on supplied media before packaging a new experimental edition.

Motion-compensated retiming and a vector shutter now share the timeline renderer. Director can separate vocals locally, transcribe timed words and propose editable title clips. Next, add manual timed lyric import, typography styles and staged per-character animation, then improve character and gameplay action recognition and measure it against real footage.
