# Timeline playback review

## What to expect

Use Smooth to check timing and audio. It adjusts the long edge up to 1280 and approximates optical flow and RIFE with blends. During playback check the size above the monitor. Select a fixed resolution for a consistent view or leave the paused override on Maximum to inspect detail. It skips Studio finishing and vector shutter. Paused stills use the saved effects at the selected paused quality. Shift+B renders a range using the project settings. Export is independent.

The playback cap is an upper bound. A 30 fps project with a 60 fps cap still uses 30 samples per second. A separate paused override no longer changes the playback cache key. The complete-movie route can prepare one remaining movie, including across ramps. Smooth also has a progressive route. A partial pre-render is ignored when it cannot cover a continuous request. Preparing short edits while paused is bounded by both seconds and pixels per second.

An audio-only change can copy the encoded picture. Exact view size, cadence, timeline coverage, source and proxy fingerprints, picture layers and split joins must agree. A former soundtrack is never played as a substitute for a pending mix. Changed sources discard the picture. A missing or invalid cache can trigger one ordinary render. Cancelling or superseding the operation does not trigger a retry.

## Progressive playback and interactive editing

Smooth is the initial playback choice on new installations. Existing saved settings still apply. It streams pictures and the real mix directly from FFmpeg with one timeline clock. While stopped, **Prepare effects preview while paused** warms the region near the playhead. Blue on the ruler shows the shared playable memory range. Green marks a manual range. Disabling automatic preparation cancels pending warm work.

- Pictures use limited-range BT.601 planar 4:2:0. Each layer is normalized before composition to avoid color shifts on mixed-range and BT.709 edits. Final encoding keeps its own color management. Source seek anchors respect demux timebase precision.
- Sound uses 48 kHz stereo at 16 bits. Device discovery starts alongside decoding. Frames follow elapsed time with a check on audio progress.
- A jump followed by Play can show the first decoded picture while the two queues build their lead. Playback waits for both sides of a section boundary, even when the paused image was already cached. It checks source freshness before using that early picture.
- The picture budget is at most 512 MiB, subject to the memory guard. Long reviews rotate three picture sections and two sound sections. The mix can reuse prepared pitch stretches.
- For supported static Fit shots, the paused graph can apply Sharpen or Vignette before scaling on the decoded source planes. When a cached display has outlived those planes, the next adjustment can show the correct draft and reacquire its source for refinement. The runtime falls back to a rendered frame for unsupported graphs. Re-encoding is not part of a parked edit.
- A seek can immediately show a matching Smooth frame, followed by the ordinary paused renderer. A different cadence, geometry, picture edit, source change or proxy mismatch prevents reuse. Beat analysis and marker notes on a picture no longer discard its pixels. The comparison reconstructs splits first, since a note can affect which time base a joined edit uses. The full-quality still can take longer with neural or vector effects.
- Title rasterization leaves the event loop. During an animated reveal, the title designer resolves soft glow and feathered shadows on pause. Decoded playback and export keep complete styling. Selecting a key in the paused effects monitor follows its absolute timeline time, including after a trim.
- Each picture section considers simultaneous layers, clock rate and Edge Glow cost. If the queue starts draining, the next section can step down. It can return to a larger frame after sustained headroom. Landscape steps are 720p, 540p, 360p and, for unusually demanding combinations, about 240p. Portrait projects keep their aspect. The timeline and mix keep the same clock. The progressive route supports up to 60 fps. Higher requested rates require a rendered preview.
- A change to future clips no longer makes each queue resolve every file up front. A silent or linked picture outside the current picture range cannot block the longer audio window. Missing contributing media still fails explicitly.
- A picture or sound section can itself require several bounded filter graphs. These append to one buffer per lane. Audio uses differences between rounded frame boundaries to keep the total sample count exact. Changing just the gain does not require building picture graphs again.
- Complex graphs, memory pressure, slower decoding and device errors can still require a conventional rendered preview. Manual ranges remain available for finishing.

### Observed on Windows

Measured in the actual Qt studio and a standalone transport runner with active muted audio. Timing includes frame conversion and handing the frame to the viewer. These individual runs exclude physical screen latency. No original project data changed.

| Test | First picture | Shown | Longest gap | Missed / stalled |
| --- | ---: | ---: | ---: | ---: |
| 8.743 s saved edit, Smooth 720p30, cold | 887 ms | 262 / 262 | 38 ms | 0 / 0 |
| 8.743 s version with neural ramp and seven effects, after 2.2 s idle, Smooth 720p30 | 17 ms | 262 / 262 | 39 ms | 0 / 0 |
| 32.9 s, two marked 1440p120 H.264 files, Smooth 720p60, cold | 249 ms | 1974 / 1974 | 25 ms | 0 / 0 |

In each short review, 160 jumps returned a same-rate memory frame. Median was 2.63 ms and p95 was 4.38 ms in the first, then 2.72 ms and 3.35 ms in the second. In the first, starting near the split took 6 ms, resuming took 5 ms and a gain change took 102 ms with a new mix only. These are cached timings. A cold jump or a resized picture requires additional work. The longer fixture exercised 16 video and 2 audio sections. Other runs under load can skip a picture. Smooth deliberately approximates the most expensive temporal effects.

A 5 ms event probe during a 720p typewriter preview measured a median worst callback interval of 1,159 ms before the background raster change and 8 ms after, across three runs. All 576 decoded frames and 921,600 stereo sample pairs in the compared fixtures matched. Individual stills can take longer to finish while the UI stays responsive. Another check crosses the 24-input window boundary and decodes the final title color. The rolling transport test distinguishes adjacent source samples using alternating colors and checks range, memory, restart and cancellation.

[Kdenlive preview regions](https://docs.kdenlive.org/en/tips_and_tricks/tips_and_tricks/timeline_preview_rendering.html) and [Maya cached playback](https://help.autodesk.com/cloudhelp/ENU/MayaCRE-Animation/files/GUID-836D5CD0-E2A1-4117-8291-3B5027EEFA11.htm) informed separate storage and visible coverage. [Apple's seek guidance](https://developer.apple.com/library/archive/qa/qa1820/_index.html) illustrates coalescing requests. CAI uses the existing Qt and FFmpeg components on Windows.

## Reproduction

Use the CMake Release targets on Windows with the bundled FFmpeg tools and Rubber Band. Set QT_QPA_PLATFORM=offscreen and CAZY_TEST_PRIMARY to the test runtime root. Enable CAZY_TEST_REMIX_HD=1 for the additional large source case.

~~~text
ctest --test-dir build --output-on-failure -R "^(stream-review|playback-review|title-editor|effect-stack|interactive-frames|preview-reentry|preview-source-swap|preview-remix|ramp-transport|preview-cache|migration-preview|editor-workspace|timeline-focus|preview-safety-software)$"
~~~

The checks include a source replaced during a render, cancelling in a callback, changed master and independent audio, stale and damaged cache files, quality round trips, real muted Qt transport, pause, resume, undo and looping bounds. Synthetic inputs are generated at test time. No user media is checked in.

## Windows measurement, first continuous implementation

A private 8.743 s edit used a 2560 by 1440 H.264 120 fps source on a 1920 by 1080 30 fps timeline. Two pitch-preserved ramps crossed into a deep slowdown with a separate audio bed, crop and clip effects. The PC used an i9-13900KF, RTX 4080 and 64 GB of RAM. These are individual wall-clock scheduler measurements with playback-length timers, excluding presentation overhead. The comparison baseline was v0.8.1.

| Setting | Old preparation pauses in ms | Single movie in ms | Gain change in ms |
| --- | --- | ---: | ---: |
| 360p, cap 24 | 3733 + 8160 + 6333 | 18492 | 991 |
| Full FX, cap 60 | 27279 + 80820 + 56668 | 130453 | 954 |
| Smooth, cap 60 | unavailable | 3301 | 877 |

One preparation removes two stops but can lengthen the initial wait. A cached request resolved within the millisecond timer tick. That is separate from decoder and display startup. The 30 fps files had 262 distinct frames each. All 87 audio windows had signal. Raw decoded audio matched the v0.8.1 continuous render at zero sample offset. The H.264 payload was unchanged after each gain edit. Average differences on 192 by 108 luma probes versus the full reference were 0.209 of 255 for Full FX and 2.709 for Smooth. Lower resolution and motion blending are visible on rapid movement. At 24 fps, rounding the endpoint once now preserves 210 pictures.

A muted Qt monitor test delivered 262 pictures and 410 audio buffers in one run. Shorter preview keyframe spacing reduced a seek near the end from about 136 ms to 17–20 ms on this sample. These values do not predict performance on arbitrary hardware, projects or codecs. Cold Full FX, especially neural interpolation and long effects stacks, remains a separate workload.

## Sustained layers

A 32.9 s fixture used two different 2560 × 1440, 120 fps H.264 sources across a cut. Up to three extra layers had separate start times, transforms, speeds and color adjustments. On the Windows test machine, the fixed 720p60 draft exhausted its queue after 1,126 frames with two layers and 164 with four. Four consecutive instrumented runs with adaptive sections delivered 1,974 of 1,974 pictures each. First moving pictures took 234, 298, 330 and 378 ms for one to four layers respectively. An independent Qt viewer check also painted all 1,974 frames with four layers. A separate two-layer run during development work missed two pictures without stalling.

Adding Edge Glow to all four pictures exposed another bottleneck. At 360p60 the draft initially stopped after 184 frames. With the revised cost estimate and longer small blocks, a 426 × 240 draft recovered to 960 × 540 as the layers ended. This run delivered 1,974 pictures with a 22 ms maximum interval. These are stress samples, not guarantees. A missed deadline, a slow device or more extensive processing can still require preparation.

The automated streaming case checks 540p to 720p using a constrained buffer, a timed color change, cached seeks on both sides, an unrelated offline linked picture and the same missing file while it contributes sound. The audio tests include fallback checks with a deliberately unavailable stretch tool.

## Dense edits and cancellation

Run stream-review with 26 alternating cards and 26 changes in gain at 29 fps. The test reads both raw lanes, verifies each change including the last two and checks the exact number of samples. Run responsive-editing to change the scale of two selected clips with the playhead inside the second one. Confirm the inspector preview stays on that clip. Canvas keys use the time within each member. A single undo restores the group.

Timeline-filmstrip checks the audio lane in batches, including a clip replacement during extraction. In one local 2,000-cut edit the last of 25 visible waveforms arrived at 1.29 seconds instead of 4.27. Faster extraction still depends on cache and decoder availability. Playback-review also checks cancellation with a worker queue held busy. An obsolete title raster keeps its own scratch folder until the worker returns, without holding up a replacement preview. On a separate two-worker stress run, reusing identical title rasters shortened median first-picture time from 2.38 to 0.99 seconds. Less PNG compression on preview scratch files can trade temporary disk space for faster first pictures. Delivery still uses the original encoder settings. Decoded frames and PCM matched the previous run.

## Opening a cut and checking a short mix

Smooth can start decoding an isolated opening shot before opening the next source. A cut must have at least three seconds on its left and one on its right within the work window. A layered opening stays together. On short edits with adjacent stretches, the player can begin with an opening mix. It then makes the full mix from the original start while playback runs. This keeps the sample clock and the filter history through music that spans the cut. No extra mix is requested for a warm-up, a later starting point, track effects or an already cached stretch.

For a repeatable check, use two adjacent clips with speed ramps and a separate audio bed crossing the join. Start cold, wait for both lanes, pause and seek to one frame before the cut. Compare submitted PCM against a single continuous Smooth mix, including the samples around the seam. Check the number of displayed frames and the interval between paints as well as elapsed time to the first picture. A split made with two independent audio decodes in an earlier experiment changed some samples near the seam and was rejected.

In one offscreen Qt run with muted hardware audio on the 8.743 s test edit above, first picture took 493 ms cold and 15 ms after preparation. The viewer painted all 262 pictures. A seek to 5.633 s in that prepared range took 6 ms. The median of 160 cached still requests was 2.58 ms and the 95th percentile was 2.91 ms. Updating gain and resuming took 106 ms. Changing picture scale and resuming took 616 ms. Two separate transport captures, cold and warm, each matched the 419,200 stereo sample pairs of a continuous 48 kHz mix for the 262-frame grid. This is an application measurement before device conversion. It does not measure a physical display or speaker latency.

Three additional private 21 s timelines used a slowdown, independent audio, Edge Glow and a grade. Sources were portrait 1080 by 1920 HEVC Main 10, 2560 by 1440 AV1 and 3840 by 2160 HEVC Main 10, all 60 fps. A fixed 540p60 draft with detailed edges had drained the queue. With a 360p60 adaptive draft and the same effect, the first pictures appeared after 233, 243 and 399 ms respectively. Each run painted 1,260 of 1,260 frames in the application. Device, material and concurrent work can change these results.
