# Third-party software

The renderer includes selected MIT-licensed GL Transitions expression ports. The installer carries the [author credits and license texts](licenses/GL-Transitions.txt). [Pinned source and integration details](THIRD_PARTY_CATALOG.md)

## Qt 6.8.3

Cazy AI dynamically links to Qt Core, Gui, Widgets, Network, and Multimedia. The deployment also includes Qt platform, multimedia, and image-format plugins and their dependencies. The Qt libraries in this package use the GNU Lesser General Public License version 3 and can be replaced with interface-compatible builds. The installer includes the license texts and available Qt SDK component and build notices in `licenses`.

- [Qt Base v6.8.3 source](https://github.com/qt/qtbase/tree/c07c2d5a527a644d36e7853d55132ae38921682f)
- [Qt Multimedia v6.8.3 source](https://github.com/qt/qtmultimedia/tree/2bf1135261bf0c346c88005c2c4d53efc0d2edd9)
- [Qt SVG v6.8.3 source and additional Qt source archives](https://download.qt.io/archive/qt/6.8/6.8.3/submodules/)
- [Qt license information](https://doc.qt.io/qt-6.8/licensing.html)

## FFmpeg

Cazy AI uses FFmpeg for preview and export. FFmpeg is a project of the FFmpeg developers and a trademark of Fabrice Bellard.

### Preview libraries

Qt Multimedia loads its FFmpeg 7.1 shared libraries from the Cazy AI application directory. Those FFmpeg libraries use the GNU Lesser General Public License version 2.1 or later. A copy is in `licenses/Qt-FFmpeg-LGPL-2.1.txt`.

- [FFmpeg 7.1 corresponding source](https://github.com/FFmpeg/FFmpeg/tree/b08d7969c550a804a59511c7b83f2dd8cc0499b8)
- [Qt's FFmpeg build instructions](https://doc.qt.io/qt-6.8/qtmultimedia-building-ffmpeg.html)

The Qt 6.8.3 Windows preview libraries report these FFmpeg configure options.

```text
--prefix=installed --disable-programs --disable-doc --disable-debug --enable-network
--disable-lzma --enable-pic --disable-vulkan --disable-v4l2-m2m --disable-decoder=truemotion1
--toolchain=msvc --enable-shared --disable-static
```

### Export tools

Cazy AI uses the FFmpeg and FFprobe command-line programs from the November 30, 2026 FFmpeg Builds release. Setup verifies any existing copy in `tools/ffmpeg` and obtains missing tools directly from the upstream archive below after checking its pinned SHA-256. The upstream LGPL build uses `--enable-version3` and includes the GNU Lesser General Public License version 3 in `tools/ffmpeg/LICENSE.txt`. Run `tools/ffmpeg/ffmpeg.exe -buildconf` for the full build configuration. The GNU General Public License version 3 text is in `licenses/GPL-3.0.txt`.

The optional Windows x64 reader for thumbnails and interactive seeking also loads the replaceable shared libraries from this same FFmpeg 8.1.3 package under `tools/ffmpeg`. It uses libavformat, libavcodec, libavutil and libswscale. Their DLLs remain separate from Qt Multimedia's FFmpeg 7.1 libraries. No modified FFmpeg source or statically linked codec is included. The reader can be disabled at build time with `CAZY_FAST_SEEK=OFF`.

- [FFmpeg corresponding source at commit 945159fc5b](https://github.com/FFmpeg/FFmpeg/tree/945159fc5ba05803b630b64bfe62ace6d50b85ad)
- [FFmpeg Builds recipe and dependency scripts at the binary release commit](https://github.com/FFmpeg-Builds/FFmpeg-Builds/tree/c749f2e6531ef8ff4b83c5babe7af739d5243aa6)
- [Upstream Windows x64 LGPL shared archive](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-11-30-12-45/ffmpeg-n8.1.3-1018-g945159fc5b-win64-lgpl-shared-8.1.zip)

## Windows packaging

The Microsoft Visual C++ runtime is redistributed under the applicable [Microsoft Visual Studio redistribution terms](https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files). [Inno Setup](https://jrsoftware.org/isinfo.php) builds the Windows installer.

## 3D Studio dependencies

- [MediaPipe and the Heavy pose model](https://ai.google.dev/edge/mediapipe/solutions/vision/pose_landmarker) are downloaded during first-run setup. The CAI installer contains no model weights.
- [Three.js](https://github.com/mrdoob/three.js/tree/r181) (MIT) is embedded for local preview. The [WebView2 SDK](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.3537.50) supplies the static loader. Their notices ship under licenses/. The WebView2 Runtime is a separate system dependency.
- [Blender](https://www.blender.org/about/license/) runs separately and is not redistributed by CAI. See the [engineering record](docs/3D_STUDIO_RESEARCH.md) for exact interpreter dependencies and test assets.
