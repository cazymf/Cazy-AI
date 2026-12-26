# Find a shot and adjust it while paused

## See the contents of a clip as you edit

Click the film icon beside the timeline zoom slider, choose **Tracks → Show timeline filmstrips**, or press **Ctrl+Alt+F**. The same command is in Playback and can be remapped. Use **Fit** for the overview and zoom in for closer spacing. Drag a video track divider to change the height. Compact view retains its own heights. The switch is saved on this computer, and resetting the layout turns it off.

The pictures show the original source along the timeline. They follow trims and speed changes, including local ramps. They do not include grading, transitions, generated frames or text overlays. Click the time ruler for the composited frame. On a wide overview CAI can pick a nearby sync frame inside the tile to avoid decoding seconds of footage. At a closer zoom it samples at the tile's center. The portable decoder can pick the next available frame.

Pictures fill in as you work. Hidden tracks and offscreen cells do not request new pictures. An unreadable cell stays blank. The audio waveform remains in its own lane or below the pictures.

## Choose clips by picture

Open **Import media**. Large thumbnails appear for visible video and image files. Scroll to bring more into view. Use the size menu, right-click in the file view or hold **Ctrl** and turn the mouse wheel. There are four sizes up to **Extra large thumbnails**. **Details** keeps small pictures beside the names and adds file information. The chooser remembers the view and sorting.

The chooser reads stills and representative video frames in the background. Audio, unavailable files and formats without a readable picture can still show an icon. Opening a folder does not import its contents. Select one or more items and confirm as usual.

## Set the preview

1. Choose **360p** in the viewer for a lighter picture or **720p** for more detail. This changes both paused and playing quality, including when the old project was opened with a separate paused setting. The viewer keeps the same framing. At a small window size the difference may be easiest to see in text and edges.
2. Look at the dimensions above the paused timeline. A 16∶9 HD project gives 640 × 360 and 1280 × 720 respectively. Portrait projects keep their orientation. CAI limits the picture to the project resolution. Export settings stay independent. Changing only the resolution during direct or live playback keeps the clock running. Switching media sources or rebuilding a rendered effects segment can still interrupt playback.
3. For separate values, use **Settings → Timeline preview…**. Set **Paused quality** to **Match playback** or override it. The viewer selector shows the effective paused choice when paused. Leave **Paused frame rate** at **Project frame rate** for frame stepping.

Click a timeline point to see that frame. For continuous scrubbing, drag the slider under the viewer or grab the small red playhead handle at the top of the ruler. CAI finishes one picture and samples the latest pointer position as you move. Release to go straight to the final position. Intermediate positions can be skipped. The upper band of an existing selection still moves that range and its ends still trim the range. Use the viewer slider if the red handle overlaps a range.

When you jump, CAI asks for the current picture first. Older requests cannot replace a later selection. Paused editing uses a separate frame path, so finding a shot does not require encoding a playback segment with audio. Supported straight cuts can settle directly. **Draft · refining FX** means some detail, effects, titles, timing or transitions are still being evaluated. Allow that pass to finish for critical checks. **Maximum** requests the full effects pass. Playback of demanding compositions can still need buffering.

On supported Windows recordings, CAI can reuse the original frames it just decoded for effects, layered clips and short motion blur. It can also reuse those frames as you change inspector values while paused. This works with the NVIDIA cache off. Phone rotation, retiming, optical flow, long shutters, transitions and complex colour conversions may take longer. The full effects pass always works at the selected viewer resolution. Choose **Maximum** to inspect the picture at canvas size.

The optional **Accelerate jumps in demanding clips (NVIDIA)** setting builds a temporary index and short-keyframe copy for eligible slow H.264 and HEVC recordings. It needs a compatible decoder and encoder, enough cache space and a matching frame clock. **Seek preview** identifies the temporary picture. A settled frame comes from original media. A first visit may still take longer while this cache builds. Switching the option off clears it. Its budget is 1.5 GiB per open editor project. Sources and exports are unchanged.

For comparisons at a parked playhead, let the image settle, change the viewer size or toggle an effect, then switch back. CAI can restore completed views of the current and previous edit while the source files and frame rate still match. A further edit, a source change or pressure on the cache can require a new render. A single paused optical-flow picture can skip computing unused in-between images once it has a half second of history. Early frames and temporal blur still need the full calculation. Wait for the finished picture when checking a slow-motion edit.

## See and reset changes

Pause on a clip and adjust **Motion → Scale**. The image and the zoom field follow valid changes. Use **Apply changes** or **Ctrl+Enter** to commit the edit. A preview alone leaves the saved project and undo history unchanged.

For a detailed crop, set the canvas to **Fit** and adjust **Scale** and position. For example, 200% scale on a 2560 × 1440 recording in a 1280 × 720 viewer shows 1280 × 720 source pixels. Panning moves that window across the recording. On compatible square-pixel SDR clips, crop and colour changes also retain the available source detail. Rotation, masks, effects and animated scale can still require processing in canvas coordinates.

On supported Windows builds, the paused viewer can apply crop, position, scale and colour directly to the current source frame. An eligible parked edit can appear at its final quality on the first update. Large images, stacked effects and retimed clips can still show a draft first. The final export always reads the original media.

| What you want | Control |
| --- | --- |
| Go from 169% to the default 100% without resetting other fields | Double-click the **Scale** label. |
| Restore placement, size, rotation and opacity | **Reset Motion**. Confirm first if there are motion keys. |
| Return to the last applied clip, even if its scale was 169% | **Revert**. |
| Reset other controls | Use the inspector section or tab reset. Check the preview and click **Apply changes**. |
| Restore the inspector settings together | **Reset all clip settings…**. Read the timing and keyframe warning, then apply. |
| Restore preferences | **Settings → Reset to defaults…**. Leave all groups checked or select individual groups, then confirm. |

Clip-wide reset keeps the media, source trims, timeline position, links, title text, transitions, gain automation and separate Video FX stack. Resetting timing can change duration and linked timing. Reset effects in their own editor when needed. Revert discards a pending reset. Undo reverses an applied clip edit.

App preferences cover preview, import view, keyboard shortcuts, workspace layout, Quality Lab, AI Director, resource limits and the update channel. This command preserves the timeline, pending clip edits, personal folders, media, favorites and saved presets. It does not delete files or reset clip values. A busy tool may require finishing the job or excluding its group before a reset.
