# Development log

Updated December 3, 2026.

## Current checkpoint

Development continues on `development`. Stable v0.3.0 was published from commit `2d4cb18be055b993128d8c3309fdd03238d3c5a4`. A v0.2.0-protocol updater check discovered, downloaded, and verified the release. [GitHub release](https://github.com/cazymf/Cazy-AI/releases/tag/v0.3.0) [Passing release workflow](https://github.com/cazymf/Cazy-AI/actions/runs/47125056707)

## Completed

- v0.2 established single-track editing, trim and split, clip speed and volume, source preview, project save and reopen, and H.264 export.
- v0.3 adds multiple video and audio tracks, overlapping clips and gaps, snapping, edge trimming, track-local ripple delete, and undo and redo. Projects from v0.1 and v0.2 open in the new model.
- The shared renderer handles titles, still images, transforms and keyframes, point tracking, crop, masks, blend modes, color, preset effects, and three transitions. Track and master volume join the per-clip audio controls. Trims and splits preserve active fades.
- The timeline renders 480p preview segments and prepares the next segment during playback. MP4 export offers settings up to 4K and 60 fps, with NVIDIA compositing and encoding where supported and a software fallback.
- The updater preserves the install directory on another drive. An upgrade reuses matching media tools after hash verification. Setup fetches the pinned upstream package when tools are missing or damaged.
- The checkpoint rules and remaining plan live in this repository. The Windows workflow builds `development` and pull requests into `main`. Only a successful build on `main` can publish a stable update.

## Modified files

| Area | Files |
|---|---|
| Editor and timeline | `src/main.cpp`, `src/edit_clip.h`, `src/edit_project.*`, `src/edit_commands.*`, `src/timeline_view.*`, `src/clip_inspector.*` |
| Preview, rendering, and storage | `src/video_export.*`, `src/preview_monitor.*`, `src/sequence_preview.*`, `src/motion_tracking.*`, `src/storage_paths.*`, `src/updater.cpp` |
| Build and packaging | `CMakeLists.txt`, `installer/CazyAI.iss`, `scripts/stage-ffmpeg.ps1`, `.github/workflows/windows-release.yml`, `THIRD_PARTY.md`, `README.md` |
| Checkpoint system | `AGENTS.md`, `DEVELOPMENT_LOG.md`, `ROADMAP.md`, `.gitignore`, and the split Windows build and publish jobs |

## Build status

- Local MSVC Release compilation and startup passed. Windows integration tests covered import, trimming, splitting, transitions, undo and redo, project reopen, layered preview, and H.264/AAC export.
- Renderer tests passed for CUDA composition and NVENC on an RTX 4080, software encoding, and multi-window export. Targeted tests covered fade continuity and preview handoff.
- Isolated installer tests passed for fresh install, verification failure, damaged-tool repair, and upgrade into the existing directory with a clean environment.
- The v0.3 release workflow passed. The development-only Windows workflow check is pending its first push.

## Known limitations

- v0.3.0 can use the Windows default cache and projects location after a relocation. The updater verification reproduced the cache fallback when the app executable was under a `CazyAI/App` directory on another drive. The installer itself preserves the registered app location.
- Complex transforms and effects can fall back to CPU compositing. Preview can pause if a new segment is still rendering.
- The current FX library has presets and basic point tracking. A general shader editor, advanced tracking modes, and a wider transition and effects library remain in the roadmap.
- The tested export workflow uses H.264/AAC MP4. Other output formats and broader performance coverage remain open.
- AI editing controls are deferred until the editing workstation is ready.

## Current tasks and exact next steps

1. Verify that the first Windows check for `development` succeeds and skips stable publishing.
2. Fix parent-directory resolution in `src/storage_paths.cpp`. Test that the helper returns the sibling `Cache` and `Projects` directories when the executable lives under `CazyAI/App`; verify startup too.
3. Checkpoint and push the tested fix on `development`. Open a pull request and wait for the Windows build before merging a new patch version. Verify that the updater can download the new release. Keep v0.3.0 intact.
4. Before the next editor milestone, fetch both branches, check the worktree against the latest checkpoint, and read [ROADMAP.md](ROADMAP.md).
