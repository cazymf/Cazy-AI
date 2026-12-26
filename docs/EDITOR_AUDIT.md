# CAI editing audit

This ledger tracks reproducible editor behavior on the development branch. Results for one machine or media fixture do not establish performance on every project. Render outputs and source media stay outside Git.

## E01 · A split restarts a text reveal

A 2,050 ms title starting at 13 ms, with a 1,200 ms reveal, was split at 532 ms on a 60 fps timeline. The left half recalculated a shorter duration and the right half restarted the text. At 272, 532, 854 and 1,347 ms the lit text covered 30.0%, 3.5%, 14.4% and 30.0% of the picture width. The uncut export measured 10.6%, 22.5%, 30.0% and 42.3%.

The title now carries the original reveal length and accumulated in-point. The preview and renderer evaluate the same absolute frame grid. A new command in Title generator lets the editor deliberately restart a cut title. A new reveal duration also restarts it. Existing projects without this optional timing record retain their original behavior. An older editor cannot retain the new phase when resaving a split title.

The title-editor test saves and reopens the cut, decodes the actual MP4 at each timestamp, verifies the invalid timing guard and checks repeated cuts at 24, 30, 60 and 120 fps. In the private Windows run each pair of decoded images was byte identical. The first picture of the second half was inspected visually. Also checked the restart button.

## Reproduction

Build the native Release targets. Run CTest with output on failure. The title-editor test needs the regular FFmpeg runtime and an available font. To save the four uncut and split pairs locally, set CAZY_TITLE_COMPARE to a new, private, writable filename prefix. These small tests exercise the real export graph and FFmpeg decoder. They do not measure live GPU playback. For paused seek timing and the long-GOP datasets see [the separate benchmark](PAUSED_SEEK.md).