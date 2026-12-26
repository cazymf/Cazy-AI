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

On returning to already completed views, this run recorded 78.2 → 0.092 ms and 89.0 → 0.087 ms for sharpened 360p and 720p frames. Switching 0.5× speed interpolation off and back on gave 251.4 → 0.094 ms and 1415.0 → 0.087 ms respectively. These are in-process picture delivery times from one run, excluding the monitor refresh. The first interpolated view still took 1383 ms. Downsampling directly from a larger source can cost more than enlarging an already small image, particularly at fractional scale. At this earlier checkpoint, clips with an offset, rotated metadata or nonmatching aspect retained the original limited sampler.

## Pan, crop and colour controls

The static Fit calculation also handles different aspect ratios, nonuniform input crops and colour controls. It reproduces [crop rounding](https://ffmpeg.org/doxygen/8.0/vf__crop_8c_source.html), [Fit sizing](https://ffmpeg.org/doxygen/8.0/scale__eval_8c_source.html), even transform sizes and the compositor's chroma-aligned position. The direct crop includes any pan, so overlay must not translate those pixels a second time. Partially exposed backgrounds keep normal composition. Live playback can use the visible source rectangle when an unrotated, matching-aspect pan still covers the canvas. The offset playback test measured stripe contrast of 241.5 and 241 at 720p and 360p, with the marker shifted by the expected 160 × 72 and 80 × 36 pixels.

On Windows x64 the paused worker can now run one frame through the bundled software filter graph, using the same crop, scale, point colour, unsharp and overlay builders as the file renderer. The input is a verified original from the native reader. A parked inspector change can skip an ungraded or approximate draft. Cold seeks still show the first picture before local filtering. One preceding sample can remain under the existing 24 MiB budget to support returning to the previous playhead.

The filter path requires a single opaque layer, a regular Fit preview up to 1920 × 1080 by area, a square-pixel original meeting the colour checks below and an intermediate no larger than 4096 × 2160 by area. A missing container aspect declaration is accepted only when both the decoder and bitstream declare square pixels. The original direct crop requires declared limited-range BT.709. The filtered path also accepts [fully untagged SDR](#paused-colour-on-animated-clips) without assigning a colour profile. Scale, pan, crop, brightness, contrast, saturation, Warm and Monochrome are eligible. Static Sharpen is eligible at normal scale. Maximum, effects that depend on history, speed changes, masks, transitions, multiple layers and unsupported animated transforms retain the existing renderer.

The graph uses only built-in filter names and numeric values. No file inputs or arbitrary graph text enter the local filter path. It runs on the existing cancellable worker with a two-thread graph limit and releases its frame and graph after each operation. Every private library must resolve to the bundled path and match its SDK version. A missing or incompatible filter, unsupported frame or failed graph leaves the normal FFmpeg path available. The optional test copies the executable and decoder libraries to a disposable directory while leaving a working filter visible on PATH. All 15 settled pictures matched with the library absent, and again with an incompatible library. The bitstream-only aspect reproduction also passed.

### Measurements

Use the same benchmark command as above with `--check-spatial` in place of `--require-native`. For this comparison the baseline is `811167f`. Repeating the following invocation with each executable and a fresh directory measures editing without another export.

```powershell
& "$build\CazyCreativeTest.exe" --measure-seeks $chart $freshDirectory inspect 60
```

Five alternating runs of each build produced 150 matching settled PNGs. These medians are milliseconds from the request to the first picture and the settled picture on a parked 1440p24 source. Skipping the temporary unfiltered image can cost a few milliseconds up front.

| Edit | Previous first / settled | New first / settled |
| --- | ---: | ---: |
| 169% at 360p | 5.6 / 215.1 | 15.2 / 15.2 |
| 101% at 360p | 4.6 / 66.1 | 11.2 / 11.2 |
| Sharpen at 360p | 3.1 / 146.5 | 14.7 / 14.7 |
| Sharpen at 720p | 3.3 / 88.0 | 20.8 / 20.8 |

The 480-frame MP4 check passed for both builds. A separate 300% scale test with a 75% source crop kept contrast of 245 in the viewer and 242.7 after encoding. On a saved and reopened one-second project with a cropped, panned Warm grade, the edited frames 15, 30 and 44 had RGB mean absolute errors of 0.60, 0.49 and 0.49 against the independently decoded movie. The two unmodified neighbours, frames 14 and 45, were 3.69 and 3.70. The latter use the standard fast Fit sampler.

A separate local 147.8 s gameplay recording at 2560 × 1440 and 120 fps tested 13 nonsequential positions on a 60 fps timeline. Build both revisions with the current `tests/cold_seek_test.cpp` harness. Supply a local SDR recording, its duration in whole milliseconds and a private output directory. This developer check writes a project and sampled PNGs. Keep those files private.

```powershell
& "$build\CazyCreativeTest.exe" --measure-seeks $recording $freshDirectory spatial 60 profile $durationMs
```

All 39 first, final and adjusted captures matched between builds. The median delay from first picture to the sharpened monochrome picture fell from 105.2 to 23.4 ms. A subsequent 169% zoom change at the same position took 95.7 and 16.0 ms respectively. Both local filters ran at all 13 positions. Raw CPU seeking still depends on the source's keyframes. With the temporary NVIDIA index disabled, the new build's median first picture took 204.8 ms, with some seeks exceeding half a second. These timings came from a busy shared system and exclude monitor presentation. No claim of instant cold seeking or faster interpolation follows from the parked-edit figures.

## First filter and indexed scrubbing

A warm decoder does not imply that the first filter library has been loaded. On a fresh copy of the Windows build, loading and initializing the first graph for 169% took about 313 ms before this change. The current build always displays a draft while the first graph is prepared. In another fresh copy, the draft took 5.9 ms and the exact picture 311.9 ms. In the ordinary build these took 6.4 and 19.1 ms. The next 101% edit needed only one picture. Initial decoder startup itself can still be expensive. The first-ever Fit picture on the fresh copy took 1.05 s.

Quick seek is a separate optional NVIDIA index. A single indexed click now gives the event loop a 12 ms interval before refining from the real recording. An interrupted series of indexed seeks keeps the 65 ms coalescing interval. A local colour pass no longer sends a second ungraded draft between the indexed picture and the result. The index remains temporary. It is excluded from settled frames and exports.

```powershell
python -B tests/indexed_seek_benchmark.py --test "$build\CazyCreativeTest.exe" --ffmpeg "$fixtureTools\ffmpeg.exe" --ffprobe "$mediaTools\ffprobe.exe" --output $freshDirectory
& "$build\CazyCreativeTest.exe" --measure-seeks $recording $privateDirectory spatial 60 indexed $durationMs
```

The first command generates an original 14-second, 1440p120 AVC chart. It requires the native reader and compatible NVDEC/NVENC hardware. Each step checks the visible source ID. All 35 captured pictures and 840 decoded delivery frames passed. All 13 jumps used the index and each emitted exactly one draft. The median first picture took 7.6 ms. Eight fast pointer changes took 7.2 ms median. Only the last request completed, and the temporary file was gone after exit.

The second command is an optional private check on a compatible tagged 120 fps recording. Two runs on the earlier 147.8-second recording built the index in 48.5 and 43.8 s, including initial loading. It occupied about 604 MiB. First picture medians were 15.0 ms before and 15.5 ms after the handoff change. Settled medians were 295.7 and 205.9 ms. All 39 images matched between the indexed runs. All 26 settled and adjusted images also matched direct decoding. An independent timestamped decode of the expected frame and adjacent frames put the expected frame first or tied for each indexed picture. Repeated and nearly stationary frames do not establish unique identity. The synthetic IDs provide the stronger check. Workload and decoder scheduling can move the timings, so the 53 ms timer change accounts for only part of this observed difference.

## Clipped speed curves

The inverse of a speed ramp can place the mapped first picture one floating point step past the requested clip origin. The [FFmpeg duration syntax](https://ffmpeg.org/ffmpeg-utils.html#Time-duration) takes decimal seconds. An exponent in a negligible trim remainder could abort an entire preview or export. The renderer now formats exponent-form durations as decimal seconds for trim boundaries and input seeks. Speed expressions keep their previous precision and input clock.

`velocity-seek` renders a range starting at the beginning of a curve trimmed to 211 ms. A moving white patch advances five pixels per source frame at 25 fps. Its centre at x = 52 identifies the first retained source picture at 240 ms. The test checks the decoded patch within one pixel with and without optical flow. The prior build failed before output with a rejected trim duration.

For an additional manual check, use a two-second MP4 from `paused_edits_benchmark.py` and a fresh directory. The test executable reopens the edited project, records the first and final paused images, and renders an ordinary 192 × 108 video at 60 fps.

```powershell
& "$build\CazyCreativeTest.exe" --measure-seeks "$fixture\chart.mp4" $freshDirectory flow 60 trimmed 2000
```

## Single-picture optical flow

For an isolated paused sample with exactly a half second of history, the final trim only consumes the frame at 500 ms. FFmpeg's [motion interpolation loop](https://ffmpeg.org/doxygen/8.0/vf__minterpolate_8c_source.html) runs motion estimation and scene detection on input frames, then builds pictures at the requested output timestamps. CAI retains all those input samples but requests interpolation at half-second steps, followed by the unchanged timeline FPS and trim filters. Movies, playback, shorter histories, RIFE, transitions on the clip and temporal shutters keep the full-rate path.

A direct cadence change failed 16 of 54 extra probes near a trim slowed to 0.10× or 0.20×. When a gap delays the first source picture until after the target, the original graph holds its first full-rate result. To preserve that result CAI represents each microsecond as 1024 phase ticks, matching the bundled interpolator. It shifts all input timestamps together by the positive excess of the first rounded full-rate output over 500 ms. This preserves frame differences, and ordinary preroll has zero shift. All 54 targeted filter probes matched after phase compensation. The final implementation also leaves the first half second at full cadence.

Build both configurations with the current `tests/cold_seek_test.cpp` harness. For the control use the production files from `267b310` or remove only the paused cadence optimization on a matching checkout. Use the existing pinned tools in the editor, a separate libx264-enabled FFmpeg for fixture generation and independent decoding, and a fresh folder outside Git.

```powershell
python -B tests/paused_flow_benchmark.py --baseline "$control\CazyCreativeTest.exe" --test "$build\CazyCreativeTest.exe" --ffmpeg "$fixtureTools\ffmpeg.exe" --ffprobe "$mediaTools\ffprobe.exe" --output $freshDirectory
```

The Windows Release run alternated the order of the two builds across 19 projects. It covered 24/30/60/120 fps outputs, 1440p120 input, speed curves, preserved trim phase, a cut with a black-to-white patch, shutter, and VFR intervals retaining only every seventh frame. Reopened projects included early, middle and final samples. All 221 first pictures, 221 settled pictures and all 3,757 decoded movie frames per build matched the other build byte-for-byte in RGB. The patch switched without blending. The 130 sampled positions at least half a second into the local edit, excluding the shutter, had median first-picture times of 3.50 and 3.90 ms. Median settled times at 192 × 108 went from 435.58 to 324.08 ms. In a separate 640 × 360 half-speed run of `paused_edits_benchmark.py --check-spatial`, first synthesis settled in 1294.43 and 360.74 ms. Returning to the cached edit took under 0.2 ms in both. The machine also ran regression tests during part of the paired run. Treat these as observations on this host.

### Sparse holds at 0.10×

An independent comparison with the lossy movie found a defect shared by both earlier revisions. Half a second of preview history at 0.10× spans just 50 ms of source time. The synthetic VFR recording has 116.7 ms gaps, so a seek could drop the preceding input and predict from a later one. Paused constant-speed optical flow now keeps up to 250 ms of extra source history when the reported rates differ, are missing, or fewer than two pictures fit within that half second. The edit boundary still applies. Trimmed starts where the first usable sample arrives late retain the phase guard. The extra history never reaches movie or playback settings.

Repeating the same paired run against the preceding build matched all 221 drafts, 218 settled previews and all 3,757 movie pictures per build. The remaining three settled previews came closer to the corresponding encoded picture, measured as mean absolute RGB error per channel on the 0–255 scale.

| Output fps | Frame | Previous | Current |
| --- | --- | --- | --- |
| 60 | 106 | 6.758 | 1.119 |
| 60 | 209 | 1.284 | 1.227 |
| 120 | 212 | 6.756 | 1.110 |

An independent raw YUV filter check matched the full edit at all three. The worst error across all 221 delivered comparisons was 1.838. The 130 seek medians were 2.18 and 2.10 ms for draft pictures, then 283.92 and 290.13 ms for the settled pictures. These timings include shared-machine load. The benchmark requires all sparse 0.10× comparisons to stay under 2.0 and permits changes only at the midpoint and near-end probe when the revised frame is strictly closer. Extremely long holds and variable-rate footage tagged as constant can still need more history.


## Paused colour on animated clips

A finishing preset on a graded zoom previously waited for the separate compositor even though the worker already held the correct original. The paused graph now uses the renderer’s fit, grade, sharpening, animated transform and overlay in that order. It uses the same clip-local frame index and easing expressions. An animated zoom never substitutes the higher-resolution static crop, which would change the result. Displaying the early draft still precedes graph setup.

A single regular Fit layer can use up to eight opaque pan and scale keys. The key times must increase, with finite bounded transforms and easing handles. The guard checks the entire curve against the existing workspace limit. Rotation, animated transparency, denser keys and possible continuous split fragments use the ordinary compositor. A test recreates an older split without a retained source phase. At 60 fps with a 79 ms timeline start and a cut at 208 ms, evaluating the second fragment on its own changed frame 15. The guarded version matches the unsplit file render. Modern cuts carrying a nonzero phase already use the full renderer.

In addition to declared limited-range BT.709, the filtered path accepts an original whose decoder and stream both leave range, matrix, primaries and transfer unspecified. It forwards these values unchanged. Partially tagged input retains the separate renderer. This does not establish the mastering colour space of an unmarked recording. Direct crop eligibility, live playback and movie rendering have no new colour assumptions.

### Reproduce the comparison

Build the control at `162f37e` with only the updated `tests/cold_seek_test.cpp` harness. Use the same Release build options, media tools and dependencies as the new binary. The test requires a fresh output directory.

```powershell
python -B tests/paused_keyed_benchmark.py --baseline "$before\CazyCreativeTest.exe" --test "$build\CazyCreativeTest.exe" --output $freshDirectory --ffmpeg "$fixtureTools\ffmpeg.exe" --ffprobe "$mediaTools\ffprobe.exe"
```

The test alternates build order, saves and reopens each project, then captures four pictures at each position, including a second grade and key adjustment without moving the playhead. Submitted clips start 79 ms into the timeline. Every movie includes the initial black interval. For timeline verification specify start 0, duration 2,632 ms, output 640 × 360 and the case’s actual frame rate. Omitting the range can skip the five leading pictures at 60 fps.

| Median callback delay on 104 eligible positions | Control | Revised |
| --- | ---: | ---: |
| First seek picture | 29.37 ms | 27.97 ms |
| Settled seek picture | 162.98 ms | 44.11 ms |
| First parked edit picture | 1.91 ms | 2.08 ms |
| Settled parked edit | 69.10 ms | 17.78 ms |

All 624 PNG captures matched byte for byte across 12 projects. All 1,500 decoded movie frames matched at 24, 30, 60 and 120 fps. The worst mean absolute RGB error between a settled picture and the corresponding encoded frame was 0.752 on the 0–255 scale. Four projects deliberately retained fallback for partial tags, rotation, opacity or a longer key sequence. Timing excludes those controls. A separate check compared 69 more captures from the untagged 1440p120 source across 360p and 720p, static zoom, sharpen, timing changes and adjusted positions.

To verify fallback, point `--test` at a separate private copy containing only the decoder libraries and add `--fallback`. Keep the real tools on PATH. With the filter absent, the full comparison again matched 624 PNGs and 1,500 decoded pictures. Substituting the bundled resampler under the filter name in a second private copy left three additional controls unchanged across 156 captures and 284 movie frames. The independent timeline verifier accepted 13 visual samples and rejected an unrelated same-length render. The standard H.264 export of the tagged variable-rate example signalled a limited-range BT.709 matrix without primaries or transfer on both benchmark builds. A [subsequent fix](COLOR_DELIVERY_CHECKS.md#native-delivery-and-playback-cache) restored both fields and passed the full signal check at eight frames. The [Quality Lab finishing test](FINISHING_PRESETS.md#paused-color-and-encoder-fallback) covers fully tagged SDR delivery.
