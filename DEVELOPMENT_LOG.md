# Development log

Updated December 3, 2026.

## Current checkpoint

Development continues on `development`. The latest stable updater release is v0.3.1, published from merge commit `73dc8435072cc0eb29932d0a6a43467fd54b91cb`. The v0.3.0 release from commit `2d4cb18be055b993128d8c3309fdd03238d3c5a4` remains intact. [v0.3.1 release](https://github.com/cazymf/Cazy-AI/releases/tag/v0.3.1) [v0.3.0 release](https://github.com/cazymf/Cazy-AI/releases/tag/v0.3.0)

## Completed

- v0.2 established single-track editing, trim and split, clip speed and volume, source preview, project save and reopen, and H.264 export.
- v0.3 adds multiple video and audio tracks, overlapping clips and gaps, snapping, edge trimming, track-local ripple delete, and undo and redo. Projects from v0.1 and v0.2 open in the new model.
- The shared renderer handles titles, still images, transforms and keyframes, point tracking, crop, masks, blend modes, color, preset effects, and three transitions. Track and master volume join the per-clip audio controls. Trims and splits preserve active fades.
- The timeline renders 480p preview segments and prepares the next segment during playback. MP4 export offers settings up to 4K and 60 fps, with NVIDIA compositing and encoding where supported and a software fallback.
- The updater preserves the install directory on another drive. An upgrade reuses matching media tools after hash verification. Setup fetches the pinned upstream package when tools are missing or damaged.
- The checkpoint rules and remaining plan live in this repository. The Windows workflow builds `development` and pull requests into `main`. Only a successful build on `main` can publish a stable update.
- The v0.3.1 patch resolves the relocated app directory before choosing writable storage. A regression test verifies that the cache and new-projects folders are created beside the app on the same drive.

## Modified files

| Area | Files |
|---|---|
| Editor and timeline | `src/main.cpp`, `src/edit_clip.h`, `src/edit_project.*`, `src/edit_commands.*`, `src/timeline_view.*`, `src/clip_inspector.*` |
| Preview, rendering, and storage | `src/video_export.*`, `src/preview_monitor.*`, `src/sequence_preview.*`, `src/motion_tracking.*`, `src/storage_paths.*`, `src/updater.cpp` |
| Build and packaging | `CMakeLists.txt`, `installer/CazyAI.iss`, `scripts/stage-ffmpeg.ps1`, `.github/workflows/windows-release.yml`, `THIRD_PARTY.md`, `README.md` |
| Checkpoint system | `AGENTS.md`, `DEVELOPMENT_LOG.md`, `ROADMAP.md`, `.gitignore`, and the split Windows build and publish jobs |
| v0.3.1 storage patch | `src/storage_paths.cpp`, `tests/storage_paths_test.cpp`, `CMakeLists.txt`, `README.md` |

## Build status

- Local MSVC Release compilation and startup passed. Windows integration tests covered import, trimming, splitting, transitions, undo and redo, project reopen, layered preview, and H.264/AAC export.
- Renderer tests passed for CUDA composition and NVENC on an RTX 4080, software encoding, and multi-window export. Targeted tests covered fade continuity and preview handoff.
- Isolated installer tests passed for fresh install, verification failure, damaged-tool repair, and upgrade into the existing directory with a clean environment.
- v0.3.0 passed the GitHub release workflow. Local v0.3.1 MSVC Release compilation and both CTest checks, startup and relocated storage, passed.
- The first development checkpoint and the v0.3.1 pull request both passed Windows CI. Both runs skipped the stable publishing job. [Development build](https://github.com/cazymf/Cazy-AI/actions/runs/47125956036) [Pull-request build](https://github.com/cazymf/Cazy-AI/actions/runs/47126251121)
- The v0.3.1 release workflow passed both the build and publishing jobs. The updater downloaded and verified the public v0.3.1 asset in a cache on the secondary drive. The v0.3.0 release asset retained its original SHA-256. [Passing v0.3.1 release workflow](https://github.com/cazymf/Cazy-AI/actions/runs/47126848297)

## Known limitations

- v0.3.0 can use the Windows default cache and projects location after a relocation. The v0.3.1 patch fixes this for the `CazyAI/App` installation layout. The installer preserves the registered app location in both versions.
- Complex transforms and effects can fall back to CPU compositing. Preview can pause if a new segment is still rendering.
- The current FX library has presets and basic point tracking. A general shader editor, advanced tracking modes, and a wider transition and effects library remain in the roadmap.
- The tested export workflow uses H.264/AAC MP4. Other output formats and broader performance coverage remain open.
- AI editing controls are deferred until the editing workstation is ready.

## Current tasks and exact next steps

There is no unfinished release work at this checkpoint.

1. Fetch `development` and `main`, inspect the worktree, and resume on `development`. Read [ROADMAP.md](ROADMAP.md) before starting the next editor milestone.
2. Start the linked audio and video edit milestone by reviewing clip persistence in `src/edit_clip.h` and `src/edit_project.cpp`, and move, trim, and split behavior in `src/main.cpp` and `src/edit_commands.cpp`. Define a link representation that keeps older clips unlinked by default.
3. Verify that moving and trimming a linked pair preserves its audio and video timing through undo, save, reopen, preview, and export. Add the results here and push that milestone checkpoint.
