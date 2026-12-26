# Checking a short render in Quality Lab

Open **Quality Lab → Test render…** from the editor. The current export scope still controls which portion is available. Choose the entire edit, marked interval or selected clips' time span first. A selected span includes other layers visible there.

The default is a four-second recommendation. Change it to three or five seconds, centre it on the playhead, enter the start in timeline seconds, or check the beginning of the scope. Short ranges use every available frame. The dialog reports the selected endpoints, actual frame count on the project grid and encoded time for that count, plus the chosen output rate. A 620–1020 ms mark at 24 fps covers frames 15 through 23, so the test contains nine frames over 0.375 s.

**Render test** prepares just that edited master. It runs the regular delivery worker and final frame audit with the current output settings. It keeps the input media, test and full delivery separate. After success, **Open test** opens the new MP4 on demand. The status line gives its path, total elapsed time including preparation and file size. The export folder's **Quality Tests** subfolder keeps a separate dated directory for each attempt. Cancel during preparation or processing. **Retry test…** reopens the options, refreshes the timeline and creates a new output. It never selects a previous test or full export as the destination.

## How the suggestion works

The planner reads edit metadata locally. It scores intervals on the actual project frame grid, without opening media or loading a model. Each visible layer contributes work for its duration. RIFE, optical flow, slow or changing speed, shutters, transitions, overlapping layers, titles, enabled effects, masks and transforms add weight. Speed changes are located on the timeline using the clip's velocity map. The centre half of each candidate carries extra weight to leave context before and after an event. Equally weighted candidates favour the playhead.

Window scores come from an integrated event list, with boundaries at clip and effect changes. The work grows with the edit's event count. A longer empty section does not require a scan of every frame. The estimate cannot know source decoding cost, the cost of a specific shader, GPU contention or how RIFE will behave on particular pixels. A short sample can also start without context available in a longer export. Use the measured sample time as a check on that interval. Full-job time can vary.

## Verification

```powershell
$env:QT_QPA_PLATFORM = "offscreen"
$env:CAZY_TEST_QUALITY_OUTPUT = $freshDirectory
ctest --test-dir $build -R '^quality-test-render$' --output-on-failure
```

The optional output variable must be an absolute new path. Without it, the test uses disposable storage. It runs the real Studio editor, timeline master, Quality Lab worker and MP4 decoder with isolated settings. It requires FFmpeg, FFprobe and Python. No video viewer launches.

The fixture contains a 24 fps numbered source with a sparse interval, an overlapping dissolve, an edited grade, a title and a synthetic audio tone. The automatic recommendation covered 4.5–8.5 seconds and the 96 edited frames matched their original identifiers. Both marked ranges [620, 1020) and [680, 1030) produced nine frames each, starting on the held source picture. Tests also exercise a manual 60 fps output, cancellation during both stages, an intervening file, a damaged master, retry, and the full 240-frame movie after testing. The selected recipe and the old delivery stay intact.

The independent review checks the red field, visible white title, graded grey tail and active sound before and after the dissolve. All five assertions passed. A sampled visual review without an approved reference still requires inspection. Selected source, result and difference images were checked manually. These generated shots do not establish performance on large real projects or guarantee every model and filter combination.

## Checking delivery cadence

After the run above, keep the output directory intact. Run the following with a second FFmpeg build to compare every delivered picture with its expected source and the corresponding full export picture. The decoder also checks 50 ms windows of the continuous test tone, the old output and a file deliberately placed in the way of a running test.

```powershell
python -B tests/quality_render_benchmark.py $freshDirectory --ffmpeg $secondFFmpeg --ffprobe $ffprobe
```

The first marker failure occurred at 60 fps output frame 12 when master picture 5 at 24 fps was displayed a tick early. Rounding 5/24 s to 208333 microseconds moves an exact 12.5-tick tie below the midpoint. Quality Lab now trims complete validated integer-rate Native / Duplicate timeline masters by frame count before cadence conversion, preserving the original clock. Fractional trims, original variable-rate footage, fractional rate input, temporal models and image sequence intermediates keep their existing timing paths.

Both native and portable fixtures decoded 606 pictures correctly including the complete export and five short tests. FFmpeg 7.1 decoding measured at most 0.1223 mean absolute channel error per frame on the 0–255 scale relative to the complete render. All tone windows had RMS above 0.056. This test covers the timeline-master path, not the quality of any AI interpolation model.
