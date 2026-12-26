# Timeline playback review

## What to expect

Use Smooth to check timing and audio. It caps the long edge at 1280 and approximates optical flow and RIFE with blends. It skips Studio finishing and vector shutter. Paused stills use the saved effects at the selected paused quality. Shift+B renders a range using the project settings. Export is independent.

The playback cap is an upper bound. A 30 fps project with a 60 fps cap still uses 30 samples per second. A separate paused override no longer changes the playback cache key. Continuous playback uses one remaining movie, including across ramps. A partial pre-render is ignored when it cannot cover a continuous request. Preparing short edits while paused is bounded by both seconds and pixels per second.

An audio-only change can copy the encoded picture. Exact view size, cadence, timeline coverage, source and proxy fingerprints, picture layers and split joins must agree. A former soundtrack is never played as a substitute for a pending mix. Changed sources discard the picture. A missing or invalid cache can trigger one ordinary render. Cancelling or superseding the operation does not trigger a retry.

## Reproduction

Use the CMake Release targets on Windows with the bundled FFmpeg tools and Rubber Band. Set QT_QPA_PLATFORM=offscreen and CAZY_TEST_PRIMARY to the test runtime root. Enable CAZY_TEST_REMIX_HD=1 for the additional large source case.

~~~text
ctest --test-dir build --output-on-failure -R "^(playback-review|preview-reentry|preview-source-swap|preview-remix|ramp-transport|preview-cache|migration-preview|editor-workspace|timeline-focus|preview-safety-software)$"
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
