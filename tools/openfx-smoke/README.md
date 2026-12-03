# Windows OpenFX reference render

Run these commands from a Visual Studio x64 developer terminal at the repository root.

```powershell
cmake -S tools/openfx-smoke -B build/openfx-smoke -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/openfx-smoke
ctest --test-dir build/openfx-smoke --output-on-failure
```

The check builds the pinned ASWF HostSupport library and its invert fixture. It runs the host against the build tree's fixture bundle and verifies the rendered pixel. It leaves the example's PAL frame generator in place. There is no timeline adapter or system-wide plugin installation.

The generated host source uses the current fixture identifier and excludes the SDK's default Windows plugin directories. Keep external plugin discovery opt-in and out of the editor process when adding a production adapter.
