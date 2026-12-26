# Third-party catalog

## Detailed Edge Glow drafts

The existing FFmpeg filter runs edge detection on the selected planes. See the [edgedetect source](https://ffmpeg.org/doxygen/trunk/vf__edgedetect_8c_source.html). A complex shot with this effect and separate audio could drain a 540p60 draft. Smooth assigns more work to this shot when choosing a draft size. It keeps the actual effect. The fixed-quality and output settings are unchanged. Verified with the existing FFmpeg 8.1 Windows build. No new code or runtime dependency was imported.

## Processor compatibility

An optional Windows-only preference uses the existing platform APIs [GetProcessAffinityMask](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-getprocessaffinitymask) and [SetProcessAffinityMask](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-setprocessaffinitymask). No additional driver, service, hardware-specific defaults or redistribution. A test limits its own process and verifies the mask inherited by a child. Multiple processor groups remain under OS control.

## Lantern port

The night scene uses original painted geometry, vertex colors, material nodes, lights and animation keys. The [EEVEE transparency ordering guidance](https://docs.blender.org/manual/en/4.5/render/eevee/material_settings.html) informed the placement of the additive halo groups. Saved and reopened in Blender 5.3 on Windows, with matching 720p frame 59. No new asset packs, shaders from third parties or plugins.

## Adaptive review sections

[GStreamer QoS](https://gstreamer.freedesktop.org/documentation/additional/design/qos.html) describes using timing feedback to lower the cost of later frames. CAI measures headroom on its own Qt queues. We also tried [NVIDIA FFmpeg hardware paths](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/ffmpeg-with-nvidia-gpu/) on Windows with an RTX 4080. Across three runs on a 1440p120 H.264 recording, four seconds of 720p60 raw frames completed in a median 1.075 seconds via CPU and 1.453 to 1.507 seconds across four GPU paths. The short CPU route remains in place. GPU paths for existing effects, seeks and delivery are separate. No GStreamer or NVIDIA components were added.

## Paired direction and effects

Local prompting uses the already supported [Ollama structured response interface](https://docs.ollama.com/capabilities/structured-outputs). Only the direction text, duration and schema go to a local endpoint. Video stays in the local FFmpeg timing analysis. No model or source media is distributed. Guided mode and editing work without Ollama. Live inference checked one installed 12B model. Model quality, license and memory use depend on the user's local installation.

Original impact drawing and sound use the existing Blender, Qt and Python runtimes. No new engine or music libraries. Verified under Windows with Blender 5.3 and FFmpeg. See [Fight Studio](docs/FIGHT_STUDIO.md) for verification and limits.

## Animation events and editing cues

[Unreal Engine animation notifies](https://dev.epicgames.com/documentation/unreal-engine/animation-notifies-in-unreal-engine) document placing sound and particle events on an animation timeline. CAI maps its own typed project markers to its existing effect envelopes. Windows tests used the existing Qt and FFmpeg stack. No engine code, effects assets, services or licenses were added.

## Progressive review

Kept the existing Qt 6.8 and FFmpeg tools. [Qt audio buffering](https://doc.qt.io/qt-6.8/qaudiosink.html) and [device enumeration](https://doc.qt.io/qt-6.8/qmediadevices.html) informed the push queue and overlapping discovery. Windows file checks use the [filesystem change time](https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-file_basic_info) when available, in addition to portable stamps. No new packages or bundled code. The [Windows results](docs/PLAYBACK_REVIEW.md) include timebase, audio, stale source and color checks.

## Short timeline review

Use the pinned, existing FFmpeg and Qt Multimedia runtimes. [FFmpeg stream copy](https://ffmpeg.org/ffmpeg.html#Streamcopy) preserves H.264 packets for verified mix-only changes. [minterpolate](https://ffmpeg.org/ffmpeg-filters.html#minterpolate) supports the cheaper blend used in Smooth. A [Qt media player](https://doc.qt.io/qt-6/qmediaplayer.html) load remains separate from a cache hit. Measured cold, warm, replay and invalidation cases on Windows are in [playback review](docs/PLAYBACK_REVIEW.md). No additional code, weights, or licensing changes.

## Local direction

[Ollama structured output](https://docs.ollama.com/capabilities/structured-outputs), [model metadata](https://docs.ollama.com/api/show) and the [all-minilm model card](https://ollama.com/library/all-minilm) informed model eligibility. Remote entries and known embedding models are unsuitable for local editing prompts. Keep the installed loopback service and existing local model preference. Do not bundle models or download a model on behalf of a document. Tags can omit capability metadata, so the filter is conservative and calls can still fail on an unusual model.

## Paired action scenes

[InterControl](https://github.com/zhenzhiwang/intercontrol), [ReMoS](https://vcai.mpi-inf.mpg.de/projects/remos/) and [InterGen](https://tr3e.github.io/intergen-page/static/pdf/intergen.pdf) informed the comparison of explicit joint contacts with learned paired motion. Research release dependencies, external body data and model rights were unsuitable for a zero-download first shot with exact retiming. No code, data, parameters or weights from those projects were copied or installed. The in-tree solver and original cast use standard Python, with an optional local Blender process. No external assets ship in the example.

The implementation uses [Blender camera markers](https://docs.blender.org/manual/en/5.0/animation/markers.html), [EEVEE shading](https://docs.blender.org/manual/en/5.0/render/shader_nodes/color/shader_to_rgb.html) and [lighting controls](https://docs.blender.org/manual/en/5.0/render/eevee/light_settings.html). Blender is separately installed. The optional MMD loader checks the existing pinned MMD Tools 4.5.14 package and content before use. Same licenses and local-only boundaries as the MMD Studio entry below. Windows Blender 5.3 passed paired character, camera and material checks. The version floor 4.5 has no local runtime result.

## Timeline source filmstrips

The [Final Cut Pro guide to clip appearance](https://support.apple.com/en-asia/guide/final-cut-pro/verb8e5d346/mac) and [Premiere track display guide](https://helpx.adobe.com/in/premiere/desktop/edit-projects/change-clip-sequence/edit-track-appearance.html) informed the separate picture and audio display choices. CAI uses original Qt Widgets code with its existing [Qt Concurrent worker](https://doc.qt.io/qt-6/qtconcurrentrun.html) and the already pinned Windows FFmpeg reader, plus the existing local CLI on portable builds. No proprietary code, templates, new runtimes or media are distributed. The renderer and playback reader do not request approximate thumbnails.

## BT.709 delivery

The [FFmpeg H.264 bitstream filter](https://ffmpeg.org/ffmpeg-bitstream-filters.html#h264_005fmetadata) writes the VUI after sample conversion. [Microsoft's extended colour information](https://learn.microsoft.com/en-us/windows/win32/medfound/extended-color-information) informed the separate range, matrix, primaries and transfer checks. The existing pinned LGPL tools supply both filters. No runtime, licence or codec changes. [Windows comparisons](docs/COLOR_DELIVERY_CHECKS.md#native-delivery-and-playback-cache) cover independent patch charts, native YUV, RGB32, MP4 and elementary H.264.

## Editing audit

The title fix uses the existing Qt text boundaries and FFmpeg render path. No new dependency or license. See the editor audit for decoded-frame checks. For timeline behavior we reviewed [Adobe sync lock](https://helpx.adobe.com/nz/premiere/desktop/edit-projects/change-clip-sequence/sync-lock-to-prevent-changes.html), [Apple range selection](https://support.apple.com/en-ca/guide/final-cut-pro/ver28cca92/mac) and [Resolve 20 editing guidance](https://documents.blackmagicdesign.com/UserManuals/DaVinci-Resolve-20-Editors-Guide.pdf). These are design references. No product code or artwork was imported.

## Quality Lab test render

The [Final Cut Pro range export guide](https://support.apple.com/guide/final-cut-pro/ver0192a47b8/mac) informed scope selection. CAI uses an original weighted interval planner, the existing timeline renderer and Quality Lab worker. Each attempt gets an exclusive directory via [Qt 6.8 QTemporaryDir](https://doc.qt.io/qt-6.8/qtemporarydir.html). The test runs locally and adds no third-party code, media or runtime. See [verification](docs/QUALITY_TEST_RENDER.md#verification).

## Visual editing

- Picker controls follow [Qt object lifetime rules](https://doc.qt.io/qt-6.8/objecttrees.html) so both views outlive their shared event filter. The offscreen Windows test opens and cancels the actual dialog at three display scales.
- The Windows file picker extends the existing [Qt 6.8 QFileDialog](https://doc.qt.io/qt-6.8/qfiledialog.html) views. A native [Windows shell thumbnail](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ishellitemimagefactory-getimage) can depend on installed thumbnail providers. The editor uses its existing media tools to decode representative video frames, with icons as the last fallback. Tested real file selection, scrolling, failure, sort, navigation and thumbnail sizing.
- The optional Windows reader uses [FFmpeg demuxing](https://ffmpeg.org/doxygen/8.0/group__lavf__decoding.html) and the [send/receive decoder API](https://ffmpeg.org/doxygen/8.0/group__lavc__encdec.html) instead of launching a new decoder for every frame. Headers and runtime are pinned together in `cmake/FrameReader.cmake` and the installer. The shared libraries are replaceable. See [notices and corresponding sources](THIRD_PARTY.md#ffmpeg) and the [FFmpeg license guidance](https://ffmpeg.org/legal.html).
- For paused effects, CAI reuses the existing binaries and original decoded frames through FFmpeg [rawvideo](https://ffmpeg.org/ffmpeg-formats.html#rawvideo) and the [pipe protocol](https://ffmpeg.org/ffmpeg-protocols.html#pipe). Qt [closes the write channel](https://doc.qt.io/qt-6/qprocess.html#closeWriteChannel) asynchronously. The decoder can discard early non-reference AVC pictures under the documented [per-packet options](https://ffmpeg.org/doxygen/8.0/group__lavc__decoding.html) and [discard policy](https://ffmpeg.org/ffmpeg-codecs.html#Codec-Options). The optional benchmark needs an independently supplied FFmpeg build with libx264 for reordered test footage. No encoder, library, media or third-party code is added to the app. See [the comparisons](docs/PAUSED_SEEK.md).
- The [paused optical-flow sampler](docs/PAUSED_SEEK.md#single-picture-optical-flow) uses the existing pinned FFmpeg tools and no new dependency. The [filter options](https://ffmpeg.org/ffmpeg-filters.html#minterpolate) and [implementation of scene checks, phase and the output loop](https://ffmpeg.org/doxygen/8.0/vf__minterpolate_8c_source.html) informed a CAI filter graph change. The sparse-input guard uses the current 1024 phase steps. Repeat the paired pixel benchmark on any runtime update. No third-party source or media was added.
- The optional NVIDIA seek cache uses the existing FFmpeg CUDA scale filter and NVENC. It verifies the entire packet timestamp list before use. Unsupported input, inadequate disk space and accelerator failures retain the original-source path. No new codec pack or GPU runtime is installed.

- The [paused spatial path](docs/PAUSED_SEEK.md#pan-crop-and-colour-controls) uses the bundled LGPL [libavfilter graph](https://ffmpeg.org/doxygen/8.0/group__lavfi.html) and its [buffer source](https://ffmpeg.org/doxygen/8.0/group__lavfi__buffersrc.html) to render one verified original in memory. The Windows reader loads only the private FFmpeg directory with [LoadLibraryExW](https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-loadlibraryexw) and checks the SDK versions and resolved module paths. Missing and incompatible filter tests preserve the separate process renderer, including [graded zoom keyframes and untagged SDR](docs/PAUSED_SEEK.md#paused-colour-on-animated-clips). This reuses the pinned 8.1.3 installer payload and does not alter the Qt multimedia runtime.
- Static Fit zoom uses the existing [FFmpeg scale](https://ffmpeg.org/ffmpeg-filters.html#scale-1) and [crop](https://ffmpeg.org/ffmpeg-filters.html#crop) filters. Windows validation used the pinned 8.1.3 tools and Qt 6.8.3. [QVideoFrame painting](https://doc.qt.io/qt-6.8/qvideoframe.html#paint) clips live samples to the viewer and [QCache](https://doc.qt.io/qt-6/qcache.html) keeps one shared cost limit for recent pictures. No new runtime, copied code or redistribution change.

## Precision editing

Reviewed [FFmpeg fps options](https://ffmpeg.org/ffmpeg-filters.html#fps-1) and [the 7.1 frame sampler](https://github.com/FFmpeg/FFmpeg/blob/n7.1/libavfilter/vf_fps.c) against an end-of-clip failure in the Windows optional build. CAI keeps supplied same-rate RIFE frames, bounds input before resampling and tests a distinct final picture on both installed versions. This is a local command adaptation. No new binary or upstream code is included.

The Windows renderer uses the existing [FFmpeg zscale](https://ffmpeg.org/ffmpeg-filters.html#zscale), [tonemap](https://ffmpeg.org/ffmpeg-filters.html#tonemap-1) and [audio tempo](https://ffmpeg.org/ffmpeg-filters.html#atempo) filters. Evaluated PQ and HLG transfers with [ITU-R BT.2408](https://www.itu.int/pub/R-REP-BT.2408) as production context. The fixed SDR curve is a delivery choice, without a reference-display conformance claim. Tests use generated ramps, BT.2020 patches and SDR controls.

The Character Replacement worker reuses OpenCV [phase correlation](https://docs.opencv.org/4.x/d7/df3/group__imgproc__motion.html) and [SIFT](https://docs.opencv.org/4.x/d7/d60/classcv_1_1SIFT.html) to check spatial continuity on candidate cuts. Tested Windows worker, encoded fixtures and Blender save/reopen. No new library, weights, network service or third-party source added for these paths.

Quality Lab and Studio Visual FX can use an **optional** user-installed FFmpeg 7.1 Windows x64 executable. On confirmation the application downloads the [imageio-ffmpeg 0.6.0 Windows wheel](https://pypi.org/project/imageio-ffmpeg/0.6.0/#files), checks the pinned package and executable SHA-256 values and extracts the expected executable and notices. The wrapper code is never installed or run. This executable uses GPL 3.0 or later and is separate from the [LGPL build bundled with CAI](https://ffmpeg.org/legal.html). CAI ships the license text and no wheel or GPL executable. Installation uses a local tool directory. [Upstream release](https://github.com/imageio/imageio-ffmpeg/releases/tag/v0.6.0). The title renderer uses the same composition, text and FFmpeg implementation as export. The intermediate RIFE clock correction uses the existing [settb and setpts filters](https://ffmpeg.org/ffmpeg-filters.html).

Anime focus lines, Shockwave, Prism dispersion, Manga rush and Shock ring use the existing FFmpeg OpenCL path. CAI supplies the sampling, edge behavior and key curves. No external code, shaders, effects packs or preview art were imported. [Workflow references and usage](docs/PRECISION_EDITING.md#directing-the-viewers-eye). Tested on Windows with FFmpeg 8.1.3 and an RTX 4080, including alpha edges, portrait framing, cut windows, half speed and GPU error reporting. Other drivers need separate qualification. Timeline preset lookup reuses the local Python recipe definitions with a frame-rate key.

The editor refresh uses Qt 6.8 Widgets, Multimedia and Concurrent plus the existing Windows Shell thumbnail provider and FFmpeg. The assets and drawn icons are original. [Qt layout and saved state](https://doc.qt.io/qt-6/qmainwindow.html), [color schemes](https://doc.qt.io/qt-6/qstylehints.html) and [device independent coordinates](https://doc.qt.io/qt-6/highdpi.html) informed platform checks. The cursor sample uses the bundled FFmpeg timestamp, pad, frame rate and scale filters. No new external icon packs, fonts, binaries or runtime licenses are required.

Selective paste and the timeline index use existing Qt and C++ facilities. Matte handling and sparse color refresh use existing [FFmpeg filters](https://ffmpeg.org/ffmpeg-filters.html) and [encoder options](https://ffmpeg.org/ffmpeg.html). Validated the shipped CLI with Windows OpenH264 and NVENC. No additional components packaged.

Zoom Blur, Spin Blur and Light Rays are original CAI OpenCL kernels executed by the pinned FFmpeg build via [program_opencl](https://ffmpeg.org/ffmpeg-filters.html#program_005fopencl). The graphics driver supplies the GPU runtime. Beat placement reuses the existing local Copilot Audio analysis service and its librosa environment. Verified both on Windows with the optional local dependencies. No driver, new third-party library, model, music or sample asset is distributed in this change. See [workflow sources and measurements](docs/PRECISION_EDITING.md).

The six original signature shaders live under src/signature, separate from the existing vendor bundle. The three new CPU transitions are expressions for the existing FFmpeg xfade filter. No new external dependencies or assets. The [engineering notes](docs/PRECISION_EDITING.md) link the primary workflow references and Windows validation results. The full GPU catalog now contains 456 entries including the six originals.

The clip interpolator calls the separately installed [rife-ncnn-vulkan](https://github.com/nihui/rife-ncnn-vulkan) command line and uses the existing local RIFE v4.6 model files. It uses the existing Vector Motion environment for OpenCV and NumPy. The audio mapper invokes the standalone [Rubber Band](https://github.com/breakfastquay/rubberband) CLI, tested at 4.0.0. No model, external runtime or library binary has been added to the installer. RIFE wrapper code is MIT. Model licensing is separate. Rubber Band is GPL v2 or later or available under a separate commercial license. These remain external executables. Profile-specific compression, glow, transform and blur processing use the pinned Windows FFmpeg installation. New scope rendering uses Qt. Vendor documentation provided workflow comparisons only. See [implementation and measurements](docs/PRECISION_EDITING.md).

Reuses the shipped Qt 6.8.3 libraries, the pinned FFmpeg executable below and the current [GL Transitions](https://github.com/gl-transitions/gl-transitions) bundle with its existing per-file notices. No external effect packs, models or vendor UI assets were copied. The graph, retiming and stack editor are CAI implementations. See the [comparison and test notes](docs/PRECISION_EDITING.md). On Windows with RTX 4080 the shader sweep compiled and drew all 450 entries. This checks availability on one driver. Animated tiles use cached frames from the renderer.

## Clip gain and source peaks

- The audio editor uses the existing Windows FFmpeg distribution. [aeval](https://ffmpeg.org/ffmpeg-filters.html#aeval) exposes a sample counter and channel input. CAI uses a balanced expression for changing gain after the trim and time stretch. Flat intervals use [volume](https://ffmpeg.org/ffmpeg-filters.html#volume) directly. On 24 seconds of generated stereo pulses, the dense 32-key filter command took a median 335 ms over three runs compared with 48 ms for block evaluation. Block evaluation missed all three short dips on the original delivery test. The filter timing includes process startup and excludes video processing.
- [asetnsamples](https://ffmpeg.org/ffmpeg-filters.html#asetnsamples) and [astats](https://ffmpeg.org/ffmpeg-filters.html#astats) measure channel peaks before waveform reduction. The application reads peak metadata and no longer needs a separate channel-count probe. Measured median command time was 66 ms versus 98 ms previously on the same 24-second synthetic file. Opposite-phase and high-frequency pulses survived, including the trimmed view. These tests used the installed FFmpeg n8.1.3 build. The dependency, [license notices](THIRD_PARTY.md#ffmpeg) and distribution are unchanged.

## MMD Studio runtime

[Blender MMD Tools v4.5.14](https://github.com/MMD-Blender/blender_mmd_tools/releases/tag/v4.5.14) declares GPL-3.0-or-later. The external Blender process loads the original release downloaded on demand, including its bundled OpenCC 0.1.7 wheel. The pinned SHA-256 is in mmd_job.py. Blender 5.3 Windows, the existing MediaPipe, NumPy, SciPy, OpenCV runtime and CAI FFmpeg were used for tests. No model, reference clip, dance motion or external add-on archive ships in the installer.

## Character Replacement v0.5.5

Reuses OpenCV and Google MediaPipe. Face and hand tasks are downloaded directly to the local runtime from Google under their upstream terms. No assumption of redistribution rights. The [Depth Anything V2 Small](https://github.com/DepthAnything/Depth-Anything-V2) weights and [ONNX conversion](https://huggingface.co/onnx-community/depth-anything-v2-small/tree/4472b7362082ad9968fee890ca0f1e5aca36b93d) are Apache 2.0. Uses the MIT [ONNX Runtime DirectML 1.24.4](https://pypi.org/project/onnxruntime-directml/1.24.4/) wheel on Windows, subject to included component notices. Setup verifies model hashes. No external weights, test photos or additional runtime binaries are distributed in the release.

## Character Replacement v0.5.4

Uses the installed MediaPipe Heavy [Pose Landmarker segmentation output](https://ai.google.dev/edge/mediapipe/solutions/vision/pose_landmarker/python), NumPy and [OpenCV inpainting](https://docs.opencv.org/4.x/df/d3d/tutorial_py_inpainting.html) in the existing 3D Studio environment, external Blender and the existing [FFmpeg overlay filter](https://ffmpeg.org/ffmpeg-filters.html#overlay). No new redistributed weights, code libraries or media. No external inference API.

## v0.5.3 preview review

Reuses [Qt QCache](https://doc.qt.io/qt-6/qcache.html) and bundled FFmpeg. The optional Windows [NVIDIA path](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/ffmpeg-with-nvidia-gpu/index.html) uses CUDA decode, scale_cuda and h264_nvenc with OpenH264 software fallback. System nvidia-smi optionally reads GPU 0 usage. No new SDK, driver or media binaries distributed. Tested on RTX 4080. See docs/PREVIEW.md.

## Integrated and reused

| Component | Version and license | Integration |
| --- | --- | --- |
| [FFmpeg and libavfilter](https://github.com/FFmpeg/FFmpeg/tree/945159fc5ba05803b630b64bfe62ace6d50b85ad) | Windows CLI n8.1.3-1018-g945159fc5b, LGPLv3 build | Existing pinned upstream FFmpeg Builds package; shared filter graph for preview and export. Creative stacks use the existing executable. No filter source copied. |
| [Qt](https://download.qt.io/archive/qt/6.8/6.8.3/submodules/) | 6.8.3, LGPLv3 deployment | Existing dynamically linked UI and multimedia runtime. |
| [FFmpeg multimedia runtime](https://github.com/FFmpeg/FFmpeg/tree/b08d7969c550a804a59511c7b83f2dd8cc0499b8) | 7.1, LGPLv2.1 or later | Existing Qt Multimedia playback libraries. |
| [Visual C++ runtime](https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files) | Visual Studio 2022 toolchain, Microsoft redistribution terms | Existing app-local runtime selected by CI. |
| [Inno Setup](https://github.com/jrsoftware/issrc/tree/is-6_7_4) | 6.7.4, upstream Inno Setup license | Existing Windows installer compiler. |
| [NVIDIA System Management Interface](https://docs.nvidia.com/deploy/nvidia-smi/) | Installed NVIDIA driver utility, NVIDIA license | Windows resource panel reads GPU memory through the existing System32 utility. Cazy AI does not redistribute or install it. |
| [librosa](https://github.com/librosa/librosa/tree/0.11.0) | 0.11.0, ISC | Optional local Python provider for tempo, beat and onset detection. FFmpeg normalizes audio before analysis. Python and wheels are installed in a separate workspace environment and are outside the application installer. |
| [Rubber Band Library CLI](https://www.breakfastquay.com/rubberband/) | Official Windows 4.0.0 executable archive, GPL-2.0-or-later. See the vendor archive for third-party notices. | Local standalone process for pitch-preserving ramped clip audio. The shared renderer passes a source-to-output sample map to its R3 engine. The app discovers a managed copy or an existing executable on PATH. The runtime is outside the installer and repository. [Time map API](https://breakfastquay.com/rubberband/code-doc/classRubberBand_1_1RubberBandStretcher.html) |
| [whisper.cpp](https://github.com/ggml-org/whisper.cpp/releases/tag/v1.8.4) and [Whisper large-v3-turbo GGML](https://huggingface.co/ggerganov/whisper.cpp) | CLI v1.8.4 MIT, CUDA 11.8 on Windows. Model card MIT, q5_0 SHA-1 E050F7970618A659205450AD97EB95A18D69C9EE. CUDA binaries retain their vendor terms. | Managed local CUDA CLI extracts timed words as JSON from a normalized WAV. Reused the local CUDA 11.8 BLAS libraries to complete the vendor binary installation. Model and runtime are outside the installer and Git. |
| [Demucs](https://github.com/facebookresearch/demucs), [HTDemucs model](https://github.com/facebookresearch/demucs/blob/main/demucs/remote/files.txt), [SoundFile](https://github.com/bastibe/python-soundfile/tree/0.13.1) | Demucs 4.0.1 MIT and official checkpoint SHA-256 8726E21A993978C7BA086D3872E7608D7D5BFCA646CA4ACA459FFDA844FAA8B4. PyTorch and torchaudio 2.1.2 CUDA 12.1, BSD-3-Clause. SoundFile 0.13.1 BSD-3-Clause with bundled libsndfile under its own terms. | A dedicated Windows Python environment separates a local vocal stem for Whisper. The CLI reads the verified model from the model library without downloading during editing. The environment and weights are outside the installer and Git. |
| [Ollama](https://github.com/ollama/ollama/blob/main/LICENSE) | 0.40.16 tested, MIT | Connects over loopback to the user's existing installation through the [structured chat API](https://docs.ollama.com/capabilities/structured-outputs). Uses [installed-model inventory](https://docs.ollama.com/api/tags) and [running-model status](https://docs.ollama.com/api/ps) for Storage and Resources. Recognizes the upstream [legacy manifest and blob layout](https://github.com/ollama/ollama/blob/main/manifest/paths.go) for the offline inventory. No runtime bundled. |
| [Qwen2.5-Coder 7B Instruct](https://huggingface.co/Qwen/Qwen2.5-Coder-7B-Instruct) | Local Ollama `qwen2.5-coder:7b`, upstream model card Apache 2.0 | Tested generating registered creative actions on the RTX 4080. No weights copied or distributed. |
| [Qwen2.5-VL 7B Instruct](https://huggingface.co/Qwen/Qwen2.5-VL-7B-Instruct) | Local Ollama qwen2.5vl:7b, Apache-2.0 model card. | Local frame classification and image references via the Ollama vision and structured output APIs. Uses the existing managed model and primary-drive analysis cache. |
| [GL Transitions](https://github.com/gl-transitions/gl-transitions/tree/91bfb9a7f4142d27e6a7f95f25ea2462042a29c7) and [xfade-easing](https://github.com/scriptituk/xfade-easing/tree/b1b42ea99f9c409657049ec1f14bbefbcf22c1c7) | Pinned revisions shown in the source links, MIT for the 12 selected shaders and their expression ports | Uses the maintained RGB expression ports in the installed FFmpeg `xfade` filter. Each selected original shader header was checked for MIT and credited in [the deployment notice](licenses/GL-Transitions.txt). The render graph runs single-threaded for those ports because stock FFmpeg shares the expression evaluator's mutable registers across slices. No separate FFmpeg binary, GL loader or shader runtime is shipped. |
| [GL Transitions shader source](https://github.com/gl-transitions/gl-transitions/tree/91bfb9a7f4142d27e6a7f95f25ea2462042a29c7/transitions) | Pinned revision above. Only explicit MIT headers imported, kept verbatim. | Direct compilation through Qt OpenGL 6.8.3 and the installed desktop driver. The resource excludes runtime selection of DisplacementMap and LumaWipe until extra texture bindings exist. Original credits remain in embedded source and the [upstream license](third_party/gl-transitions/LICENSE) is deployed. |
| [ASWF OpenFX HostSupport](https://github.com/AcademySoftwareFoundation/openfx/tree/4249fe1b590a7e65caf4b1e4693b6b53220703f5/HostSupport) and [Expat](https://github.com/libexpat/libexpat/tree/R_2_7_3) | OpenFX commit `4249fe1` BSD-3-Clause, Expat 2.7.3 MIT | Hash-pinned build dependencies for the separate Windows reference test. Runs the SDK invert plugin from a test-only bundle against caller-supplied RGBA frames using adapted SDK HostSupport examples. The test dependencies are outside the production installer. |
| [OpenCV headless wheel](https://pypi.org/project/opencv-python-headless/4.12.0.88/) and [NumPy](https://github.com/numpy/numpy/tree/v2.2.6) | OpenCV 4.12.0.88, Apache-2.0, wheel tooling MIT, bundled component notices in the wheel. NumPy 2.2.6, BSD-3-Clause. | Local Windows x64 Python environment on the active drive for Studio's CPU Vector Motion. |
| [Tesseract OCR](https://github.com/tesseract-ocr/tesseract) and [English trained data](https://github.com/tesseract-ocr/tessdata) | Existing Windows executable 5.5.3.20260724, Apache-2.0 upstream. | Reuses the local executable for English party HUD crops and supporting battlefield digit recognition. The installer leaves the OCR executable and its data in their existing installation. The gameplay worker reuses the existing OpenCV environment and packaged FFmpeg. |
| [RIFE ncnn Vulkan](https://github.com/nihui/rife-ncnn-vulkan/releases/tag/20221029) | Windows release 20221029 with RIFE v4.6. CLI MIT. No redistribution of model weights in Cazy AI. | The original Quality Lab worker discovers the official local Vulkan runtime and weights under managed dependencies. The downloaded release archive SHA-256 is D8E4D772D26CD8006EF0AD0BC82EB191B53C68677D1AE2F42506D74CBBBEA606. |
| [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN/releases/tag/v0.2.5.0) | Release v0.2.5.0, Windows ncnn Vulkan build 20220424. Project BSD-3-Clause. No redistribution of model weights in Cazy AI. | The original Quality Lab worker invokes the local official Windows package for Anime and General regeneration. The downloaded release archive SHA-256 is ABC02804E17982A3BE33675E4D471E91EA374E65B70167ABC09E31ACB412802D. |
| [RealBasicVSR](https://github.com/ckkelvinchan/RealBasicVSR/tree/b908e08323c84e96b08f0d58621026ab27f56bcb) | Pinned source Apache-2.0. Author's local checkpoint SHA-256 F2D73C0FE3E33869C812F608BE77CBDBFC356443B718B78C9A6CB97027CE5DE7. | Original CUDA inference CLI, with an argument spelling adapter in the existing Quality Lab bridge. Upstream source, runtime and weights are local only. |
| [PyTorch CUDA 11.8](https://download.pytorch.org/whl/cu118/torch/) and [MMCV](https://github.com/open-mmlab/mmcv/tree/v1.7.2) | PyTorch 2.0.0 and torchvision 0.15.1 CUDA 11.8 builds, BSD-3-Clause. MMCV Full 1.7.2 and [MMEditing](https://pypi.org/project/mmedit/0.16.0/) 0.16.0, Apache-2.0. | Isolated Windows Python 3.11 for the pinned RealBasicVSR CLI. NumPy 1.26.4 and OpenCV 4.11.0.86 in this environment. Runtime is outside the installer. |

See [THIRD_PARTY.md](THIRD_PARTY.md) for pinned build recipes, notices and corresponding source. The shipped filter list is narrower than the online manual. This checkpoint replaced unavailable `eq` with `lutyuv` and `hue`, and exercised the resulting stack on Windows. [FFmpeg filter documentation](https://ffmpeg.org/ffmpeg-filters.html)

Timeline velocity interpolation invokes the bundled FFmpeg `minterpolate` filter with bidirectional block-motion estimation and scene-change detection. Its output can pass through the same Studio Vector Motion implementation used for dense optical-flow blur. The retimed intermediate uses FFV1 and the Studio Quality Lab rendering algorithms remain untouched. [FFmpeg filter documentation](https://ffmpeg.org/ffmpeg-filters.html#minterpolate)

The local Ollama vision adapter passes ordered JPEG frames with explicit timestamps for short gameplay actions. It uses the installed Qwen2.5-VL weights and the provider's image request interface. [Qwen2.5-VL technical report](https://arxiv.org/abs/2502.13923)

Vision selection accepts compatible local Qwen3-VL 4B and 8B Ollama tags with the same adapter. The real Windows validation here used the already installed Qwen2.5-VL 7B model. [Qwen3-VL](https://github.com/QwenLM/Qwen3-VL)

## Candidate assessment

These are research candidates. No versions or weights are selected, imported, or approved for redistribution.

| Candidate | Evaluation and integration decision |
| --- | --- |
| [OpenFX](https://github.com/AcademySoftwareFoundation/openfx), [Natron](https://github.com/NatronGitHub/Natron), [MLT](https://github.com/mltframework/mlt) | OpenFX is the strongest plugin-host candidate for breadth. Compare its reference host with Natron and MLT before choosing reusable host code. Windows hosting needs clip-image and parameter suites, render lifecycle, time/region requests and plugin-declared thread safety. Start with an isolated trusted CPU filter and measure the cost of frame transport. Plugin licenses are separate from the API and host licenses. [OpenFX render specification](https://openfx.readthedocs.io/en/main/Reference/ofxRendering.html) [MLT filter inventory](https://www.mltframework.org/plugins/PluginsFilters/) |
| [Frei0r](https://github.com/dyne/frei0r), [VapourSynth](https://github.com/vapoursynth/vapoursynth) | Reusable plugin collections. Check exact Windows ABI, plugin licenses, and seek behavior. The installed FFmpeg variant is the baseline, so wrappers that require unavailable build options need separate compatibility and licensing review. |
| [GL Transitions](https://github.com/gl-transitions/gl-transitions), [OBS](https://github.com/obsproject/obs-studio), [ReShade](https://github.com/crosire/reshade) | For the remainder of the shader collections, compare an isolated GPU shader host with existing approaches such as [ffmpeg-concat](https://github.com/transitive-bullshit/ffmpeg-concat) and the documented FFmpeg GL adapter. Inspect each file's license and texture, alpha and color conventions before importing. The pinned Windows FFmpeg build lacks `gltransition`. |
| [libplacebo](https://github.com/haasn/libplacebo), [Movit](https://movit.sesse.net/), [FidelityFX](https://gpuopen.com/fidelityfx/) | GPU candidates for scaling, grading and post-processing. MLT documents D3D11 support for libplacebo on Windows, which makes it the first GPU portability experiment. Benchmark transfer overhead and HDR output on the RTX 4080. [MLT GPU render docs](https://www.mltframework.org/plugins/FilterPlacebo-render/) |
| [OpenCV](https://github.com/opencv/opencv), [NVIDIA Optical Flow SDK](https://developer.nvidia.com/opticalflow/download), [NVIDIA Video Effects and RTX Video](https://docs.nvidia.com/video-technologies/index.html) | Compare software and RTX flow for occlusions, vector accuracy, Windows driver/API availability and VRAM usage. Verify SDK redistribution terms independently. This machine previously showed OpenCV only in other apps' Python environments. |
| [OpenColorIO](https://github.com/AcademySoftwareFoundation/OpenColorIO), [OpenTimelineIO](https://github.com/AcademySoftwareFoundation/OpenTimelineIO) | Candidates for managed color and timeline interchange respectively. Neither replaces the project model or compositor. Test round-trip metadata and color transforms independently. |
| [RIFE](https://github.com/hzwer/ECCV2022-RIFE), [RAFT](https://github.com/princeton-vl/RAFT), [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) | Interpolation, optical flow and restoration candidates. Check exact checkpoint licenses, inference provider support and RTX 4080 throughput before integration. |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime), [TensorRT](https://github.com/NVIDIA/TensorRT) | Evaluate ONNX Runtime Windows providers first and TensorRT when measurements justify it. Runtime licenses, GPU redistributables and model weights require separate checks. |
| [Whisper](https://github.com/openai/whisper), [Whisper model card](https://huggingface.co/openai/whisper-large-v3), [whisper.cpp](https://github.com/ggml-org/whisper.cpp), [Demucs](https://github.com/facebookresearch/demucs), [Segment Anything](https://github.com/facebookresearch/segment-anything), [SAM 2](https://github.com/facebookresearch/sam2) | Candidate speech, source separation, and segmentation stacks. Consider whisper.cpp as a native Windows adapter and compare maintained forks/providers for separation. Verify model-specific licenses before acquisition. Local Ollama text models are suitable candidates for planning, with no local vision or speech runtime confirmed in the project environment. |

Before adopting a candidate, record its exact revision, applicable code and asset licenses, Windows build results, render quality and performance comparison, and planned integration method. No new runtimes, shaders, or model weights were required for this checkpoint.

## AAC stereo channel-label continuity — v0.4.5

Reuse FFmpeg's documented [channelmap filter](https://ffmpeg.org/ffmpeg-filters.html#channelmap), mapping two physical channels by index to FL/FR. Perform export normalization in a simple float-PCM decode before the time-based mixer; metadata-triggered filtergraph reinitialization must not reset timeline clocks. Verified with the reported AAC input and a generated channel-separation fixture. Existing mono/multichannel downmix paths remain unchanged. No new library or redistribution dependency.

## Local model preparation — December 5, 2026

Official Ollama models [Qwen3-VL 8B Instruct](https://ollama.com/library/qwen3-vl:8b-instruct) and [Qwen3 14B](https://ollama.com/library/qwen3:14b) were downloaded to managed primary storage and returned local generation responses on Windows. Model files remain external to the repository and installer. The existing Whisper large-v3-turbo Q5 and Demucs models/runtimes are reused. More complete reference-style analysis and review-loop integration require separate implementation and verification.

## Reference lyric typography - v0.4.6

Reuse the installed Windows Ollama service and locally downloaded Qwen3-VL 8B Instruct (fallback: compatible Qwen2.5-VL). The official [Qwen3-VL repository](https://github.com/QwenLM/Qwen3-VL) is Apache-2.0; [Ollama vision](https://docs.ollama.com/capabilities/vision) accepts base64 image data and [structured outputs](https://docs.ollama.com/capabilities/structured-outputs) accepts a JSON schema. No upstream source, runtime or weights are added to the installer. The current Windows model manifest identifies the installed model; runtime selection requires a local compatible tag, digest and bounded model size. Evaluate actual visual observations rather than relying on model confidence alone.

Decode six bounded reference samples with the existing pinned FFmpeg build and enlarge central lettering using Qt. Analyze each frame independently to avoid losing layout changes in a multi-image summary. Reuse FFmpeg's documented [blend](https://ffmpeg.org/ffmpeg-filters.html#blend_002c-tblend) Difference mode with the existing alpha-preserving composition path. Qt and FFmpeg distribution/license terms are unchanged. Windows synthetic checks verified inversion inside glyphs, unaffected background, saved project compatibility and preview/export parity. Real reference and end-to-end model checks remain separate from deterministic CI; no models are downloaded by tests.

### v0.4.7 timeline interaction and preview batching

Reuses installed Qt 6.8.3 Widgets mouse events, painting, timers and scrollbars on Windows/MSVC. Official Qt QMouseEvent documentation and the VEGAS Pro event-selection manual informed interaction behavior only; no third-party implementation was copied. Existing FFmpeg composition and fade filters are unchanged. No new dependency, binary, model, license or redistribution requirement. Validation: dedicated viewport gesture regression plus existing shared render tests and Windows CI.

### v0.4.11 proxy, audio and transcript timing

Reuses bundled FFmpeg scale and volume evaluation with OpenH264 and Qt 6.8 audio-buffer output. The preview render planner reuses its existing window budget. Transcript matching reuses the installed Demucs/Whisper workflow and word timestamp output. No dependency, license or model additions. References: https://ffmpeg.org/ffmpeg-filters.html, https://doc.qt.io/qt-6/qaudiobufferoutput.html, https://github.com/ggml-org/whisper.cpp/blob/master/examples/cli/README.md.

### Creative expansion look pack A

Reuses the existing pinned LGPL FFmpeg CLI and its documented [`hue`](https://ffmpeg.org/ffmpeg-filters.html#hue) and [`lut, lutrgb, lutyuv`](https://ffmpeg.org/ffmpeg-filters.html#lut_002c-lutrgb_002c-lutyuv) filters. Original fixed-strength color expressions use nominal limited-range YUV levels. No external code, shader, binary, or new license is added. Candidate expressions were exercised using Linux FFmpeg 7.1.5; pinned Windows build, image parity and performance remain unverified until CI and hardware checks.

## 3D Studio

Local MediaPipe body capture and Blender retargeting drive a Three.js viewport and transparent render. Tested dependencies and alternatives are in the [3D Studio research record](docs/3D_STUDIO_RESEARCH.md).

## v0.5.0 Composition Studio

Reuses Qt 6.8.3 QPainter/QImage, existing FFmpeg QTRLE alpha export, existing Blender 5.3 backend and local Ollama. No additional runtime shipped. Real Windows rendering and Blender scene verification passed. Future nested timeline interchange can evaluate OpenTimelineIO's stack and track model (Apache-2.0).

## Montage analysis dependencies

OpenCV and SciPy run in the existing Motion Studio environment. Optional OCR uses the pinned RapidOCR 1.4.4 wheel and its PP-OCRv4 models. See docs/montage-replicator.md for sources and runtime details.

## Reference pose review

RTMW 2D and HumanArt YOLOX use local ONNX weights through rtmlib 0.0.16. The optional review pack is placed beside the existing Motion Studio runtime. Weights and their redistributability remain under review. No weights ship in the CAI installer. MMD Tools Append 4.5.14 loaded in Blender 5.3 during a local compatibility check.

## Native delivery cadence

The existing FFmpeg [trim](https://ffmpeg.org/ffmpeg-filters.html#trim), [fps](https://ffmpeg.org/ffmpeg-filters.html#fps-1) and [settb](https://ffmpeg.org/ffmpeg-filters.html#settb_002c-asettb) documentation informed frame-count trimming on complete edited masters. A second decoder runs only during the optional [delivery check](docs/QUALITY_TEST_RENDER.md#checking-delivery-cadence). No new binaries or media are shipped.

## Reusable finishing settings

The [Final Cut Pro video preset workflow](https://support.apple.com/en-sg/guide/final-cut-pro/ver462c2078f/mac), [audio preset workflow](https://support.apple.com/en-mide/guide/final-cut-pro/ver0c10d9e81/mac) and [Premiere effect preset workflow](https://helpx.adobe.com/sg/premiere/desktop/add-video-effects/apply-video-effects/create-effect-presets.html) informed selective capture and application. CAI's implementation uses its own project history and existing [Qt 6.8 settings](https://doc.qt.io/qt-6.8/qsettings.html), with a data-only transfer format. It intentionally leaves all animation timing untouched. No third-party preset, renderer, code, license or asset is added.
