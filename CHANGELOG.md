# Changelog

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
