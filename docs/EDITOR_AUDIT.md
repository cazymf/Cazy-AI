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
