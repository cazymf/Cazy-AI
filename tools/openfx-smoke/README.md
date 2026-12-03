# Windows OpenFX reference render

Run these commands from a Visual Studio x64 developer terminal at the repository root.

```powershell
cmake -S tools/openfx-smoke -B build/openfx-smoke -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/openfx-smoke
ctest --test-dir build/openfx-smoke --output-on-failure
```

The check builds the pinned ASWF HostSupport library and its invert fixture. It sends two distinct 3 × 2 RGBA frames to the Windows worker and compares every output byte. It also checks invalid frame sizes and refuses to overwrite an existing output.

Set `OFX_PLUGIN_PATH` to the trusted fixture directory from the build tree, then run `CazyOfxHostCheck WIDTH HEIGHT input.rgba output.rgba [FPS]`. The worker reads and writes a sequence of tightly packed, top-down, 8-bit RGBA frames. It infers the frame count from the input length and keeps one plugin instance for the sequence. Frames use scale 1 and square pixels. FPS defaults to 25. The official invert fixture processes all four channels. The worker tests this CPU path independently of the editor.

The generated host source excludes the SDK's default Windows plugin directories. Keep external plugin discovery opt-in and out of the editor process when adding a production adapter. The test worker supports the SDK fixture only. Timeline dispatch, parameter mapping, and temporal access outside the current frame are future work.
