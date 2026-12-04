# Cazy AI 0.3.1-experimental.4

Private Windows build from development checkpoint `cd24484`. The offline setup targets `G:/CazyAI/Experimental` and the **Cazy AI Experimental** desktop shortcut. The editor uses G: for the active workspace and F: for the archive.

| Workflow | Where to find it |
| --- | --- |
| Studio-style editing | Use S or Shift+S to split, Delete to remove, Ctrl+C/V/D for the timeline clipboard and duplicate, Ctrl+Z and either redo binding, and Ctrl-click or Shift-click for multiple clips. **Settings → Keyboard Shortcuts** shows the searchable command list and supports conflict checking, remapping and reset. |
| Preview | Choose Auto, Performance, Low, Balanced, High, Native or Maximum above the monitor. **Preview settings** controls playback and paused quality and frame rate independently. Maximum paused quality can render a single full-resolution frame. |
| Varesa's entire party | Select the clip and ask “Keep only chambers with Varesa in the party in the entire footage.” Confirmed parties continue through burst animations and character switches. Uncertain footage is kept when applying proposed cuts. |
| Impact timing and ramps | Pick a Vision quality preset and ask for visible hits or a plunge landing. Open **Copilot → Review gameplay events** to step through source frames and confirm or correct a marker. Confirmed markers save with the project. **Confirm and ramp to beat** anchors a continuous speed curve to music. |

On the supplied 48.6-second, 1440p/120 fps Abyss recording, OCR recognized two parties and carried the Varesa, Durin, Nicole and Xianyun roster through HUD loss to the end of the tested combat. On the manually inspected ending burst, the dense scan surfaced a 46.208-second landing candidate near the visible contact flash around 46.20 seconds. The model produced additional less accurate guesses. Use the frame review before aligning a marker. A separate retry recovered a malformed combat label in the 27–29.932 second source window.

Vision works from source frames independently of timeline preview quality. The OCR crop was verified with the supplied English HUD at its recorded layout. Qwen2.5-VL 7B was tested locally. The selector accepts compatible Qwen3-VL tags when installed. Full-resolution preview and high-density analysis can take longer to prepare.

The registered experimental installation passed startup, shortcut, Director and framing smoke tests. The packaged build passed all seven CTest checks and the RTX 4080 rendered all 450 catalog shaders. The real-media checks covered both portrait playback profiles, a full-resolution paused frame and NVENC export at 1080 × 1920 and 60 fps. Installed Quality Lab matched the verified baseline byte for byte. The stable binary checksum also matched its pre-install value.

The installed build repeated the actual Varesa party and reference-image apply/undo/redo checks. The installed gameplay event dialog stepped the source time, saved the corrected plunge marker, and exercised undo and redo.

Existing Copilot regressions passed on the installed build. A bass-synchronized speed ramp exported successfully and local animated transcription produced 22 editable timed words with matching preview and export.

Offline setup at `G:/CazyAI/Build/ExperimentalRelease4/dist/CazyAI-Experimental-Setup.exe`. Setup SHA-256 `bc2fc21c3c1d1027ec5529763d6f81740778d8ce8ccf2e6838adee25aee6cf69`. The previous experimental installation was backed up under the F: archive.

---

# Cazy AI 0.3.1-experimental.3

Built December 4, 2026 from development checkpoint `dcc2f79`. Open **Cazy AI Experimental 3** on the desktop to use the packaged test app on G:. The private setup is at `G:/CazyAI/Build/ExperimentalRelease3/dist/CazyAI-Experimental-Setup.exe`. It upgrades the separately registered experimental edition if run. The desktop test shortcut can be used alongside the existing registered editions.

| Workflow | How to test |
| --- | --- |
| Velocity and beat sync | Select a video clip. Set a speed curve under **Edit → Velocity curve** or place the playhead on the desired impact and ask Director “Slow this down on the beat.” Review the proposed marker and timeline position before applying. |
| Motion smoothing | Enable motion-compensated interpolation and the optional vector motion shutter in the velocity dialog. Director also understands “Use optical flow interpolation” and “Add cinematic motion blur.” |
| Word-timed lyrics | Select music, or select footage over its soundtrack, then ask “Add animated lyrics to this section.” Mark a narrower range for a long track. Apply to create individual editable title clips. |
| Typography | Select a lyric title and use **Edit → Title typography** or ask “Give the lyrics a cinematic style,” “Change the font to Segoe UI and animate each word,” or “Animate each character.” |
| Video understanding | Attach a clear reference image for character matching and ask “Keep only sections showing the pink-haired character Varesa.” Ask “Find visible combat hits in this footage” to review sampled event timestamps. |

The packaged build passed all six automated checks. All 450 transition shaders compiled and rendered on the RTX 4080. Real 2560 × 1440 gameplay played in the source viewer and portrait preview, and exported as 1080 × 1920 at 60 fps through NVENC. A second real-media test verified a beat ramp with motion-compensated interpolation and vector blur in 60 fps preview and export. The lyric workflow placed, styled and exported 22 editable word clips from local music with apply, undo, redo and project reopen.

The packaged Quality Lab TikTok Master render matched the verified baseline byte for byte. The existing local RealBasicVSR model also completed a 1920 × 1080, 30 fps gameplay restoration through the packaged app.

The packaged Director also passed the reference-guided Varesa keep-only workflow through apply, undo and redo. A fresh action scan flagged two likely combat events. The sampled styled lyric frame measured 43.08 dB PSNR between decoded preview and export.

Motion interpolation and dense vector blur run on the CPU and can delay preview preparation. Gameplay events and character intervals are estimates from sampled frames. “Bass drop” requests use nearby detected bass hits. Transcription accuracy varies with sung vocals. Word timings can be corrected by moving or trimming title clips. Timed lyric-file import remains open.

The setup uses the existing G: workspace and F: archive. Rubber Band, Whisper, Demucs and the Quality Lab tools and weights remain in their managed folders. Setup SHA-256 `8aa8e7a728bf8a4f429095dee711abfb0127446d887ee60e6119aae30d6fe991`.

---

# Cazy AI 0.3.1-experimental.2

Built December 4, 2026 from development checkpoint 17fcd5d with the private release revision set to 2. The offline setup upgrades the separate edition at G:/CazyAI/Experimental. Use **Cazy AI Experimental** on the desktop. G: is active storage and F: holds the archive. The registered stable v0.3.1 binary matched its pre-install hash.

- Includes the Studio Visual FX library, Vector Motion, templates, direct framing, waveforms, gameplay audio relinking, and Quality Lab workflow improvements from the migration.
- Uses the verified local RIFE, Real-ESRGAN and RealBasicVSR packages in the managed drives. Models and optional runtimes are shared local dependencies and remain outside the setup archive and Git.
- The packaged build passed six CTest checks. Installed startup, Director and framing smoke checks passed. Installed Quality Lab rendered 1080 × 1920 at 60 fps with NVENC and matched the earlier TikTok Master file byte for byte. Managed RealBasicVSR rendered a gameplay excerpt at 1920 × 1080, 30 fps with AAC.
- [Studio parity inventory](CAZY_STUDIO_PARITY.md) records remaining editor workflows and optional models. The experimental milestone supports preliminary personal testing while Director development continues separately.

Setup SHA-256 B919411ADB303FFBA447D41F6834BB5AADB14C51B052927DA1A029D22FC48642.

---

# Cazy AI 0.3.1-experimental.1

This is the private Windows x64 testing build cut from the verified development checkpoint. Use the **Cazy AI Experimental** desktop shortcut. Windows registers this edition independently under `G:\CazyAI\Experimental`; its settings and update path are separate from the stable v0.3.1 installation at `F:\CazyAI\App`.

The offline setup contains the Qt runtime, FFmpeg tools, and all 450 embedded native GPU shaders. It configures the primary workspace on G: and the archive on F:. Models, source media, existing dependencies, projects, and presets remain in their own folders. The experimental app uses its local setup for upgrades.

## Included

- Existing multitrack video and audio editing, still images and titles, clip trimming, splitting, per-clip speed, audio controls, point tracking, crop, basic masks and blending, project persistence, and undo and redo.
- All 450 compatible native OpenGL transitions, 70 CPU library styles, and the three editor transition presets. All 22 registry effects, clip transforms, effect stacking, favorites, and presets.
- Transform keyframes and animation for 16 numeric effect parameters. Effect easing includes linear, hold, ease-in, ease-out, and smoothstep.
- The local Ollama planner and validated action registry. The planner can propose moving, trimming, splitting, and removing clips, applying library transitions, and adding, animating, and clearing registered effects. Every batch requires review.
- Dual-drive storage, automatic asset staging and verified model copying, offline Ollama inventory, and live Windows and NVIDIA memory reporting.
- A 1080 × 1920 resolution option in **Export MP4**. Select 60 fps independently.

## Verified on Windows and RTX 4080

| Check | Result |
| --- | --- |
| MSVC Release build and tests | Four app CTest checks passed. The separate OpenFX fixture check passed. |
| Installation | The local setup registered the experimental app on G:, created its shortcut, wrote independent dual-drive settings, and passed installed startup with an app-local runtime. The registered stable app's binary checksum matched its pre-install value. |
| Native GPU transitions | 450 of 450 compiled and rendered directly on the RTX 4080. CrossWarp, Cube, and Swirl passed in the shared timeline render. |
| CPU effects and transitions | 70 CPU library styles rendered. The stacked-effects test exercised registered effects and effect keyframes and compared the exported frame to a matching preview range. |
| Local AI | A real `qwen2.5-coder:7b` request generated a valid grain action, which was applied and rendered. |
| Gameplay-format input | A synthetic H.264/AAC 2560 × 1440, 60 fps clip was decoded and played through the editor's source monitor. The edited project was saved, opened again, and played through the timeline proxy. |
| Vertical delivery | The edited test project used a speed change, eased saturation, and a GPU transition. The F: output was verified as 1080 × 1920 at 60 fps, H.264/AAC, using NVENC. A frame in the transition differed by 0.416 out of 255 per color channel on average between the same-geometry preview-range render and full export. |

The gameplay-format check used synthetic material. End-to-end clicks in the native import dialog could not be completed because Windows window capture timed out. The playback test used the same Qt source monitor, timeline proxy, project loader, and render pipeline as the installed editor. The actual Varesa footage, references, music, and artwork will be tested when supplied.

## Known limitations

- The interactive timeline uses an 854 × 480, 30 fps landscape proxy. Expensive timeline sections can pause while rendering, and the portrait export must be checked separately for final framing. A 16:9 source fits inside the portrait output by default. Fill and reframing are manual.
- GPU library transitions work on the top visible video layer. Their parameters use built-in defaults. Additional textures, shader uniform editing and keyframes, and arbitrary custom shaders remain open. Rendering can use temporary RGBA files. Unsupported compositions and filters can fall back to CPU, and workloads with long, dense timelines still need profiling.
- Timing supports a constant speed on each clip. Split a clip to create stepped velocity changes. Continuous speed ramps, optical-flow interpolation, time remapping, and a general curve editor remain open. Grain, brightness, and contrast have static controls in the registry.
- Point tracking and basic masks are available. OpenFX is an independent fixture, with no timeline plugin loading. Advanced tracking, roto, segmentation, depth compositing, advanced grading and audio processing, automatic captions, and expanded typography are tracked in the master catalog.
- The local planner sees metadata and tool definitions. It cannot watch clips or references, listen for beats, interpret gameplay, select highlights, import assets, change speed or export settings, or review and refine finished edits. Plans can fail validation, long timelines can exceed the request limit, at most 24 actions are requested per plan, and clip indexes can shift. The planner requires a running compatible local Ollama model and currently filters candidates larger than 12 GiB for this planning path.
- Output is H.264/AAC MP4. Color-managed HDR delivery, other codecs and containers, and fully general export framing remain open.
- The managed Ollama archive supports the installed legacy layout. Additional inference providers, model downloads and scheduling, auto-eviction of cached footage, and full interrupted-transfer cleanup remain open. Model-copy retries reuse completed verified blobs. Original media stays linked in projects.
- This is a local setup. The stable updater stays on its separate registered installation. There is no automated experimental update feed.

See [FX_MASTER_CATALOG.md](FX_MASTER_CATALOG.md) for the full capability status and [STORAGE_ARCHITECTURE.md](STORAGE_ARCHITECTURE.md) for storage rules.

## Reproduce

From a Visual Studio x64 developer PowerShell with CMake and Ninja available, run `scripts/build-experimental.ps1` with the output folder, Qt 6.8.3 path, pinned FFmpeg archive, and Inno Setup compiler. Supplying the previously verified notice folder via `-LicenseSource` avoids downloading those text files again. The script builds the opt-in edition, runs CTest, verifies packaged startup, and generates an offline setup and its SHA-256 file. The separate OpenFX reference target has its own CMake instructions.

For the format check, use the generated six-second 2560 × 1440/60 diagnostic clip with `CazyCreativeTest.exe --gameplay-release <input.mp4>`. Set `CAZY_TEST_PRIMARY` and `CAZY_TEST_EXPORT_ROOT` to different available drives to exercise the cross-drive path. The test requires the pinned FFmpeg tools and an NVIDIA encoder to verify NVENC.
