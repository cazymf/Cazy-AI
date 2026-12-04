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
