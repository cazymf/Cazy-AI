# Windows OpenFX reference render

Run these commands from a Visual Studio x64 developer terminal at the repository root.

```powershell
cmake -S tools/openfx-smoke -B build/openfx-smoke -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/openfx-smoke
ctest --test-dir build/openfx-smoke --output-on-failure
```

The check builds the pinned ASWF HostSupport library and its invert fixture. It sends a 3 × 2 RGBA frame to the Windows worker and compares every output byte. It also checks invalid frame sizes and refuses to overwrite an existing output.

Set `OFX_PLUGIN_PATH` to the trusted fixture directory from the build tree, then run `CazyOfxHostCheck WIDTH HEIGHT input.rgba output.rgba`. The worker reads and writes one tightly packed, top-down, 8-bit RGBA frame. In the worker, the source is frame 0 at scale 1 and uses square pixels. The official invert fixture processes all four channels. The worker tests this CPU path independently of the editor.

The generated host source excludes the SDK's default Windows plugin directories. Keep external plugin discovery opt-in and out of the editor process when adding a production adapter. The test worker supports the SDK fixture only. Timeline dispatch, parameter mapping and persistent worker sessions are future work.
