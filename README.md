# Cazy AI 0.8.1

Cazy AI is a native C++20 and Qt 6 video editor for Windows x64.

See [what changed](CHANGELOG.md), [visual import, preview and resets](docs/VISUAL_EDITING.md) and the [precision editing guide](docs/PRECISION_EDITING.md). Search commands with **Ctrl+Shift+P** or toggle a larger viewer with **F11**.

## Install and update

For a first installation, run `CazyAI-Setup.exe` from [GitHub Releases](https://github.com/cazymf/Cazy-AI/releases). Setup is per user and defaults to `%LOCALAPPDATA%\Programs\Cazy AI`. Upgrades reuse the registered installation folder, including a folder on another drive.

From an existing installation, choose **Help → Check for updates**. Cazy AI checks the release installer size and SHA-256 before launching it. Setup reuses verified media tools or downloads them from the upstream FFmpeg Builds release. Existing installations retain their registered folder and user data. [Third-party notices](THIRD_PARTY.md)

## Make an edit

1. Choose **Import media**, select a video, audio file, or still image, and click **Add at playhead**. Select a track header to choose where a clip goes, or add another video or audio track from **Tracks**.
2. Move clips between tracks and drag the edges to trim. Use **Snap** to line up edits. Use **Split** at the playhead or enable **Ripple delete** before removing a clip to close the trailing gap on that track. Undo and redo are available from **Edit**.
3. Use the Clip Inspector to adjust speed, crop, color, blend modes, masks, effects, fades, and transform keyframes. Choose **Transition** for **Cross dissolve**, **Slide from right**, or **Fade out / in**. Add a title on a higher track to overlay text. Point tracking can attach motion keyframes to an overlapping title or clip above a source clip.
4. Set pan and fades on each clip and use **Edit → Audio mixer** for track and master volume. Save a `.cazyai` project and keep the source files at their original paths.

Use **Ctrl+mouse wheel** to zoom and **F** to fit. The project loader opens v0.1.0 libraries and preserves the sequential clips from v0.2.0 projects.

## Preview and export

Use the quality menu above the viewer to set the paused and playing picture together. When paused, changing **Motion → Scale** previews the edit immediately. **Reset Motion** returns Scale to 100%. Choose **Apply changes** to keep it. **Settings → Reset to defaults…** lets you reset all app preferences or individual groups while keeping your work.

Supported multitrack edits play directly from their source files. This includes separate music, trimmed and reordered clips, layering, animated transforms, opacity, mirror and flip. Titles, velocity curves, transitions and most effects require rendered previews. Frame-perfect playback and sample-accurate mixing remain open.

**Export MP4** supports the whole timeline, a marked range or the selected clips’ time span. Automatic encoding uses NVIDIA hardware where supported and provides a software fallback. Quality Lab is available as a standalone workspace. AI Director is available with compatible local models and runtimes.

See the [changelog](CHANGELOG.md), [roadmap](ROADMAP.md) and [manual editing checklist](VEGAS_MANUAL_PARITY.md).

## Build for Windows

Use Visual Studio 2022 C++ Build Tools, the Windows SDK, Qt 6.8.3 MSVC 2022 x64 with Qt Multimedia, CMake 3.24+, and Ninja. Configure a Release build, then run `cmake --build build` and `ctest --test-dir build --output-on-failure`.

The default Windows x64 configuration obtains headers and shared libraries from the same pinned, SHA-256-verified FFmpeg archive as Setup. For an offline build, pass `-DCAZY_MEDIA_ARCHIVE=<zip-path>` at configuration time. Set `-DCAZY_FAST_SEEK=OFF` to build without this optional reader. CLI media tools are still required for effects, fallback decoding and export.

The [Windows release workflow](.github/workflows/windows-release.yml) bundles Qt and the Microsoft runtime, builds the Inno Setup 6.7.4 installer, and tests fresh installation, in-place update, and installed MP4 encoding before publication. For portable local development, use `./scripts/stage-ffmpeg.ps1 -StagePath <stage-directory> -QtRootPath <qt-directory>` to acquire the same pinned export tools in a staging directory.

## CAZY AI 3D Studio

Open **3D Studio** for local video motion capture, multi-character rig assignments, interactive review, 3D export and transparent timeline overlays. [Workspace guide](docs/3D_STUDIO.md)
