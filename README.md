# Cazy AI v0.3.1

Cazy AI is a native C++20 and Qt 6 video editor for Windows x64.

## Install and update

For a first installation, run `CazyAI-Setup.exe` from [GitHub Releases](https://github.com/cazymf/Cazy-AI/releases). Setup is per user and defaults to `%LOCALAPPDATA%\Programs\Cazy AI`. Upgrades reuse the registered installation folder, including a folder on another drive.

From an existing installation, choose **Help → Check for updates**. Cazy AI checks the release installer size and SHA-256 before launching it. Setup reuses matching media tools after verifying their files. If you need the tools for the first time, or the required version changes, Setup downloads and verifies an official upstream FFmpeg Builds archive during the same update. [Third-party notices](THIRD_PARTY.md)

## Make an edit

1. Choose **Import media**, select a video, audio file, or still image, and click **Add at playhead**. Select a track header to choose where a clip goes, or add another video or audio track from **Tracks**.
2. Move clips between tracks and drag the edges to trim. Use **Snap** to line up edits. Use **Split** at the playhead or enable **Ripple delete** before removing a clip to close the trailing gap on that track. Undo and redo are available from **Edit**.
3. Use the Clip Inspector to adjust speed, crop, color, blend modes, masks, effects, fades, and transform keyframes. Choose **Transition** for **Cross dissolve**, **Slide from right**, or **Fade out / in**. Add a title on a higher track to overlay text. Point tracking can attach motion keyframes to an overlapping title or clip above a source clip.
4. Set pan and fades on each clip and use **Edit → Audio mixer** for track and master volume. Save a `.cazyai` project and keep the source files at their original paths.

Use **Ctrl+mouse wheel** to zoom and **F** to fit. The project loader opens v0.1.0 libraries and preserves the sequential clips from v0.2.0 projects.

## Preview and export

Timeline preview renders adaptive 480p sections with the same composition pipeline used for export and prepares the next section during playback. Playback can pause if a new section needs more time to render. Source playback is available directly from the media library.

**Export MP4** saves H.264 video with AAC audio at 720p through 4K, with selectable frame rate up to 60 fps and quality presets. Automatic mode uses NVIDIA CUDA compositing for supported layers and NVENC for encoding where available, with a software path for unsupported operations or hardware. Source codec support depends on the media file.

AI control and the AI Director are deferred until the editing tools are ready.

## Build for Windows

Use Visual Studio 2022 C++ Build Tools, the Windows SDK, Qt 6.8.3 MSVC 2022 x64 with Qt Multimedia, CMake 3.24+, and Ninja. Configure a Release build, then run `cmake --build build` and `ctest --test-dir build --output-on-failure`.

The [Windows release workflow](.github/workflows/windows-release.yml) bundles Qt and the Microsoft runtime, builds the Inno Setup 6.7.4 installer, and tests fresh installation, in-place update, and installed MP4 encoding before publication. For portable local development, use `./scripts/stage-ffmpeg.ps1 -StagePath <stage-directory> -QtRootPath <qt-directory>` to acquire the same pinned export tools in a staging directory.
