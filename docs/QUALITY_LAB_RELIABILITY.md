# Quality Lab delivery and timing checks

This checkpoint covers CAI's native Quality Lab and the Quality Lab opened from Studio Tools. The bundled Studio rendering engine and the installed applications are unchanged. The changes live in CAI's Qt dialog and Python adapters.

## Working with a render

**Inspect** reports the planned video sample count and whether frame generation is active. Selecting Fluid Motion keeps its own sampling method. Selecting a separate AI frame generator or upscaler takes priority over Fluid Motion and retains the requested resolution, output rate and grade. The compatibility rule was already present at the baseline. A preset with an impossible input rate, shutter exposure or scratch folder now stops before the editor prepares a master.

Short native trims can export one actual picture. An active AI sequence requires at least two samples. A direct trim that starts during a held picture uses the measured presentation interval when available. The decoded samples remain bounded by the selection. A range with no covering picture and no decoded sample fails explicitly. A measured trailing audio track is preserved by holding the last picture for its remaining output ticks. A selection entirely beyond the video track is rejected.

An A/B still uses the same decoded picture for both sides, with the Studio spatial filters and optional editor effects. It excludes frame generation, temporal effects and neural restoration.

The success message waits for delivery. Same-volume jobs move the private completed file into place. A cross-volume delivery copies to a sibling stage, checks the copy and commits it with a rename. A cancelled or failed encode leaves the old destination intact. If the destination was changed, locked or blocked after encoding, the worker attempts a unique `Quality-Recovered-*.mp4` beside the original, then in the export area's `Recovered` directory. Studio Tools uses its own state area for the secondary location. The native dialog offers **Open recovery copy** when recovery succeeded and still reports that the requested delivery failed. A failed recovery reports the error. A recovery copy is a finished export, not a transfer checkpoint.

## Verification

Baseline `b84d1b9` and the candidate used independently generated 128 × 96 AVC motion markers, measured per-frame luminance, timestamped audio pulses, FFmpeg 7.1 and the bundled FFmpeg. No user projects were opened.

| Case | Before | Candidate |
|---|---|---|
| One 60 Hz source frame | Rejected below 80 ms | One decoded picture at 60 Hz and two at 120 Hz with native duplication |
| VFR, selection from 190 to 310 ms | Eight pictures from outside the selection | Seven pictures containing the measured hold starting at 125 ms |
| VFR, selection from 190 to 690 ms | Next picture pulled ahead from 416.667 ms | Fourteen held frames, then the next picture on tick 14 at 60 Hz |
| 24 to 60 Hz, 12 odd source counts from 1 to 23 | Four failures at counts 5, 11, 17 and 23 | All twelve exact half-tick counts pass, including 13, 28, 43 and 58 |
| Eight 24 Hz pictures with half a second of audio | Native output had 20 samples. Graded output failed the 23/30 audit | Both delivered 30 samples with ten held over the audio tail |
| Nonzero track starts | No track-aware hold plan | A 4.978 s media origin with the video at 5 s produced 31 samples, ten held |
| Audio alignment | A near-origin seek could lose the leading pulse | All 12 CFR, VFR and shifted-origin trims preserved the expected pulse count within one 48 kHz sample |
| RIFE v4.6 Vulkan | Ties could round down in the model command | Five and eleven input samples generated 13 and 28 output samples. The measured tail case used 20 generated samples plus ten held |
| Locked output and blocked output directory | Completed private render lost when delivery failed | Old bytes preserved. Both separate recovery files decoded to 30 frames |
| Alternate Studio Tools | PATH Python lacked OpenCV, causing a highlight scan to fail | Existing isolated local Python with Tk, Pillow, NumPy and OpenCV ran a real scan and respected cancellation |

The portable test simulated unavailable NVENC and used the real bundled OpenH264 encoder. Thirty decoded frames retained the VFR boundary. Missing explicit CPU x264 or grade filters produced setup guidance. Studio Tools export callbacks were exercised with offscreen test controls, including an actual encode, a deliberately failing partial write, cancellation and source protection. This was not a desktop interaction test.

## Reproduction

Run on a development checkout with Python 3.11 or newer. Put FFmpeg and FFprobe on PATH for the decoded cases. Build the usual Qt test targets first.

```powershell
python -B tests/test_quality_lab_guards.py -v
ctest --test-dir build --output-on-failure -R "quality-settings|quality-preset-lookup"
```

For the manual RIFE check use a known 24 Hz clip with distinct frame markers, the local verified v4.6 package, source resolution, 60 Hz output and RIFE AI. Use an exact five-frame selection of 5/24 seconds in a JSON worker request. Check the generated count and independently decode all 13 output pictures. For the recovery case hold the old test output open without delete sharing during a render and verify the old bytes and the separate playable recovery copy. Do not use a personal project for failure injection.

## Limits

- FFprobe inspects up to 2,048 video packets from the preceding seek point. Missing, corrupt or ambiguous duration metadata disables the measured preroll. The fallback accepts only decoded pictures within the selection. Source VFR is still delivered on the selected constant output clock.
- External temporal restoration tools own their source extraction. The measured preroll applies to the regular Quality Lab pipeline. The separate Studio timeline renderer retains its 80 ms per-clip source minimum. That renderer now receives a private sample snapshot.
- The normal export audit reads the MP4 sample table. Independent decoding was performed on the test suite. It is not a second full decode on every user render.
- Recovery requires a reachable, writable destination. The metadata check detects ordinary concurrent modifications during the worker render, not changes made before worker preflight or an atomic guarantee against another writer racing the final rename.
- The local runtime fallback checks existing managed Python environments. It neither installs packages nor fetches media tools. Additional OCR and neural models still require their own setup. These small checks do not establish real-time performance on a long 4K master.
