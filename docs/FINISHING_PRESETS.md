# Finishing presets

Open **File → Editing templates → Finishing presets** or type **finishing presets** in **Find a command**. The same dialog is on the Templates menu and in the Templates tab. It can copy a look between selected shots, move a known mix to another sequence, or keep an export recipe with a project.

## Save a setup

1. Select the video with the color settings you want. If more than one is selected, check the source shown at the top of the dialog.
2. Set the track mixer and Quality Lab controls as needed. In **Finishing presets**, choose **Current settings**.
3. Check the sections you want to reuse. **Show track and delivery details** lists the faders, affected tracks and picture controls.
4. Use **Save as…** to name the preset. You can cancel the dialog afterwards to leave the project unchanged.

Pick a saved preset to use it. Choose **Selected videos** or **All videos** for the color change. Uncheck the mix and delivery sections to leave them untouched. **Apply** is one undoable edit. Current settings also work directly for matching multiple clips.

| Section | What changes | What stays intact |
| --- | --- | --- |
| Look and color | The video's Look, brightness, contrast and saturation | Titles, still images, audio-only clips, clip effects, motion, crop and keyframes |
| Master and track mix | Project master and matching video and audio track gains, stored mute levels and track effects | Added or unmatched tracks, clip volume, fades, pan and gain automation |
| Quality Lab delivery | Canvas lock, output size and fit, frame rate, encoder, quality, sampling, motion and picture controls | Source, model paths, custom restoration, scratch, output, marked time range and export scope |

The track mix applies to the project even when just one video is selected. Track matching uses the numbered track, such as V1 or A2. The delivery section changes how a future render is prepared. It never starts one. Availability checks for encoders, models and frame generation still apply at render time.

## Reopen, undo and share

Saving the project keeps the actual clip settings, track values and a validated copy of the applied delivery recipe. You can reopen on a machine without that library preset. **Manage → Unlink project delivery** returns to the earlier session settings while retaining the grade and mix. Undo also works for unlinking.

Applying a finishing preset is disabled during an active render. If history changes during an export, Quality Lab waits for the active job to finish before changing its controls. A manual Quality Lab change after applying the preset takes precedence over a later undo or redo. The history entry still restores the project recipe. To keep a manual adjustment in the project, apply **Current settings** with only delivery checked before saving.

Named presets belong to this computer. Undo changes the project and leaves the named library intact. **Manage → Export checked sections** writes a new `.cazyfinish` file. **Import preset** asks for a local name before adding a validated file to the library. Neither action applies settings to the project. Names must be unique. Existing files are kept. The data-only format accepts version 1, a name, and one or more explicitly supported sections up to 16 KB. Paths, custom scripts, unknown fields, duplicate tracks and incompatible frame-generation settings are rejected. Optional project delivery fields use the existing project schema. Older installations may discard the extra field on save.

## Verify the edit

Use a new absolute output directory for every run. The worker and the editor's usual FFmpeg tools must be available. Without the output variable the editor uses temporary test storage. The extra Python check uses a second FFmpeg decoder and the standard library.

```powershell
$env:QT_QPA_PLATFORM = "offscreen"
$env:CAZY_TEST_FINISHING_OUTPUT = $freshDirectory
ctest --test-dir $build -R '^finishing-presets$' --output-on-failure
python -B tests/finishing_render_benchmark.py $freshDirectory --ffmpeg $secondFFmpeg --ffprobe $ffprobe
```

The test saves a named preset through the menu, applies it from command search, tests both video scopes, preserves a title and existing animation, checks malformed input, unlinks and restores delivery, and opens the project in a fresh editor after deleting the temporary library entry. It also changes a manual sharpening value across history operations and exercises undo while the final movie is rendering. It compares the marked interval from 0.250 to 2.750 seconds before and after applying the preset.

The Windows run decoded 60 pictures at 24 fps and 150 pictures at 60 fps. All 105 graded pictures had a neutral patch at RGB (89, 89, 89). The third clip retained its red patch across all 45 pictures. With 50% master and 50% track gain, the median amplitude ratio was 0.25015 over 48 corresponding 50 ms windows. Seven coded pictures passed the limited Rec.709 metadata and range check. These are synthetic SDR checks on a small fixture. They do not qualify every optional encoder, machine or model.

### Paused color and encoder fallback

The test parks the monitor at 650 ms during an animated zoom, applies the grade to all videos, undoes it, then applies to the selection only. At 1,500 ms it repeats undo and redo on the second video with a sharpen effect. It checks the untouched third shot separately. Each assertion requires an actual visible color sample and a settled signal for the parked timestamp. The log distinguishes the first matching picture from the settled picture. On one concurrent native and portable run, the native monitor first showed the new grade in 20–22 ms, then reached RGB (89, 89, 89) in 208–253 ms. A cached undo took 3 ms. The portable monitor presented its final grade in 71–85 ms. Those measurements preceded the [paused colour and transform change](PAUSED_SEEK.md#paused-colour-on-animated-clips). On the same fixture, all eight revised monitor captures matched the earlier PNGs. The all-video and selected grades on the moving zoom settled in 36 and 15 ms respectively. The sharpened second clip settled in 36 ms. A cached redo took 3 ms. The delivered 60 and 150 frame counts, seven coded SDR checks and 48 audio ratios were also verified again. These figures cover a small synthetic edit on one host.

With CUDA hidden only from each isolated test process, automatic delivery selected the bundled OpenH264 encoder. A separate run with a private copy of the already installed and verified optional media tool selected x264. Both passed the paused checks, 210 delivered picture checks and 48 audio-window ratios. The output stream tags were checked for the encoder actually used.
