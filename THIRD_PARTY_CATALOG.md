# Third-party catalog

## Integrated and reused

| Component | Version and license | Integration |
| --- | --- | --- |
| [FFmpeg and libavfilter](https://github.com/FFmpeg/FFmpeg/tree/945159fc5ba05803b630b64bfe62ace6d50b85ad) | Windows CLI n8.1.3-1018-g945159fc5b, LGPLv3 build | Existing pinned upstream FFmpeg Builds package; shared filter graph for preview and export. Creative stacks use the existing executable. No filter source copied. |
| [Qt](https://download.qt.io/archive/qt/6.8/6.8.3/submodules/) | 6.8.3, LGPLv3 deployment | Existing dynamically linked UI and multimedia runtime. |
| [FFmpeg multimedia runtime](https://github.com/FFmpeg/FFmpeg/tree/b08d7969c550a804a59511c7b83f2dd8cc0499b8) | 7.1, LGPLv2.1 or later | Existing Qt Multimedia playback libraries. |
| [Visual C++ runtime](https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files) | Visual Studio 2022 toolchain, Microsoft redistribution terms | Existing app-local runtime selected by CI. |
| [Inno Setup](https://github.com/jrsoftware/issrc/tree/is-6_7_4) | 6.7.4, upstream Inno Setup license | Existing Windows installer compiler. |
| [Ollama](https://github.com/ollama/ollama/blob/main/LICENSE) | 0.40.16 tested, MIT | Connects over loopback to the user's existing installation through the [structured chat API](https://docs.ollama.com/capabilities/structured-outputs). No runtime bundled. |
| [Qwen2.5-Coder 7B Instruct](https://huggingface.co/Qwen/Qwen2.5-Coder-7B-Instruct) | Local Ollama `qwen2.5-coder:7b`, upstream model card Apache 2.0 | Tested generating registered creative actions on the RTX 4080. No weights copied or distributed. |

See [THIRD_PARTY.md](THIRD_PARTY.md) for pinned build recipes, notices and corresponding source. The shipped filter list is narrower than the online manual. This checkpoint replaced unavailable `eq` with `lutyuv` and `hue`, and exercised the resulting stack on Windows. [FFmpeg filter documentation](https://ffmpeg.org/ffmpeg-filters.html)

## Candidate assessment

These are research candidates. No versions or weights are selected, imported, or approved for redistribution.

| Candidate | Evaluation and integration decision |
| --- | --- |
| [OpenFX](https://github.com/AcademySoftwareFoundation/openfx), [Natron](https://github.com/NatronGitHub/Natron), [MLT](https://github.com/mltframework/mlt) | OpenFX is the strongest plugin-host candidate for breadth. Compare its reference host with Natron and MLT before choosing reusable host code. Windows hosting needs clip-image and parameter suites, render lifecycle, time/region requests and plugin-declared thread safety. Start with an isolated trusted CPU filter and measure the cost of frame transport. Plugin licenses are separate from the API and host licenses. [OpenFX render specification](https://openfx.readthedocs.io/en/main/Reference/ofxRendering.html) [MLT filter inventory](https://www.mltframework.org/plugins/PluginsFilters/) |
| [Frei0r](https://github.com/dyne/frei0r), [VapourSynth](https://github.com/vapoursynth/vapoursynth) | Reusable plugin collections. Check exact Windows ABI, plugin licenses, and seek behavior. The installed FFmpeg variant is the baseline, so wrappers that require unavailable build options need separate compatibility and licensing review. |
| [GL Transitions](https://github.com/gl-transitions/gl-transitions), [OBS](https://github.com/obsproject/obs-studio), [ReShade](https://github.com/crosire/reshade) | Candidate shader and transition collections. Inspect each source file's license and texture, alpha and color conventions before importing. Prefer scoped shader assets over pulling in a streaming engine or injection framework. |
| [libplacebo](https://github.com/haasn/libplacebo), [Movit](https://movit.sesse.net/), [FidelityFX](https://gpuopen.com/fidelityfx/) | GPU candidates for scaling, grading and post-processing. MLT documents D3D11 support for libplacebo on Windows, which makes it the first GPU portability experiment. Benchmark transfer overhead and HDR output on the RTX 4080. [MLT GPU render docs](https://www.mltframework.org/plugins/FilterPlacebo-render/) |
| [OpenCV](https://github.com/opencv/opencv), [NVIDIA Optical Flow SDK](https://developer.nvidia.com/opticalflow/download), [NVIDIA Video Effects and RTX Video](https://docs.nvidia.com/video-technologies/index.html) | Compare software and RTX flow for occlusions, vector accuracy, Windows driver/API availability and VRAM usage. Verify SDK redistribution terms independently. This machine previously showed OpenCV only in other apps' Python environments. |
| [OpenColorIO](https://github.com/AcademySoftwareFoundation/OpenColorIO), [OpenTimelineIO](https://github.com/AcademySoftwareFoundation/OpenTimelineIO) | Candidates for managed color and timeline interchange respectively. Neither replaces the project model or compositor. Test round-trip metadata and color transforms independently. |
| [RIFE](https://github.com/hzwer/ECCV2022-RIFE), [RAFT](https://github.com/princeton-vl/RAFT), [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) | Interpolation, optical flow and restoration candidates. Check exact checkpoint licenses, inference provider support and RTX 4080 throughput before integration. |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime), [TensorRT](https://github.com/NVIDIA/TensorRT) | Evaluate ONNX Runtime Windows providers first and TensorRT when measurements justify it. Runtime licenses, GPU redistributables and model weights require separate checks. |
| [Whisper](https://github.com/openai/whisper), [Whisper model card](https://huggingface.co/openai/whisper-large-v3), [whisper.cpp](https://github.com/ggml-org/whisper.cpp), [Demucs](https://github.com/facebookresearch/demucs), [Segment Anything](https://github.com/facebookresearch/segment-anything), [SAM 2](https://github.com/facebookresearch/sam2) | Candidate speech, source separation, and segmentation stacks. Consider whisper.cpp as a native Windows adapter and compare maintained forks/providers for separation. Verify model-specific licenses before acquisition. Local Ollama text models are suitable candidates for planning, with no local vision or speech runtime confirmed in the project environment. |

Before adopting a candidate, record its exact revision, applicable code and asset licenses, Windows build results, render quality and performance comparison, and planned integration method. No new runtimes, shaders, or model weights were required for this checkpoint.
