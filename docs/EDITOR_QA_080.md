# 0.8 editor regression ledger

This is a conservative checklist from the Windows investigation. Each number groups repeat failures and related inputs. New features and requests for controls do not count as defects. “Covered” means a change is in the development source and has been exercised locally. Release and installation checks are tracked separately. The first 33 are the set counted during development. Later findings have their own section.

| # | Problem | Reproduction or check | State |
|---|---|---|---|
| 01 | Dissolve discarded color | Compare transition RGB at and between endpoints | Covered |
| 02 | Duplicating a clip with a transition reordered material | Duplicate incoming and outgoing sides separately | Covered |
| 03 | Removing a transition left its automatic audio fade | Restore a cut and preserve manual fades | Covered |
| 04 | Ripple deletion could overlap neighboring material | Remove a range next to an overlap | Covered |
| 05 | Split audio dropped before a gain change | Compare signal before the boundary at half speed | Covered |
| 06 | Flipped matte crashed the renderer | Render a transformed matte | Covered |
| 07 | Editing a zoom value moved eased position | Compare the other channels along the curve | Covered |
| 08 | Fractional speed split prevented saving | Split at 56%, save and reopen | Covered |
| 09 | Scale was clamped inconsistently | Compare inspector range, preview and output | Covered |
| 10 | Held color keys blended on a software encoder | Inspect immediately before and after changes | Covered |
| 11 | Valid large older projects could exceed the save limit | Save, reopen and recover a 25,000-event project | Covered |
| 12 | Shorter relink froze the replacement | A 400 ms source froze 50 of 72 frames | Covered |
| 13 | Long filenames pushed the import window off screen | Open narrow windows with long paths | Covered |
| 14 | Tabs retained a previous layout after resizing | Change width while switching sections | Covered |
| 15 | Viewer clock clipped at narrow widths | Inspect current time in a narrow dock | Covered |
| 16 | Scrolling changed available library width | Switch between short and long lists | Covered |
| 17 | Cancelled Director requests could still be read | Cancel during an active request | Covered |
| 18 | Selected overlapping events could be hidden | Inspect visibility at four desktop scales | Covered |
| 19 | Speed preview chose the wrong input sample | Compare 161 frame positions including variable rate | Covered |
| 20 | Vector Motion preview path was unavailable | Preview an eligible motion clip | Covered |
| 21 | Larger registry crowded the selected clip out of the planner | Plan on 250 events, preserve selection and key ranges | Covered |
| 22 | Direct playback jumped backward on resume | Rapid pause, resume and alternate seek | Covered |
| 23 | Paused frame steps differed from the export | Compare 168 frame IDs across 14 fixtures | Covered |
| 24 | Replacing a file at the same path kept stale media | Replace PNG and MP4, reselect row and inspect thumbnails | Covered |
| 25 | End of file displayed the first frame | Finish a 360-frame clip, retain frame 359 | Covered |
| 26 | Enter in a numeric control dismissed dialogs | Test Return and keypad Enter in effects, impact and transitions | Covered |
| 27 | Fresh installation could lack filters for Anime / Vibrant | Isolate a computer with only the bundled LGPL build | Covered |
| 28 | Optical flow dropped the end of short exports | 24 to 120 fps over 1.25 s produced 141 of 150 frames | Covered |
| 29 | Interpolation could sample the next shot outside the trim | White sentinel after the retained dark shot, including RIFE | Covered |
| 30 | Worker could report success with audio and no video | Check very short trims and an empty interval in a variable-rate file | Covered |
| 31 | Editing text inserted an unrequested position key | Open at 347 ms between two position keys | Covered |
| 32 | Title presets destroyed an existing placement or other titles' motion | Change placement and Pop, then style the track | Covered |
| 33 | Unknown project font was lost on confirmation | Accept without changing a missing font | Covered |

## Additional findings

- Ultra with Anime / Vibrant could emit only 59 of 60 RIFE pictures. Check the last two pictures against the original sequence, including a grade before Temporal mix. Test a 303 ms trim on 24 fps input with a bright marker just outside the edit. Verify the output folder is created, the last retained picture is distinct and the marker stays outside.

- A live cut could briefly show black before a new decoder returned a frame. Verified a retained picture over 24 seeks including large timelines.
- Title reveal and animation could disagree with a rendered frame. Verified against the rendered title layer at four desktop scales.
- Stacking two animated GPU graphics after clip-level RIFE could repeat a picture nine times and jump into a transition. Corrected the intermediate filter clock. Repeated the 126-frame and 42-frame controls plus a full 768-frame edit.
- Prompted updates and a new UI can introduce regressions in areas beyond this ledger. Keep the native tests, worker checks and small rendered controls in the release gate. This ledger is not a guarantee of defect-free operation.
