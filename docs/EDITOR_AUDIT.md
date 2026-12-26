# CAI editing audit

This ledger tracks reproducible editor behavior on the development branch. Results for one machine or media fixture do not establish performance on every project. Render outputs and source media stay outside Git.

## E01 · A split restarts a text reveal

A 2,050 ms title starting at 13 ms, with a 1,200 ms reveal, was split at 532 ms on a 60 fps timeline. The left half recalculated a shorter duration and the right half restarted the text. At 272, 532, 854 and 1,347 ms the lit text covered 30.0%, 3.5%, 14.4% and 30.0% of the picture width. The uncut export measured 10.6%, 22.5%, 30.0% and 42.3%.

The title now carries the original reveal length and accumulated in-point. The preview and renderer evaluate the same absolute frame grid. A new command in Title generator lets the editor deliberately restart a cut title. A new reveal duration also restarts it. Existing projects without this optional timing record retain their original behavior. An older editor cannot retain the new phase when resaving a split title.

The title-editor test saves and reopens the cut, decodes the actual MP4 at each timestamp, verifies the invalid timing guard and checks repeated cuts at 24, 30, 60 and 120 fps. In the private Windows run each pair of decoded images was byte identical. The first picture of the second half was inspected visually. Also checked the restart button.

## Reproduction

Build the native Release targets. Run CTest with output on failure. The title-editor test needs the regular FFmpeg runtime and an available font. To save the four uncut and split pairs locally, set CAZY_TITLE_COMPARE to a new, private, writable filename prefix. These small tests exercise the real export graph and FFmpeg decoder. They do not measure live GPU playback. For paused seek timing and the long-GOP datasets see [the separate benchmark](PAUSED_SEEK.md).

## E02–E07 · Linked media and selection

| Case | Reproduction on 97839c5 | Expected after the change |
| --- | --- | --- |
| E02 | Detach the audio, unlink it, change the gain and move it by 325 ms. Merge sound back. | Cancel is the default on a timing mismatch. Explicit restoration is one undoable step. Track gain and processing differences are disclosed. |
| E03 | Two sources share an old link identifier. Merge only one source. | Other file and events survive. Only matching audio transfers its edits. |
| E04 | Drag V2 to V1 with a second selected clip on V1. | Reject the entire move if any video would silently become audio. |
| E05 | Move a selection from a playhead at 337 ms to 440 ms, then undo. | Selection and cursor return. Redo follows the moved clips. |
| E06 | Select two layers and split both with the second layer focused. | Both right halves stay selected. Focus follows the active layer. Undo returns the previous selection. |
| E07 | With one clip selected, split inside a different event on the target track. | The other event stays unchanged. No selection still splits the current target. Use Ctrl+Alt+K to explicitly cut every intersected track. |

The timeline-integrity test invokes the real editor controls and history. It also checks for duplicate default shortcuts, split pair identity after reopening, gain and pan transfer, changed audio effects, altered playback rates, cancellation and redo. The split operation works on a temporary pair and rebuilds the result once. Cases with ambiguous duplicate linked sections are left uncut. Existing stack order is retained.

Set CAZY_TIME_GROUP_SPLIT=1 to include a benchmark. The old source with only the test harness added failed all six guards. Seven alternating CTest runs on the same machine measured 80.95–135.49 ms (median 81.70) before and 1.33–1.71 ms (median 1.46) after for Select All then cut on 500 linked pairs. This times the command from invocation until the model and UI refresh calls return. It excludes later asynchronous decode and display.

## E08–E11 · Imports and speed edits

| Case | Observed | Verification |
| --- | --- | --- |
| E08 | An import popup could receive viewport events after Qt had destroyed its file view. | Retire both filters before teardown. The combined build passed 25 consecutive import-thumbnails runs opening and cancelling the picker. |
| E09 | Sixty one-frame steps moved the speed cursor by 1,020 ms at 60 fps. | Keep an anchor and an integer step count. Verify forward, backward and alternating steps. |
| E10 | Opening the curve from simple speed discarded edits made in the unconfirmed dialog. | The uncommitted speed, interpolation, shutter and ripple values transfer to the curve. Apply creates one undo step. |
| E11 | Interpolation was difficult to find, with no single operation across selected videos. | The editing-controls test checks the search terms, mixed selection, linked audio, title preservation and undo. A reloaded 25-to-60 fps motion-marker export produced 172 pictures. All 172 native marker choices agreed with the independent source clock. The 120-frame slow section showed 10 unique rounded positions with native repetition and 51 with optical flow. This simple motion test does not cover occlusions. |

## Timeline picture benchmark

The filmstrip applies the original rate curve to each cell. At wide zoom a sync sample can come from up to 24% of a cell before its midpoint, capped at 2.5 s. If that interval is less than 0.5 s the native reader selects the sample covering the center. The default compact mode uses the original in-point poster. Display changes are outside project history.

In a 1,198 × 248 offscreen widget, 13 visible cells from a 147.816-second 2560 × 1440 120 fps recording each matched the corresponding part of the original. The check compared a crop inside every tile against pictures independently decoded from the source with an allowance for raster alignment. The coarsest overview differed from exact centers by up to 2.04 s. This timing tolerance never applies to the playhead, edits, renders or exports. Timings in the development log include UI scheduling and the first file lookup, measured on one Windows machine.

## E12–E14 · Project frames and source handles

| Case | Before | After |
| --- | --- | --- |
| E12 | One second of repeated Alt-arrow nudges moved by 1,008, 990, 1,020 or 960 ms at 24, 30, 60 or 120 fps respectively. | From each of nine origins at each rate, every nudge landed in the target bucket. Moving one second and stepping back restored the starting position. |
| E13 | A fixed 40 ms exclusion prevented single-frame cuts at 30, 60 and 120 fps and disagreed with speed changes. | Split linked tracks and test both edge drags at 0.2×, 1× and 2×. Check trim, split, Director commands, undo and saved projects. |
| E14 | Twelve +1 steps in Ripple trim, Slide or Slip at 120 fps failed to move by 100 ms. | All three dialogs advance 100 ms and return to their original state after twelve negative steps. Check every source limit between −1,000 and +1,000 ms for each starting point and rate. |

Run frame-precision and timeline-integrity. For each rate, export a half-second moving checkerboard before and after isolating the first, middle and last output frames, setting only those pieces to zero opacity and reopening the project. Compare each intended blank to black and the other pictures to the uncut render. On Windows the largest per-picture mean absolute gray error across the 117 pairs was 0.727 on a scale of 0–255. An additional visual check of frames 0, 1, 29, 30, 31 and 59 at 120 fps confirmed the three isolated blanks. This checks the native timeline clock and excludes interpolation quality.

## E15–E31 · Integrated regression checklist

The first 30 confirmed defects include 13 of E01–E14 and E15–E31. E11 is a usability improvement. Repeated failures and different frame rates are counted once per defect. New polish, additional benchmarks, test-fixture failures and problems discovered only in an unreleased implementation are excluded.

| ID | Reproduction or symptom | How to verify |
| --- | --- | --- |
| E15 | A 200% Fit crop discards source stripes before zooming. | Compare the chart in paused preview, live preview and decoded export using [paused seek](PAUSED_SEEK.md). |
| E16 | A direct Quality Lab range starts during a held picture and misses that picture. | Inspect a variable-frame-rate fixture across the hold. |
| E17 | A short selection with exactly one native picture was rejected. | Verify one native picture and reject an insufficient AI interval. |
| E18 | The picture ends before the measured sound tail. | Count pictures through the audio tail and decode the final sound. |
| E19 | A locked or changed destination can discard a completed encode. | Keep both the original file and a playable recovery copy. Follow [Quality Lab delivery](QUALITY_LAB_RELIABILITY.md). |
| E20 | Brief volume dips could fit inside a single packet and vanish. | Inspect stereo samples on both sides of each gain key, at full speed, half speed and on a ramp. |
| E21 | A stereo waveform could disappear when its channels cancelled during analysis. | Verify opposing channels and high-frequency source pulses in audio-automation. |
| E22 | Muting the master still required the optional stretcher for ramps. | Remove the stretcher from the isolated test path. Compare video and silence with track mute. |
| E23 | Relinking a video could silently drop or shorten embedded audio. | Warn on a missing or short replacement track. Reject a missing required audio-only track. |
| E24 | Saving over another writer could replace unrelated edits. | Simulate an external change after open and during the overwrite prompt. |
| E25 | Undo could remove an autosave replaced by another writer. | Keep a same-length, same-timestamp replacement intact. |
| E26 | The project could change during the unsaved-work prompt and open stale content. | Replace the target and verify the current bytes or preserve the previous project. See [project safety](PROJECT_SAFETY.md). |
| E27 | A portrait transition retained the previous shot in the margins. | Decode the fade over black and a moving lower track. |
| E28 | A dip could resurrect the outgoing picture after reaching black. | Inspect the entire second half in [transition tests](TRANSITION_CHECKS.md). |
| E29 | A marked range could include the next shot or miss a picture. | Compare the saved range with the same absolute frame numbers in a full export. |
| E30 | A cropped ramp passed an exponent to FFmpeg and failed at its first frame. | Check the 211 ms trim with and without flow in velocity-seek. |
| E31 | Editing the master volume cleared a mixed selection. | Change the master level with a title, sound and picture selected, then check undo and redo. |
| E32 | A visible gameplay marker was ignored when snapping a dragged clip edge. | Drag a few pixels past 5.8 s with the same visible marker. Check the exact edge, marker removal and disabled snapping in timeline-highlights. |
| E33 | Some Studio H.264 encoders omitted the color signal inside the video even with a tagged MP4. | Check both the bitstream and container. The NVENC limited-range chart error in the Windows reader fell from 5.51 to 0.31 out of 255. See [delivery](COLOR_DELIVERY_CHECKS.md). |
| E34 | A native ramp could sample the wrong picture after a previous trim. | Retain fractional time on seek for the native path. The repeated-trim stress case retained all 43 expected frame codes, up from 40. |
| E35 | Native 24 to 60 fps Quality Lab delivery advanced twelve frames too early on half-frame ties. | Require the correct source at all 180 ticks in the three-second test and inspect [sample checks](QUALITY_TEST_RENDER.md). |
| E36 | A 0.10× paused optical flow preview could omit the previous picture during a long source hold. | Check three sparse holds independently at 60 and 120 fps. See [paused seeks](PAUSED_SEEK.md). |
