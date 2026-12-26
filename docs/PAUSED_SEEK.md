# Paused frame timing and accuracy

## What was slow

For a long GOP, finding one frame can require decoding hundreds of pictures since the last seek point. On a graded clip the paused viewer decoded that group for the first picture. It then waited 75 ms and the filter worker decoded the source again, including extra preroll for reordered frames. Changing brightness on a parked shutter paid much of the same cost again. Looking only at playback FPS hid both delays.

## What changed

- For progressive AVC in an ISO media container with reordered frames, the reader can skip decoding non-reference pictures more than 65 ms before the requested edge. A later packet timestamp than the selected picture may indicate a variable-rate hold. In that case it retries with full decoding and disables the shortcut for that reader. Opening a thumbnail never uses this shortcut.
- The render worker can take up to four unscaled source samples or 24 MiB per batch from the native reader. A batch can contain the short history for a shutter or multiple layers with matching dimensions and colour tags. The renderer resolves the active layers, validates generation, stream and each upper sample boundary, then assigns the corresponding raw frames to the normal effects graph. A separate FFmpeg file input remains available for any layer that does not match. The production movie export always reads its own sources.
- The bytes are original YUV planes. A displayed draft, a low-resolution index and a cached composite cannot be used as input. A keyframe whose shutter reaches into the previous GOP can appear before the history read finishes. The reader retains only its last bounded batch for inspector changes, with the normal idle expiry. The viewer can cancel superseded work. A failed pipe attempt gets one file retry if the requested source still matches.
- Eligible content is square-pixel, progressive 8-bit YUV420P AVC or HEVC with zero stream offset and ordinary SDR tags. Rotation, HDR conversion, alpha, long shutters, fractional trim phase, speed changes, optical flow, transitions, Studio effects and incompatible layers can still take the file path. The existing NVIDIA index and the project format are unchanged.

## Reproduce

Use a Windows x64 Release build with Qt, the pinned media tools and the optional reader DLLs. Run from the project root with a fresh output path outside the repository. Keep the editor's FFmpeg tools on PATH. Provide an independent FFmpeg with libx264 for synthetic fixtures and cross-decoding. The harness uses the Python 3.10+ standard library.

```powershell
ctest --test-dir $build --output-on-failure -R '^(interactive-frames|paused-frame|preview-cache|velocity-seek|trim-phase)$'
python -B tests/cold_seek_benchmark.py --test "$build\CazyCreativeTest.exe" --ffmpeg "$fixtureTools\ffmpeg.exe" --ffprobe "$mediaTools\ffprobe.exe" --output $freshDirectory --full --require-native
```

For the paired comparison, build the parent production source (`0019ce0`) with only the `--measure-seeks` harness, its declaration in `tests/creative_render_test.cpp` and the corresponding CMake source entry. Add `--baseline "$before\CazyCreativeTest.exe"` to the command. Use the same runtime libraries for both builds. Omit `--require-native` when intentionally testing a portable build. The default shorter benchmark runs the title, shutter and inset cases.

Each case saves and reopens its own timeline, seeks to 13 positions and captures both first and final pictures. The shutter cases also change brightness at each parked position. Timing ends when the requested image arrives from `PausedTimeline`. It excludes application startup, PNG writing and physical monitor presentation. The first jump includes opening the recording. The temporary NVIDIA index is disabled, while the OS file cache is left intact. Compare distributions on the same machine. CPU scheduling, other apps and library startup can affect any single run.

The synthetic strips encode 12 bits of the original frame index before dropping frames for the variable-rate fixture. The test checks packet timestamps, keyframes and source markers, decodes every output frame independently, checks the inset's own clock, verifies blend levels across four shutter samples, and checks title pixels on a dark control area. A rotated fixture moves the strip from the top to a side. Paired tests also require identical first, final and readjusted pixels in both builds. `results.json` records first-jump, median and p90 milliseconds in first picture, final picture and optional inspector-adjustment order.

## Local evidence

Windows 10 x64, i9-13900KF, 64 GiB RAM, RTX 4080, Qt 6.8.3 and the pinned FFmpeg 8.1.3 libraries. An independent FFmpeg 7.1 build generated the AVC fixtures and decoded exports. The timeline canvas was 1920×1080 or portrait equivalent. Most checks used a 640×360 viewer. Maximum used the full 1920×1080 canvas. A separate exploratory 27-position decoder test measured 83–99 ms CPU, 246–249 ms CUDA and 253 ms D3D11VA median across two passes on 1440p120 long-GOP footage. These are isolated random seeks with a CPU display image. They say little about streaming throughput or the value of the NVIDIA short-GOP cache.

Read each arrow as baseline → revision. The first-jump column shows first/final in each build. The final column is the largest sampled mean absolute RGB difference from the decoded MP4, on a 0–255 scale.

| Fixture and timeline FPS | First jump, first/final (ms) | Median first (ms) | Median final (ms) | p90 final (ms) | Max RGB MAE |
|---|---:|---:|---:|---:|---:|
| 1440p120 grade & title → 60 | 207.2 / 834.2 → 192.1 / 323.7 | 123.3 → 95.4 | 683.5 → 206.6 | 834.2 → 240.4 | 0.369 |
| Same, 1080p Maximum → 60 | 200.2 / 868.5 → 198.1 / 390.1 | 127.0 → 108.6 | 728.5 → 258.4 | 845.9 → 325.7 | 0.135 |
| 1440p120 four-sample blur → 60 | 170.4 / 777.2 → 163.5 / 291.8 | 109.6 → 90.7 | 628.2 → 260.3 | 778.3 → 311.5 | 0.419 |
| 1440p120 inset & title → 60 | 244.3 / 952.4 → 242.0 / 380.7 | 203.2 → 207.4 | 877.9 → 289.0 | 952.4 → 316.5 | 0.401 |
| 55 s 1080p60 grade & title → 60 | 75.8 / 371.0 → 73.2 / 189.6 | 45.8 → 48.3 | 329.4 → 123.6 | 432.6 → 189.6 | 0.358 |
| 1440p120 grade & title → 24 | 185.8 / 779.3 → 163.8 / 268.1 | 115.1 → 87.0 | 659.1 → 189.9 | 762.8 → 237.2 | 0.286 |
| 1440p120 grade & title → 30 | 177.9 / 779.3 → 172.7 / 285.0 | 104.2 → 89.6 | 614.2 → 184.0 | 738.5 → 248.7 | 0.309 |
| 1440p120 grade & title → 120 | 188.0 / 785.0 → 162.6 / 269.4 | 121.8 → 104.9 | 704.1 → 204.3 | 747.5 → 242.1 | 0.502 |
| 1440p120 trim → 60 | 230.6 / 891.5 → 152.7 / 242.4 | 95.5 → 62.5 | 660.5 → 133.3 | 837.0 → 242.4 | 0.354 |
| 1440p120 clean → 60 | 220.6 / 220.6 → 143.9 / 143.9 | 124.4 → 84.9 | 124.4 → 84.9 | 172.3 → 134.8 | 2.735 |
| 720p variable grade & title → 60 | 39.7 / 254.4 → 39.1 / 147.2 | 22.2 → 22.1 | 301.1 → 112.7 | 385.0 → 177.8 | 0.295 |
| 720p variable trim → 30 | 26.7 / 220.5 → 22.8 / 110.1 | 26.7 → 24.5 | 250.8 → 96.2 | 366.6 → 179.9 | 0.212 |
| 720p variable blur → 30 | 21.3 / 208.1 → 21.8 / 116.1 | 21.3 → 21.8 | 241.3 → 149.0 | 365.8 → 196.5 | 0.318 |
| Variable with 90° rotation → 30 | 23.4 / 196.2 → 24.3 / 194.3 | 22.1 → 22.4 | 231.2 → 224.6 | 323.1 → 347.5 | 0.210 |

Both builds passed 12,856 independently decoded frame checks each. All 182 first pictures, 182 settled pictures and 26 additional parked edits matched the baseline pixel for pixel. The native source handoff completed all 156 eligible settled frames and all 26 parked edits. Independent file refinement remained in use for the rotated fixture. The clean clip settled directly. Brightness changes with an active four-frame shutter took 572.9 → 83.1 ms median on 1440p120 and 228.6 → 61.4 ms median on variable-rate material.

These results concern specific synthetic edits. The largest benefit came from avoiding the second decode. Initial picture latency varied, especially on layered and rotated footage. No speed guarantee applies to every clip. The test does not cover device presentation latency, audio playback, unrelated project changes or media replaced with identical size, modification and creation timestamps.

## Static zoom and repeated edits

The viewer, live sampler and delivery graph previously reduced the entire source to the viewer or canvas before enlarging it. This erased fine edges even when there were enough source pixels. On an otherwise plain Fit video with square pixels, matching aspect and a larger unrotated SDR source, the graph can resize once to the final geometry. A centered one-to-one crop discards hidden margins first. Opaque limited-range BT.709 YUV420P retains its original planes through this crop. A fully tagged one-layer native picture can complete directly at one-to-one scale. Alpha, fades, HDR conversion, rotation, masks, clip effects and animation retain the processing they require. An incomplete colour declaration takes the normal colour conversion path.

The limited live sampler paints the visible portion of a centered zoom into a viewer-sized image. The paused draft can allocate a larger display sample up to 4096 × 2160 pixels by area. Beyond that, the draft uses the normal size and the production graph handles the final picture. The viewer keeps two exact edit snapshots for comparisons and a single 128 MiB image cost budget. A hit requires the same effective dimensions, frame index, frame rate, maximum-quality flag and intact source stamps. A third edit evicts the older alternative. A project change or explicit clear releases both.

For a paired measurement build `b84d1b9` with only the current `tests/cold_seek_test.cpp` substituted. The script uses the same tool arguments and fresh-output convention as above. Omit `--baseline` to test only the new build.

```powershell
ctest --test-dir $build --output-on-failure -R '^(responsive-editing|interactive-frames|preview-safety|preview-cache)$'
python -B tests/paused_edits_benchmark.py --test "$build\CazyCreativeTest.exe" --baseline "$oldBuild\CazyCreativeTest.exe" --ffmpeg "$fixtureTools\ffmpeg.exe" --ffprobe "$mediaTools\ffprobe.exe" --output $freshDirectory --require-native
```

The test creates a two-second 2560 × 1440, 24 fps source with a striped band, an offset white marker and six bits of visible frame identity. It checks the actual BT.709 tags before comparison. Each build encodes four 60 fps MP4s, then a separate decoder reads all 480 frames. Every marker matched. The paused sample corresponds to frame 63 of the output and 25 of the source. RGB mean absolute error uses the 0–255 scale. Smaller is better.

| Viewer and scale | Paused error vs MP4, before → after | Error vs direct source crop in new MP4 | First / settled, new build | Export time, before → after |
| --- | ---: | ---: | ---: | ---: |
| 360p · 400% | 1.994 → 0.204 | 0.204 | 10.0 / 10.0 ms | 615 → 475 ms |
| 720p · 200% | 7.051 → 0.189 | 0.189 | 3.9 / 3.9 ms | 746 → 509 ms |
| 360p · 169% | 3.509 → 0.351 | resampled | 7.3 / 193.9 ms | 524 → 659 ms |
| 360p · 101% | 5.342 → 0.298 | resampled | 5.2 / 60.1 ms | 508 → 488 ms |

The two native one-to-one paused pictures matched their independent source crops exactly. MP4 stripe contrast improved from 0 to 246.49 at 360p and 116.83 to 245.87 at 720p. The old 360p preview and MP4 were close only because both had lost the stripes. The 13-sample independent crop audit rejected the old render and accepted the new one. The first, middle and last comparison strips were inspected.

The live test uses a separate silent video with a marker that turns green. It exercises actual media playback, switches 720p → 360p while running, pauses, restores 720p and resumes in the second half. The measured stripe response rose from 120 to 241.5 at 720p and 0 to 241 at 360p. The resumed view showed the new marker at the correct position.

On returning to already completed views, this run recorded 78.2 → 0.092 ms and 89.0 → 0.087 ms for sharpened 360p and 720p frames. Switching 0.5× speed interpolation off and back on gave 251.4 → 0.094 ms and 1415.0 → 0.087 ms respectively. These are in-process picture delivery times from one run, excluding the monitor refresh. The first interpolated view still took 1383 ms. Downsampling directly from a larger source can cost more than enlarging an already small image, particularly at fractional scale. Live clips with an offset, rotated metadata or nonmatching aspect keep the original limited sampler.
