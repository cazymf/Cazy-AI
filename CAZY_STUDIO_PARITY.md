# Cazy Studio parity

Reference is Cazy Studio v0.4.29, commit 86fef0e5b16dceaaeb82cdd15da2962006fd63d6. This inventory uses the released source files, repository tests and release history. Studio's release binaries, settings, projects, assets and git checkout are reference inputs.

## Manual editing usability audit

| Area | Reference behavior and Cazy AI status |
| --- | --- |
| Editor bindings | Studio binds Ctrl+N/O/S/I/E, Ctrl+Z/Y/D/L/B, Delete, Space, S and Shift+S. Cazy AI retains these defaults and adds Ctrl+Shift+Z, clip copy/paste and customizable navigation. Studio's caption text paste remains standard text editing in the Qt text fields. |
| Selection and drag | Studio uses single-clip hit testing plus separate music and detached-audio selections. Cazy AI adds Ctrl toggle, Shift range and Select All. Clipboard and group drag retain relative offsets and tracks. Trimming remains a clip-edge operation. |
| Timeline navigation | Studio uses its timeline mouse controls. Cazy AI adds frame-accurate arrows, track navigation, Home/End, scroll-wheel and keyboard zoom, clip traversal and nudging. |
| Preview | Studio exposes frame-rate and quality controls in the monitor area. Cazy AI exposes a direct selector with adaptive playback and separately configurable paused quality, keeping preview settings outside export. |
| Framing and titles | Both editors support preview drag, corner resize, wheel scaling in framing mode, a monitor context reset and drag-resizable track headers. |
| Dropping media | Local files can be dropped onto Cazy AI to import them into the library. Use Add at playhead to choose timeline placement. |
| Export | Cazy AI retains presets and explicit resolution and frame rate. Studio recipe parity is tracked below. |

| Studio capability | Cazy AI state | Remaining migration or verification |
| --- | --- | --- |
| Quality Lab standalone source import, source resolution/FPS/audio probing, trim, sample and full render | Integrated and render tested | A cancellation check preserved the previous output. Verify corrupt-source recovery and sustained workloads |
| Clean, Smooth, Ultra and TikTok Master | Integrated from the original preset function | Verify every combination with optional addons |
| Output sizes Source through 4K landscape and 4K vertical, Source/30/60/120/240 fps, fill/crop and fit/bars | Integrated in the standalone workspace | Editor project canvas and preview format are separate |
| Exact denoise, Lanczos, sharpening, brightness/contrast/saturation controls and original encoder/mux settings | Integrated in the standalone workspace | Compare broader sources, codecs, and edge cases |
| Temporal mix, adaptive smoothing, native Fluid Motion, optical-flow Fluid Motion, virtual shutter and scene-cut guard | Integrated using Studio filter code | Verify each mode in sustained real-world jobs |
| CPU Optical Flow, RIFE AI interpolation, RIFE Fluid Motion, Real-ESRGAN Anime/General and AI sampling controls | Backend and controls available | Official Windows Vulkan packages are installed locally. RIFE v4.6, RIFE Fluid Motion and both Real-ESRGAN modes rendered local gameplay excerpts. CPU Optical Flow also rendered. Sustained addon tests remain open |
| RealBasicVSR and EGVSR restoration and companion runtimes | RealBasicVSR tested. EGVSR remains open | Native Quality Lab rendered an RTX 4080 RealBasicVSR excerpt and restored the original audio. Verify sustained restores and resolve the EGVSR video adapter and checkpoint-use terms |
| H.264 NVENC, x264, HEVC NVENC and AV1 NVENC choices and encoder probe | Integrated in Quality Lab | All four encoder choices were verified locally. Simulated NVIDIA driver fallback remains open |
| A/B spatial images, progress, status, cancellation, saved recipes, import of Studio recipes | Integrated in Quality Lab | Studio weighted ETA, elapsed time and available frame details are now shown in Qt. The optional current-project Studio Visual FX overlay and AI add-on setup check are available. Detailed diagnostics and full edited-timeline Quality Lab dispatch remain open |
| Quality Lab last-used recipe, custom scratch, recent output and open exported file | Integrated | Managed active-drive scratch is the default. Verified the same Quality Lab output using a custom scratch directory |
| Source playback, import media library, standard project operations, seeking, playback and preview audio | Existing Cazy AI | Verify direct Studio project imports and preview performance options |
| Video and audio tracks, drag placement, trim, cut, split, delete, ripple, layers, undo and redo | Existing Cazy AI with its own multitrack engine | Duplicate is available in the timeline, via Ctrl+D and from Director chat. Gameplay detach and relink use persistent links, with undo and redo. Remaining track header controls are open |
| Source matching, timeline zoom, preview quality and FPS selection, timeline audio waveforms | Integrated with native controls | Source matching, waveform previews, fixed and Auto monitor-sized proxies are available. Verify heavier timelines and waveform performance |
| Speed, gain, pan, basic fades, track and master mix | Existing Cazy AI with per-clip and track controls | Studio Bass Boost, Voice Clarity, Low-pass and Compressor are available per track in shared preview and export. Natural slow motion, music segments, offsets and additional audio routing remain open |
| Photo and video canvas, portrait templates, fit/fill, blurred source background, brightness and foreground frame handles | Integrated with native controls | Source matching, portrait proxies, fit/fill, blurred background and direct foreground handles are available. Compare broader footage and Studio monitor behavior |
| Text/caption entry, clipboard and multiline text, direct select, drag and corner resize, visual monitor placements | Integrated with native title editing | Edit framing mode moves and resizes selections directly in the preview, adding or updating the current keyframe as applicable. Independent mixed-language typography parity remains to verify |
| Arabic text with RTL shaping and fallback rendering | Pending verification | Compare mixed Arabic, Latin, punctuation and numbers in preview and export |
| Studio Visual FX stack, parameter UI, live preview, named profiles and .cube LUTs | Integrated and render tested | All 22 effects and 12 profiles use Studio's original graph. Verify long temporal effects across preview/window boundaries and the separate Studio Ultra per-clip order |
| Vector Motion presets, dense optical flow, virtual shutter, scene protection and ghost guard | Integrated and render tested | The original CPU foreground renderer and five Studio presets are available. Preview uses proxy geometry. Long renders, GPU flow acceleration and animated settings are open |
| Standard Editor, NVIDIA Fast, Ultra GPU writer, AI Anime/General, RIFE + Anime pipelines, TikTok optimization and track FX in export | Partial | Standalone Quality Lab is integrated. Studio timeline export recipes still require explicit migration into shared preview/export |
| Editor templates with canvas, FX, captions, Vector Motion, render recipes and per-clip layouts | Partial, tested application and round trip | Apply Studio libraries and save portable setups. New clips inherit styling. Original quality numbers are selectable. Exact export pipeline and bitrate dispatch remain open |
| Studio project JSON, detached audio, track states, music segments, FX, legacy field defaults and relative asset paths | Partial, tested import | File → Import Cazy Studio project creates editable clips, captions, audio lanes and a native canvas without writing the Studio JSON. Studio track audio effects, Visual FX and Vector Motion are mapped. Detached audio links transfer from new imports. Exact export pipeline dispatch remains open |
| Editor workspace persistence/reset, track header resizing/reordering, timeline shortcuts and preview sizing | Partial | Qt dock geometry is saved and Reset workspace layout restores the default. Track header resizing and reordering remain open |
| AutoDirector queue, Genshin OCR, Abyss full-run segments, reference scans and scan cache | Pending | Keep tracked separately from the current VLM Director |
| Highlight Finder, ranked clips, Creative Lab montage/shorts/thumbnail and music sync copy | Partial | Cazy AI has local beat analysis and manual editing. Port Studio analysis workflows separately |
| Music Hunter search/import, shared music library, recent/random music and batch download | Pending | Review local media import separately from provider and download behavior |
| Updater and release safeguards | Existing Cazy AI | Keep the release channel separate and verify parity before installing another experimental release |

The native Studio comparison uses the same source trim, preset, original processing code and local FFmpeg build. Cazy AI's 450 GPU transition shaders, tool registry, keyframes and dual-drive paths remain part of its own editor. A tested Quality Lab path does not establish manual feature parity.

## First comparison on supplied gameplay

The standalone Qt Quality Lab and the released Studio engine processed the same 1.5-second 1440p gameplay excerpt on the RTX 4080 using the same installed FFmpeg 7.1 build. All five tested configurations produced identical decoded video-frame checksums, identical frame counts and identical file sizes. The reported encoder was H.264 NVENC throughout. Seconds are wall-clock values for this short run and include Python launch and output delivery on the Cazy AI side.

| Recipe | Output | Frames | Bytes in each output | Studio / Cazy AI |
| --- | --- | ---: | ---: | ---: |
| Clean | 2560 × 1440 / 120 fps | 180 | 4,042,577 | 1.64 / 1.78 s |
| Smooth | 2560 × 1440 / 120 fps | 180 | 4,071,977 | 1.51 / 1.82 s |
| Ultra | 2560 × 1440 / 120 fps | 180 | 5,291,302 | 1.40 / 1.75 s |
| TikTok Master | 1080 × 1920 / 60 fps | 90 | 1,865,545 | 0.90 / 1.25 s |
| Native Fluid Motion with scene guard | 1080 × 1920 / 60 fps | 90 | 1,871,971 | 2.37 / 2.89 s |

The actual Qt editor also rendered and delivered a separate 1080 × 1920, 60 fps H.264/AAC sample to the archive drive. NVIDIA encoder use was confirmed from output metadata. The short runs did not sample GPU load. The compatibility binary is reused locally because the app's bundled LGPL build omits the original Studio brightness/contrast filter and x264 encoder. Neither models nor test footage are stored in Git.

## Sustained TikTok Master and editor comparison

A separate 20-second TikTok Master run, starting at 18 seconds in the same gameplay file, produced 1,200 matching decoded frames at 1080 × 1920 and 60 fps. Both files were 86,652,476 bytes. Studio completed in 4.65 seconds and the Cazy AI worker in 4.94 seconds. System-wide NVIDIA sampling every 200 ms recorded peak GPU and encoder utilization of 12% and 46% during Studio, and 11% and 48% during Cazy AI. These are short wall-clock and system-wide GPU samples for this footage and recipe.

The editor separately played the original 2560 × 1440, 120 fps source, cached a 480 × 854 proxy at 30 fps and a 720 × 1280 proxy at 60 fps, saved and reopened the test project, and exported a portrait 1080 × 1920, 60 fps H.264/AAC sequence. It used GPU CrossWarp, a saturation keyframe, blurred framing and NVENC. The sampled export and preview render had a 0.315 mean channel difference on a 0–255 scale.

A 30-second Native Fluid Motion comparison, starting at 7 seconds, matched all 1,800 decoded frames at 1080 × 1920 and 60 fps. The two NVENC MP4s were each 136,293,959 bytes. Studio completed in 14.13 seconds and the Cazy AI worker in 14.16 seconds. This run also checked elapsed-time events. A separate cancellation check preserved a pre-existing destination.
