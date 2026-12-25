# Third-party catalog

## Precision editing

Reuses the shipped Qt 6.8.3 libraries, the pinned FFmpeg executable below and the current [GL Transitions](https://github.com/gl-transitions/gl-transitions) bundle with its existing per-file notices. No external effect packs, models or vendor UI assets were copied. The graph, retiming and stack editor are CAI implementations. See the [comparison and test notes](docs/PRECISION_EDITING.md). On Windows with RTX 4080 the shader sweep compiled and drew all 450 entries. This checks availability on one driver. Animated tiles use cached frames from the renderer.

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
