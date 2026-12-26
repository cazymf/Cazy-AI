# Visual timing from a local reference

`tools/motion-studio/combat_rhythm.py` suggests where the image changes quickly within a shot. It measures timing only. A burst can be a fast swing, movement of the whole camera, a cut that escaped detection or a bright effect. It cannot identify the actors, tell which move occurred or confirm a contact. Keep artist-selected moves, responses and sides, and review the suggestions before changing a plan.

## API

```python
from combat_rhythm import analyze

timing = analyze(video, start_ms, duration_ms, fps, ffmpeg, ffprobe, cancelled)
for suggestion in timing["bursts"]:
    print(suggestion["frame"], suggestion["strength"])
```

Pass local paths for the reference and trusted CAI executables. Times are integer milliseconds. Choose one to 30 seconds and 24, 30 or 60 fps. The final argument is an optional zero-argument function returning true to cancel. A cancellation raises `InterruptedError`. Input mistakes raise `ValueError` and decoder, output limit or timeout failures raise `RuntimeError`.

Frame 0 refers to the selected start, even when the in-point is between two source pictures. A sample represents the source picture covering that instant. The requested count rounds duration × fps to the nearest whole frame, ties up. At the end of a clip the result can be shorter. Do not extrapolate the final picture into a longer motion.

| Field | Interpretation |
| --- | --- |
| `sampled` | Actual pictures available on the requested grid |
| `bursts` | Time-ordered suggestions with zero-based `frame` and `strength` from 0 to 1. Strength combines local prominence and absolute change. It is a ranking score. |
| `cuts` | Candidate first frames of new shots |
| `repeats` | Near-duplicate grid pictures, including rate conversion repeats |
| `holds` | Inclusive [first, last] intervals lasting roughly 125 ms or more on one drawing |
| `dark` | Inclusive intervals dominated by near-black pixels |
| `transitions` | Other excluded intervals such as flashes, likely dissolves and the first picture out of a blackout |
| `warnings` | Readable review items for insufficient motion, possible camera shifts or short coverage |

Bursts are separated by at least 0.2 seconds and suppressed around candidate cuts. There can be up to 90 suggestions. A mark can still be too close to the start, a jump, an edit or the end of a take. Check the [solver margins](COMBAT_SOLVER.md) and show the proposed frames before applying any change.

## Approach and scope

1. Probe the first moving video stream, excluding album art. Decode from the prior keyframe and keep pre-roll until FFmpeg selects the covered grid samples. A 1 ms source clock receives a half-tick correction for rounded 30/60 fps timestamps. The output duration limit belongs after the input. Putting it before the seek consumed part of the requested interval on long GOP footage.
2. Process 64 × 40 YUV420 proxy pictures in memory. Compare against the last distinct drawing to retain cumulative fades. Combine a coarse luminance histogram, chroma difference, changed area, average exposure and active tiles. Check broad translations on a sparse grid to reduce pan artifacts.
3. Exclude dark frames, exposure flashes and gradual transitions. Find abrupt changes relative to local variation, taking palette and coverage into account. This helps separate a large moving silhouette from a change of viewpoint.
4. Score patches of change relative to neighbors in the same shot. Prefer strong peaks over nearby candidates. No audio extraction, tracking, optical flow or generative model is involved. A short montage can still produce false cuts. Camera rotation, zoom, subtle contacts, low contrast and moving dissolves remain difficult.

The existing Edit DNA analysis uses OpenCV and NumPy for full-clip tracking, effects and montage reconstruction. This deliberately narrower path needs only Python's standard library and the shipped video tools, works on a bounded selection and does not modify the source, plan or project. The adaptive thresholds draw on [PySceneDetect's detector documentation](https://www.scenedetect.com/docs/latest/api/detectors.html). Timing and signal review used FFmpeg's [fps and scene-change documentation](https://ffmpeg.org/ffmpeg-filters.html#fps), [input seek semantics](https://ffmpeg.org/ffmpeg.html#Main-options) and [protocol allowlist](https://ffmpeg.org/ffmpeg-protocols.html#Protocol-Options). The implementation uses original scoring logic and imports no third-party analysis code.

## Local boundaries and tests

Only ordinary local media files are accepted. Both tools use the file-only input protocol and a restricted set of video containers, excluding scripts, playlists and image sequences. They receive no stdin and run hidden on Windows. The analyzer reads video only. Limits cover pixels, stream count, per-allocation size, probe volume, decoder threads, elapsed time and a maximum of 1,800 proxy pictures (6,912,000 raw bytes). Cancellation and failure reap the child and close its pipe. Reports contain no source paths, pixels or tags.

Run `python -B tests/combat_rhythm_test.py -v` with `CAI_FFMPEG` and `CAI_FFPROBE` pointing to the bundled executables. If those are absent the tests check the local tools directory and system path. Missing decoders cause an explicit skip of the integration cases.

- An original 90-frame lossless pattern contains two accelerations at frames 11 and 48, one hard cut at 36, a one-frame flash at 27, a blackout from 62 through 67 and a dissolve from 74 through 84. The decoder returned the two peaks and only the intended cut at all three cadences. The blackout, hold and transition intervals were detected separately.
- A variable-rate clip starts with a 600 ms held sample. Starting at 250 ms, the next shot begins at output frame 11 at 30 fps. A second fixture with a nonzero timestamp origin returned the same result. Further checks cover a pure pan, equal-luminance color cut, still drawings, a short tail, cancellation, malformed local media and bounded worker shutdown.
- A three-second render of the original paired cast in a fixed view produced six visual peaks and no candidate cuts. Their times differed from authored contacts. The director should offer them as editable timing suggestions.
