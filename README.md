# Cazy AI v0.1.0 — Native Foundation

Independent Windows x64 C++20 / Qt 6 application. Cazy Studio remains unchanged. This release is a foundation, not a functioning video editor yet.

## Install
Download CazyAI-Setup.exe from Releases. The Windows pipeline compiles with MSVC, deploys Qt and Microsoft runtime libraries, creates an Inno Setup installer, and tests installed startup before publication. No Python or developer tools required. Per-user installation in %LOCALAPPDATA%/Programs/Cazy AI. User projects are stored separately as .cazyai JSON files. Settings use their own QSettings identity.

## Updater
Help > Check for updates or automatic startup check. Public GitHub releases API, stable numeric version comparison, exact expected asset URL, SHA-256 digest and file size verification, streaming atomic download, re-verification before launching the user-confirmed installer. Existing setup AppId and location reused. No token embedded. No silent installation, code signing or rollback in this release. Full update cycle requires a later release to test. Do not overwrite published version numbers.

## Foundation
Native dark dockable workspace, media references, JSON project save/open, unsaved changes prompt, settings persistence, timeline and AI Director placeholders. Native decoding, GPU compositor, effects, editing actions and AI model are not implemented. Future work: native media/transport/timeline, structured editing action API, undo/redo, shared GPU preview/export, creative FX registry and AI director.

## Build
Qt 6.8.3 MSVC 2022 x64, CMake 3.24+, Ninja. Configure Release, build, run ctest. GitHub Actions performs the Windows build and installer test.
