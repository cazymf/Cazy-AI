# Development log

## v0.9.0 released · Smooth playback and Fight Studio

[PR 32](https://github.com/cazymf/Cazy-AI/pull/32) passed the Windows build on 8fc0bac. The merged source tree matched. [Main build and release](https://github.com/cazymf/Cazy-AI/actions/runs/51950115635) published [v0.9.0](https://github.com/cazymf/Cazy-AI/releases/tag/v0.9.0) at 8ee07b0. The installer is 34,225,899 bytes. Its SHA-256 is `63d482fdef3cf3ee910f781c4505ed6bb24bc47cc2346436a6864dc7ff3cc310`. The tag, GitHub asset digests, checksum file and both tagged and latest manifests matched. An isolated build of the 0.8.1 updater found and verified that download. The 0.9.0 updater reported current.

The clean local build passed 74 offscreen and eight native Windows checks plus 69 motion tests. After preserving the previous installation, Setup reused all ten verified media files. The installed 0.9.0 executable passed startup and seven focused tests covering policy, update safety, project safety, grouped editing, playback, streaming and Fight Studio. A saved edit was unchanged. A local QA review recommended checking the app settings namespace separately from project upgrades. Only the new project features need schema 5.

The 63 s mixed-format draft delivered all 3,780 pictures with 3,779 viewer paints, maximum paint interval 31 ms and no buffering stops. During a concurrent compile it delivered 3,779 with 3,778 paints. Smooth sacrifices resolution on heavy sections. Keep checking long edits on additional systems and rig-specific contacts. See [playback measurements](docs/PLAYBACK_REVIEW.md) and [update guidance](docs/UPDATE_SAFETY.md).

## Start from the opening cut and protect detailed effects

ReviewTransport can decode the opening shot and a first pitch stretch without waiting for the next shot. Replacing the short lead with the uninterrupted mix kept filter history intact. Detailed Edge Glow now gets a larger work estimate. Fixed resolutions and delivery output keep their chosen settings. Added stream-review cases for an offline following shot and a cached seek through two stretches. See docs/PLAYBACK_REVIEW.md for setup and limits.

Before this change the previous candidate passed 74 offscreen and eight native checks. The updated build passed ten focused checks. On a private edit the cold Qt start fell from 873 to 493 ms. Both audio captures matched the full mix sample by sample. Three 60 fps tests with different codecs painted all 3,780 frames in total. Recheck the full Windows suites and packaging on the new head before merging. Longer or more expensive edits can still need preparation.

## Isolate a diagnosed scheduling problem without changing Windows

A repeated local arithmetic failure independent of the editor motivated an opt-in compatibility control. The default does nothing. The new processor policy, editor settings, resource reset and CMake test keep inherited restrictions and check the system mask before skipping one index. Settings take effect at relaunch. No processor number is hardcoded. See docs/UPDATE_SAFETY.md. This cannot establish or fix a hardware cause.

The initial 0.9 build passed 73 offscreen and eight native tests and a private setup staging check. The integrated change passed six focused checks including the real dialog, child process inheritance and clearing. All 69 local motion tests passed on the restricted process tree. Next repeat the full build and verify the PR, setup, update manifest and installed app. Continue to keep earlier project files available.

## Prepare 0.9.0 for Windows verification

CMake, README, release notes, roadmap and the Windows release description now cover Smooth, editing tools and Fight Studio. The combined playback pass completed 18 checks, followed by 11 workspace checks including a real short MMD test render. In a 32.9 second layered exercise the viewer painted all 1,974 images with a largest gap of 24 ms. Loader activity can still miss a frame. A separate single-effect pass under load skipped one of 1,122 images. The lowest automatic size is for timing, with separate controls to inspect detail. These measurements are local examples.

Next verify a fresh Release build, check the app and installer, and require Windows CI on the exact pull request. Check the published manifest and setup against the tag before installing. Older software cannot read a project using the new schema. Keep existing projects untouched.

## Lantern port stage

Scene now offers a moonlit harbor with ferries, animated lights, water reflections and a clear fighting floor. The Qt resource archive includes the scene builder. Changing the stage leaves solved timing intact. Clean review keeps the neutral grid.

Checked the original cast in several views, saved and reopened the Blender scene, and compared a 720p frame exactly. All 69 Python checks passed. An offscreen Windows test rendered a 180-frame clip with a sparse generated PMX fixture and one built-in character, verified the movie and exercised timeline handoff. Both stereo channels had zero sample lag versus the generated track. The set is designed for the included cameras. Check custom angles and costume clearance independently. Next run the complete Windows candidate.

## Keep stacked effects streaming and avoid scanning inactive media

Smooth uses per-section picture sizes, measures available lead and gives the heavier Edge Glow pass extra room. The monitor shows the actual size. Sound keeps its clock. Rolling picture and sound preflight now resolve contributing media after split reconstruction. Source validation and export destination checks remain in effect. The editor keeps a retired blue range off the ruler when automatic preparation is disabled.

Twelve Windows tests passed including real mixed-size playback, a missing file on an unrelated section, and the case where that same file must stop the current mix. Four serial 60 fps stress reviews showed 7,896 of 7,896 pictures. Another loaded run skipped two. The [playback report](docs/PLAYBACK_REVIEW.md) describes the test conditions, memory limits and 240p emergency draft. Next test the combined editor and packaged application. A hard decoder underrun can still require a rendered preview.

## Keep the wrist clear between sword beats

Adjusted the reach reserve as the sword winds back and hold the low guard until the parry arc has cleared. Added grip, crossing and fast-elbow regressions in the solver suite. In one 750-frame pair, fully occluded blade samples fell from 204 to 121 in the locked view and from 159 to 108 in the directed view. Some individual angles still hide the edge. These are mesh visibility samples for the built-in cast. All 68 movement, timing, direction, job and sound checks passed on the revised implementation. Keep testing body clearance in longer imported-rig shots.

## Preserve complete windows when cancelling the next one

Changing preview quality or disabling automatic preparation cancels only the unfinished tail of each queue. The source stamps still reject replaced media and clearing the review still frees completed frames. Seven targeted Windows checks passed, including a one-frame lead at the cancellation boundary. In a longer two-picture, two-audio check the first moving frame on return took 11 to 15 ms instead of 308 to 376 ms. Continue with sustained layered playback and installer validation.

## Hold onto playback pictures after adding notes

VideoExport now compares the reconstructed picture spans without discarding cached pixels for beat analysis or marker notes. The split clock still matters. The streaming regression covers both cases. A local Studio replay of the same two-picture and two-audio edit kept all 40 sampled images, with both annotated seeks near 2 ms instead of more than 300 ms. Eight focused Windows tests passed. Updated the playback report with the repeated 262-frame reviews. Long overlapping high-frame-rate layers can still run down the buffer. Measure sustained rates and test a bounded response in Smooth next.

## Keep an impact rhythm through cuts

Impact sync, its designer and the local edit planner can target an explicit selection. The editor shows each affected picture and commits the validated group together. A single-clip request keeps its existing scope. Coverage in the impact and workspace tests includes stacked pictures, gaps, audio-only tracks, short trims, a blocked clip, cadence and undo. The decoded three-cut 30 fps fixture showed the first and third cues with mean channel changes near 60 of 255. The skipped middle cue stayed under 2. All 11 selected editor checks passed on Windows. Recheck the combined editor before shipping and retain the independent release gate.

## Guard spacing, approach steps and portable sound

Combat solver now reserves clearance for a folded hilt, favors continuous wrist roll and clears the toe sooner before a stride or kick recovery. In a 750-frame paired scene, a deformed mesh check went from 87 blade-to-body frames to zero outside the deliberate gripping fingers. The largest measured hand step fell from 94 to 41 degrees. Two grip exceptions remain in a wider sweep. The fixed-camera review showed takeoff and landing without accents or camera motion.

Combat scene and job now share the verified Foley take with the saved Blender scene and MP4. Only the generated sound is packed. Delivery waits for the checks. Windows with Blender 5.3 passed 65 Python checks and a live UI run with a generated expressive PMX, cancellation, 180-frame movie, timeline placement and undo. Next test the full editor and mixed camera plans, including the wider grip exceptions.

## Respect the current update channel throughout an update

Updater now requires both the original request and the current preference to permit an experimental release. It rechecks before using the cache, completing a download or starting Setup. The isolated update-safety test uses in-memory metadata, refuses a stale experimental offer and accepts a stable retry on the same updater without contacting GitHub. Two negative controls failed on the old acceptance paths. Eight integrated checks passed. The earlier mixer lifetime correction passed 25 consecutive full playback reviews.

Recheck the complete Windows build including editing-controls, which failed on an earlier hosted build before the meter correction. Confirm manifest and installer hashes only after publication.

## Keep the audio meter within the player's lifetime

An intermittent access violation after playback was reproduced in two isolated tests. Both call stacks ended in the Qt 6.8 audio buffer output destructor calling its previous player, even after detachment. Move the reusable meter into PreviewMonitor and declare both that tap and MixerDialog's samples after their players so they are released first. The old full test failed on the 18th instrumented run. Fifteen Release checks and 150 shortened exit trials passed after the fix, including 13 with a queued device lookup. A lifecycle assertion now checks the order directly.

ReviewTransport also presents the first valid composited image during cold seek and Play while waiting for a continuous lead. It reuses the image when starting the clock. Playback quality, warm preparation and Fight Studio have more precise hints and command search terms. Next run the extended exit and marker tests, and verify the packaged build.

## Resume near a buffered edge

ReviewTransport now checks a continuous lead across both queues before starting playback. Only the end of the requested range can shorten the lead. A private seek to the last picture of a warmed block previously played one frame and fell back to a full movie. The new regression in stream-review fails on the prior implementation. Seven affected tests passed. A separate 32.9 second, 60 fps run with a 1440p120 source delivered 1,974 of 1,974 pictures at 720p, a 249 ms first frame and a 25 ms maximum gap. This test used a muted physical audio sink.

Next verify early presentation on uncached seek and Play, including cancellation before the clock starts.

## Parked filtered edits and title scratch work

PausedTimeline now recovers a previously verified spatial source after its original planes have been evicted. StaticZoom and VideoExport keep fit, Sharpen or Vignette and the transform in export order. Unsupported combinations use the previous route. Temporary preview titles use faster lossless compression.

On one dense Windows fixture, returning to a sharpened clip gave a 10 ms median draft. Refinement after eviction was 143 ms versus 374 ms. The next two scale edits settled within 21 ms instead of 372 to 394 ms. All 39 still comparisons and 1,003 decoded delivery frames matched. Fifteen offscreen checks passed. The skipped OpenGL case passed with three other native GPU checks. Eight follow-up checks passed after the title change. Test cold play from the last few buffered frames before release.

## Integrate Fight Studio direction with editor playback and updates

Merged the optional direction entry point and the update guard in FightStudio. The stable installer must start before the last recovery copy is retired. Windows Release passed 12 editor and render checks followed by seven startup, workspace, project and updater checks. All 61 local Python checks passed using the installed codecs. Windows packaging now runs the reference and movie checks against the test installation, plus the director and Foley suites.

Next check high guards during armed exchanges, particularly wrist rotation and hilt clearance. Playback and effects testing continues in parallel. This is a development build.

## Protect imported rig performance and head accessories

Combat MMD checks the PMX or PMD attachment and actual skin weights before animating one supported rear hair or ribbon chain. The anchor stays fixed. Ambiguous connections stay at rest and the report lists the channels used. The Blender 5.3 fixtures measured 23 to 34 mm tip motion across separate 24, 30 and 60 fps examples, with body and attachment differences under 0.001 mm. These generated sparse rigs test geometry and data, not costume quality.

The first UI check looked for Scene controls while Exchange was selected. After explicitly opening Scene, two 180-frame, 720p60 jobs passed with cancellation, audio, reopening and timeline handoff. The expressive one reported blink, brows, gaze, both finger curls and hair. Largest sampled contact drift was 2.46 mm or less. Next inspect the full-body weapon trajectories, then run the integrated tests.

## Direct an exchange, judge its impact and deliver sound

Fight Studio now accepts guided choreography and optional local Ollama outlines with reference burst timing. The preview and Blender workers share action marks, typed contact checks, selectable accents, guarded hit stops, motion-responsive framing and original synthetic movement audio. Misses stay silent at the hit and become notes on the timeline. Use [Fight Studio](docs/FIGHT_STUDIO.md) for controls, portable plans, camera and rig limitations.

The Qt integration checked live local inference, a separate timing clip, a 180-frame render, cancellation, file decode, timeline handoff, recovery and undo. The five Python suites passed 61 tests. Blender 5.3 checked accent visibility and cut boundaries across three frame rates. A second 750-frame original exchange included 19 actions, 11 impact sounds and no measured AAC offset against its generated waveform. After inspecting near misses we adjusted automatic angles and protected quick follow-through from compressed body motion. Six moves do not cover arbitrary choreography. Continue with imported rig limits, project markers and combined build checks.

## MMD texture boundaries

Updated the optional Blender importer to check local paths before resolving references, restrict external images to the selected package and reject redirected or invalid sources. The new in-package test loads a 2×2 texture on both formats, rejects outside paths and confirms the original data remains unchanged. Windows Blender 5.3 passed the generated PMX/PMD and expression checks. Next integrate the reference timing reader.

## Rolling graphs, responsive cancellation and dense selections

VideoExport appends segmented picture and sound graphs to independent review buffers, retains cumulative sample boundaries and skips duplicate title draws. Main cancels superseded work, keeps the meter tap alive and preserves the visible member during group scale changes. TimelineView requests waveform batches without a timer per clip. Release CTest passed 21 of 21 checks, including the new 29 fps review-window test, two-clip canvas keys, cancelled titles, source swaps and waveform replacement. See the [timings and limitations](docs/PLAYBACK_REVIEW.md).

Next check still-frame adjustment latency after source eviction, run the integrated Windows suite and verify the packaged application.

## Impact timing from the edit

The impact designer, creative tools, local commands and Director review labels share five additional timing options for markers on the project timeline. A contact means a hit or a block. Explicit hit, block, counter and highlight modes filter independently. Range starts fire once. No soundtrack lookup or music analysis is needed. Repeating exposure pulses remain opt-in. Existing beat and transient modes keep their timing.

The build passed eleven editor checks plus focused rhythm and control checks. The decoded marker test produced accents on frames 6, 18 and 30 at 30 fps. The new controls were also exercised through an actual modal preview, undo and redo. Continue with segmented playback and the full paired movement update.

## Progressive playback and interactive editing

ReviewTransport and VideoExport now supply bounded Smooth picture and sound queues. Main and TimelineView expose a shared buffered range, immediate cached scrubs, an independent paused still, stale file guards and a full-movie fallback. The color fixture checks 601 and 709 at both ranges, moving scales and mixed cuts. Title, effect stack and paused edits now use background work, correctly numbered title windows and absolute keyframe focus. The [reproduction guide and results](docs/PLAYBACK_REVIEW.md) cover effects, audio edits and rolling sections.

Windows Release passed 24 targeted editor, display, delivery and transport checks. A cold 8.743 s edit played all 262 frames after 973 ms. A separate warmed review started in 15 ms. Next work includes multi-window compositions, grouped edit focus, direction tools and release verification.

## Preserve new project edits across rollback

Guard timeline markers, finishing presets saved in a project and retained title reveal timing with schema 5. Projects without these features still write schema 4, including after removing all new fields. The previous version must refuse projects it would silently simplify on save. The new loader still reads existing files. The migration check exercised both directions with disposable projects and the previous reader. See [update safety](docs/UPDATE_SAFETY.md).

All ten focused integration tests passed in the combined editor. Next verify the streaming player, new direction tools and final delivery through the public update channel.

## Safer updater handoff

A verified installer must wait for active renders, transfers, analysis and editor approval. Recheck after dialogs. Defer recovery cleanup until the installer really launches and avoid a second close prompt after launch. The editor now coordinates exit with the standalone workspaces and the updater reports launch failure. See [update safety](docs/UPDATE_SAFETY.md).

Seven Windows integration tests passed after merging into the playback build, including cancellation, recovery, Fight Studio, playback and inspector checks. The installer call was replaced with a counter for these tests. Next run the complete suite and verify the actual signed-off public installer against the updater manifest.

## Continuous timeline review and reusable audio

SequencePreview now honors render-ahead on ramps and FX. Short eligible movies can prepare while paused and survive a quality round trip. Smooth uses the real retiming and mix with a lower-cost preview. Shift+B and automatic playback can reconstruct audio without changing valid pictures. The editor stops stale sound on quality changes, preserves the presented frame on pause, and prevents rejected or cancelled mixes from re-entering indefinitely. A draft shortcut appears during long preparations. See [playback evidence](docs/PLAYBACK_REVIEW.md).

A Release build on Windows passed 10 focused CTest cases including the Studio transport, HD remix, source replacement, reentrancy and the slow split. Editing a separate track, restoring the original mix and finishing playback without an extra window were exercised. The retry guard also covers a corrupt manual cache. Full FX cold startup remains expensive. Next measure an earlier first picture without skipping required effects or audible edits, integrate concurrent color and animation changes, then rerun the complete release suite. No installer was published at this checkpoint.

## Preview audio remix for an unchanged picture

Added `VideoExport::startPreviewRemix` for a caller that has already verified the exact picture, media and LUT stamps, sampling clock and time window. The caller must also preserve any split joins that affect picture sampling. This API accepts a single render window and an intact zero-based H.264 MP4 of the expected dimensions, frame rate and frame count. It counts video packets, reuses the existing stereo, Rubber Band, clip gain, track effect and master mix paths, and stream-copies the cached video. It publishes to a new file only. On rejection, the caller may retry with an ordinary render unless the job was cancelled. No Studio, optical-flow or GPU visual pass runs during remix. This checkpoint supplies the renderer and test only. Preview selection remains the caller's responsibility.

Run `CazyCreativeTest --preview-remix-regression` with `QT_QPA_PLATFORM=offscreen` and `CAZY_TEST_PRIMARY` set to a root containing `Dependencies/RubberBand/rubberband.exe`. Set `CAZY_TEST_REMIX_HD=1` for a synthetic 2560×1440 120 fps H.264 input using OpenH264. The smaller synthetic case and three HD runs passed. A 640×360 60 fps window starting at 450 ms crossed two linked speed ramps and included optical flow. All 326,639 H.264 bytes, including an injected SEI marker, matched the cache. All 67,584 decoded stereo sample pairs matched the fresh full render including AAC padding. Adding, moving and removing a gain-keyed independent bed, master mute, cancellation, invalid duration, changed cache, protected destination and a normal render on the same worker passed.

The HD test took 573/487/493 ms to remix versus 2589/2322/2371 ms for the same fresh audio with a full picture render. These are synthetic worker timings, excluding initial cache creation and player startup. Velocity audio, audio gain, stereo layout, audio automation and preview cache regressions also passed in a private offscreen build.

## Native cadence and sparse hold verification

The combined 2f0afb3 build passed 18/18 focused checks. In a paired 19-case optical flow run the two builds had identical first pictures on 221 requests, identical settled pictures on 218 requests and identical movie pictures across 3,757 frames. The three changed holds were closer to the movie. Median time to the settled frame on 130 timed seeks fell from 399.01 ms to 296.67 ms. Draft medians were 2.71 and 2.44 ms. The benchmark uses a separate retained baseline build, with paths supplied by the caller.

For Quality Lab, the 24 to 60 fps cadence fix passed 40 worker guards and eight focused desktop checks. A separate FFmpeg build decoded all 606 test and delivery frames and every audio window, with a maximum RGB mean error of 0.1223/255 on a sample frame. Checked output collisions, the original movie, and cancellation. Continue with reusable finishing presets, Fight Studio integration and full Windows verification.

## Fight Studio panel sizing

The GitHub Windows build at 889eaca reproduced horizontal clipping in the fine-contact panel with Qt's glyph fallback. A local replay without the test font directory also failed. Shorter action names and a text-aware minimum panel width now fit the same test sizes. The test still checks for horizontal overflow at both widths. Continue the combined build with the independent normal-font check.

## AI Director model list

An embedding-only local installation could be offered for chat and win the smallest-model fallback. The local picker and edit planner now share an eligibility check, preserve an explicit supported choice and honor completion metadata when supplied. Repaired two garbled progress messages. The installed all-minilm entry identified itself as embedding only. Windows studio-defaults passed the combined remote, embedding, OCR, explicit and automatic choice test. Continue controlled local action drafting without transferring files or installing models.

## Imported rig performance, misses and footwork

Added an opt-in PMX/PMD pass to the Fight Studio Scene tab and a summary of keyed controls. Original PMX and PMD fixtures test actual eye, brow and finger motion after reopen. Unsupported channels remain at rest. The side step now displays the measured direction and path clearance. Two 30-frame H.264 renders showed a flash on the original hook and none after moving the target 20 cm off the opponent. The missed version had zero target error but a 188.77 mm body gap. The first integrated editor build passed 15 focused checks. Next test the combined retarget worker and local direction.

## Fight Studio integrated editing checkpoint

Added a dedicated two-actor workspace under Studios and MMD Studio. The new fight_canvas and fight_studio sources edit contact timing, role, attack, response, world target and camera choices. The combat workers solve original rigs, frame and draw a staged exchange in external Blender, then check the MP4. Timeline handoff, marker conflicts and undo share the project validation path. Saved plans contain data only. See [Fight Studio](docs/FIGHT_STUDIO.md).

Windows Release passed the Qt controls and job tests, with separate live cancellation, end-of-movie playback, combined history, reopening and collision checks. An inspected 720p60 NVENC aerial take delivered 180 of 180 pictures in 21.82 seconds in the worker with five contact marks. The two imported original PMX fixtures kept combined worst endpoint drift below 3.1 mm on the sword sequence. Blender 5.3 reloaded PMX, PMD and original combinations in isolation. Twelve solver and five camera and worker tests passed. The 4.5 runtime, arbitrary imported rigs, facial transfer and physics remain unverified. Next test broader evasive movement and director planning, then the full editor release.

## Integrated marker, trim and sample delivery checks

Windows Release at ed60520 passed all 18 focused checks including quality-test-render, timeline-highlights, ripple-playhead, hdr-delivery, preview-safety, velocity-seek and project-safety. No skips. The earlier marker build passed six checks at each of four display scales from 100 to 200 percent. In a live playback check the playhead advanced from 333 to 633 ms without a revision change when M was pressed.

Q and W retained the expected 468 decoded pictures across four project rates. The sample picker selected 4.5 to 8.5 seconds of a ten-second overlapping test edit. An independent decode of that sample matched all 96 pictures in the full MP4 within a maximum frame-average RGB difference of 0.110 out of 255. Inspected both rows including the title. The separate 24 to 60 fps Native / Duplicate cadence fix is still under test. Next check the combined optical flow matrix, delivery cadence, preset persistence, and contact editing in a dedicated fight workspace.

## Slow optical flow on sparse footage · development build

- The half-second pause buffer at 0.10× misses a preceding source picture during a 116.7 ms hold. For irregular, unknown and low cadence input, eligible pauses in `src/video_export.*` now keep up to 250 ms of additional source history inside the trim. Movie sampling, the first available picture and the delayed-start phase guard are unchanged.
- Repeated the [19-project comparison](docs/PAUSED_SEEK.md#sparse-holds-at-010) against the immediately preceding build. The two worst errors dropped from 6.758 and 6.756 to 1.119 and 1.110 on a 255-point RGB scale. A near-end probe also improved. All three match a full raw YUV reference. All 221 drafts, 218 remaining previews and 3,757 movie pictures per build matched byte-for-byte. Median settle time on 130 later samples rose from 283.92 to 290.13 ms during a shared-machine run.
- `tests/paused_flow_benchmark.py` now rejects sparse 0.10× movie comparison errors of 2 or higher. All 16 focused editor regressions passed in native and portable builds in 56.75 and 55.92 seconds. The field test cannot guarantee coverage of long, incorrectly tagged holds. The next step is testing a wider range of low-cadence sources and animated scaling.

## Reusable finishing presets · development build

- **File → Editing templates → Finishing presets** and command search open a [section-based workflow](docs/FINISHING_PRESETS.md) for grade, track mix and Quality Lab delivery. `src/finishing_*` limits changes to the selected sections. The project stores validated delivery values, while clip grades and track faders continue to use their existing storage. `quality_finishing.cpp` defers history changes during jobs and protects manual changes. Named presets stay outside Undo.
- DevCore QA 129 with granite4.1:8b suggested capture, reopen and undo scenarios. Rejected retaining the applied settings on undo. The real dialog test now checks both scopes, nested save, import validation, 16 KB size cap, command search, unlink, manual changes, reopening without the library entry, and undo during export. A failure comparing private fallback state instead of visible fields was corrected. A 200% screenshot exposed horizontal overflow, fixed by allowing a narrower picker. The label and scroll assertions passed at 100, 125, 150 and 200%.
- Both builds passed 18/18 focused editor tests in 60.01 and 58.98 s respectively. The new [reproduction steps](docs/FINISHING_PRESETS.md#verify-the-edit) check real marked-range H.264 NVENC output with a second FFmpeg decoder. Each build gave 60 ungraded pictures, then 105 selected and 45 unchanged pictures at the requested higher cadence. The 48 amplitude ratios ranged from 0.24886 to 0.25266. The external timeline check initially assumed the 24 fps canvas rate. With the requested 60 fps delivery specified, all five regional and audio conditions passed. Reviewed the title, neutral grade and untouched red clip manually because there was no approved reference.
- Continue with full integrated and release verification. Optional restoration models, independent monitor appearance and every possible provider or codec were outside these small SDR tests.

### Finishing monitor and CPU verification

- `tests/finishing_test.inc` now checks the displayed color and final settled event at the unchanged playhead after Apply, Undo and Redo. The new checks passed native and portable builds, plus isolated CPU-only runs with verified OpenH264 and x264 outputs. [Timing and setup](docs/FINISHING_PRESETS.md#paused-color-and-encoder-fallback) distinguish the early response and the final color. The cost of handing an animated zoom to the separate compositor led to the following change.

### Paused colour on animated clips

- `src/paused_timeline.cpp`, `frame_reader.*`, `static_zoom.h`, `paused_spatial.h` and the paused graph in `video_export.cpp` now process simple opaque scale and pan keys locally. Untagged SDR stays untagged. Preserved early drafts, playback, existing direct crops and independent delivery. The first attempt differed from an unsplit animation at frame 15 after a legacy cut at 208 ms. Possible shared clocks now return to the full compositor. The new regression passes both tagged and untagged media.
- [Twelve reopened edits](docs/PAUSED_SEEK.md#paused-colour-on-animated-clips) against `162f37e` matched all 624 PNGs and 1,500 decoded movie pictures. On 104 eligible positions, median settled time fell from 162.98 to 44.11 ms. Regrading at the parked playhead took 17.78 ms instead of 69.10 ms. Missing and incompatible optional libraries preserved pixels. Two further trimmed clips matched source markers across 413 and 827 decoded frames. The eight finishing-preset monitor captures matched the earlier version, with the moving zoom settling in 15–36 ms.
- DevCore review guidance 57–59 led to independent frame and colour checks. The export checker initially assumed the first event marked the start. Specifying the real zero start preserved five black lead-in frames, passed the 13 sampled comparisons and rejected a same-length wrong cut. The tagged example’s ordinary export left primaries and transfer unspecified on both builds. The separate Quality Lab sample passed all seven SDR signal checks, 210 decoded frames and 48 audio ratios. No external model or new media dependency was required.
- Both Windows Release configurations passed all 34 focused editor tests, native in 106.13 s and portable in 99.10 s. Next verify the integrated branch and profile stacked layers. Animated transparency, denser curves, speed changes and mixed metadata remain on the normal renderer.

### SDR colour in the standard movie and playback cache

- `src/video_export.*` now retains full or limited BT.709 signalling when all video sources in the exported range explicitly agree. Unknown, conflicting and unsupported controls keep their earlier policy. The Studio HQ and tone-mapping graph now also supplies MP4 primaries and transfer.
- `tests/hdr_delivery_test.cpp` and `tests/finishing_render_benchmark.py` check the literal MP4 box separately from the H.264 stream. The previous stream probe could succeed with only a correct VUI. Added partial, mixed and selected coverage, cache renders, and 26-cut checks that actually invoke both assembly paths.
- [Decoded Windows comparisons](docs/COLOR_DELIVERY_CHECKS.md#native-delivery-and-playback-cache) against `1b4a672` matched every visible YUV byte in 1,740 pictures. Limited-range Windows RGB32 worst error went from 30/255 to 1 on OpenH264 and NVENC and 3 on Media Foundation. The local colour checker rejected the old 60 fps control over transfer and primaries. The revised output passed. Five reopened projects matched 260 captured images and 505 decoded movie frames. Quality Lab repeated 210 pictures and 48 audio windows on native, portable, CPU OpenH264 and optional x264 deliveries.
- Both builds passed the 34 focused editor tests. Next isolate Qt software readback on the same charts. The original full-range input still disagrees with Windows RGB32, so preserve full levels and inspect that decoder separately. No external decoder, model or asset was added.

## Quality Lab frame identity · development build

- The old path converted the edited master's rational timestamps to microseconds before frame duplication. At 24 to 60 fps this moved 12 of 180 source changes one output frame early. A new source marker assertion failed on frame 12, where 65 replaced 64. The native delivery path now keeps the original time base for verified whole, constant integer-rate timeline masters. Other input, trim, model and sequence paths retain their existing guards.
- All ten native and ten portable CTests passed, including the formerly failing marker. A second decoder inspected every output in [the six-file fixture](docs/QUALITY_TEST_RENDER.md#checking-delivery-cadence). Both builds passed all 606 pictures and the 50 ms audio windows, with worst short-vs-full frame mean absolute RGB error of 0.1223 on a 255 scale. All 40 Quality Lab guards passed on FFmpeg 8.1 and 7.1, including nonintegral rates and a sparse variable-rate source.

## Sequence markers and reversible highlight cuts

Added the M, I, O, Ctrl+M, Shift+M, Ctrl+Left/Right and Ctrl+Shift+H commands, a ruler menu and a marker list. Markers are a bounded optional field in schema 4. Playback continues while flagging a frame. Use the list to check the cut duration and adjust handles, then create a single undoable edit. The edit preserves detached links within each section. It rejects an unsafe global scene, an unrepresentable cut, an empty selection and an unsavable project. The marker dialog retains its draft if assembly fails.

The Windows timeline-highlights test placed M on a playing 60 fps fixture without interrupting transport. It exercised an end-exclusive range, mouse snapping, styled text, marker persistence, oversized fan-out, canceled edits, failed builds, undo and redo. Frame-precision exported two disjoint passages from the reopened project. All 101 expected pictures were retained at 24, 30, 60 and 120 fps combined, with maximum mean gray error 0.75 out of 255. Inspected a 120 fps montage and corrected overlapping controls in the compact marker window. See [precision editing](docs/PRECISION_EDITING.md).

Next integrate the paired preview, hardware color, trim and test-render changes. Check the hosted bundle with pinned notices. Keep active exports and user projects separate from test media.

## Release notice staging

A hosted Windows run exhausted all four retries on an upstream 503 while retrieving notices after building the application. The release workflow now uses the existing LicenseSourcePath option to stage exact copies of its three pinned texts from licenses. Their SHA-256 checks still run. Git preserves the original bytes on Windows. The offline test rejects network access and checks that all three files arrive. Builds without the local copies retain the existing checked download and retry behavior. No executable or user content is part of this change.

## Combined Windows editor checks

Integrated stereo gain automation, the draft mixer, project conflict handling, paused first-frame delivery, cropped speed curves, independent transition backgrounds and absolute range endpoints. The [regression checklist](docs/EDITOR_AUDIT.md) records 30 distinct issues through E31, excluding the interpolation discovery improvement. Keep the real user-facing checks separate from new feature development and test-fixture fixes.

Local Windows Release at d99110a passed 60 non-GL checks on the offscreen platform and 8 additional tests using native graphics including the GPU shader, crop and RIFE cases. A portable build before the transition pass passed 21 focused checks. The mixer integration then passed eight native-build checks including transition-editor, project-safety and audio-automation. In that build the temporary draft and movie PCM matched byte-for-byte while the earlier saved mix differed. Three velocity profiles yielded 72 measured stereo gain edges. The maximum edge error was 0.125 ms. These are isolated, machine-specific results.

Next implement named timeline markers, highlight assembly, trim to playhead, reusable finishing settings and automatic representative samples. Check paired action direction against edited poses, then repeat the full suite and hosted installer checks before shipping.

## Quality Lab short test render · development build

- **Test render…** uses a three- to five-second interval of the selected timeline scope, or its entire length if shorter. The [weighted suggestion](docs/QUALITY_TEST_RENDER.md) reads the edit and prioritizes demanding events. Manual start, playhead and scope start are available. `src/quality_test_range.*`, `src/quality_test_render.cpp`, `src/quality_lab.*`, `src/main.cpp` and the worker reuse the existing master, settings, cancellation and final delivery checks. No launch, installation or project format change.
- Local DevCore QA 128 recommended testing a damaged intermediate and a late dissolve. The test uses absolute grid endpoints after rejecting inaccurate count suggestions. `quality-test-render` passed both cancellation stages, an occupied target, malformed master, retry, two nine-frame VFR marks, a 96-frame recommendation, 180 frames after converting 3 s to 60 fps, and a complete 240-frame render afterwards. The independent review sampled 24 pictures, passed three regional and two audio assertions and flagged the lack of an approved reference. Checked the visible title and dissolve manually.
- The ten-test group passed on native and portable builds in 39.21 and 39.50 s. All 38 Python Quality Lab guards passed. The dialog and complete export were captured at 100, 125, 150 and 200% scale. Separate frame-identity checks found 12 existing early source changes at ties in the 24 to 60 fps Native / Duplicate output. The next checkpoint targets this in the time-base adapter, retaining fractional trim and variable-rate behavior.

## Single-picture optical flow · development build

- `src/video_export.cpp` now skips unused output cadence on eligible paused pictures while keeping all source inputs and guarding the first retained frame after a slow trim. An initial attempt changed pixels in 16 of 54 focused probes. Preserving the first full-rate phase fixed all 54. Early pictures and temporal shutters keep the full cadence.
- [Paired benchmark](docs/PAUSED_SEEK.md#single-picture-optical-flow) using `tests/cold_seek_test.cpp` and `tests/paused_flow_benchmark.py` matched all 442 captured pictures and 3,757 decoded export frames between builds. The 640 × 360 half-speed sample settled in 361 ms compared with 1294 ms. At 192 × 108 the median across 130 target seeks went from 436 to 324 ms. Both builds show the same existing preview disagreement on a long VFR hold at 0.10×. Keep it in the comparison when testing an expanded history.
- Native and portable Windows Release each passed the 16-test editor group in 61.10 and 64.62 s. The 480-frame zoom export comparison and the missing and incompatible filter library fallback tests also passed. No dependency or project-format change.

## Windows playback checks on software decoding

The 88d6571 Windows job reported preview-safety with no Qt diagnostic. Reproduced locally 11/11 times using software decoding. The synthetic HD marker used SD values without signaling its matrix. The white marker and fine stripes passed but green after resume was 215/255. Convert generated fixture values to BT.709 and tag the AVC bitstream. Keep all original contrast, hue and position checks. Native and software playback now both read green at 253/255 and pass the seven zoom stages. CMake runs a separate software test and captures Qt diagnostics on failure. This fixture change does not alter the color interpretation of existing user files. Next check the hosted Windows job and the integrated editor.

## Frame-accurate edits and shorter cuts

The timeline, edit commands, Director and exporter now use the same project frame grid. Repeated Alt nudges and numeric Ripple, Slide and Slip offsets follow the actual edit position. Edge drags respect speed and remaining source handles. Split validation checks both rendered halves and the retained linked group.

The first Windows run reproduced 18 failures, then a separate dialog check reproduced drift in three commands. Both tests now pass. A 29-test focused pass preceded the final dialog fix. The updated timeline-integrity and frame-precision checks passed after it. See [editor audit](docs/EDITOR_AUDIT.md) for fixture details and [precision editing](docs/PRECISION_EDITING.md) for limits. The previous development build failed preview-safety on a hosted runner. Reproduce and resolve its software-decoder discrepancy, then retest integrated preview, audio, save and export work before release.

## Timeline pictures and decoder isolation

TimelineView and the new TimelineFilmstrip use a visible-cell queue and a two-thread background FrameReader. The first visible cell is returned separately, followed by batches of up to six. Up to 240 visible requests share a 384-picture cache of images bounded to 128 × 72. File replacement, changing the view and switching modes cancel obsolete work. The main window unregisters its global key handler before child teardown. See [visual editing](docs/VISUAL_EDITING.md).

On a local 147.816 s, 1440p120 AVC capture at fit zoom, the initial exact-centered prototype took 4,836 ms for one tile and 9,827 ms for the row. The coarse-grid path measured 257–281 ms first and 712–779 ms for all 13. Each tile matched its expected interval in an independent FFmpeg comparison. Twelve short cuts measured 4,504 ms before grouping lookups and 343–394 ms after. A detached waveform initially went missing in the grouped path. The regression now inspects the sound lane after the pictures appear.

Windows Release native and portable filmstrip and workspace checks passed. Six focused tests at each of 100, 125, 150 and 200 percent scaling passed on the native build. The optional real-footage test accepts CAZY_TEST_FILMSTRIP_SOURCE, CAZY_TEST_FILMSTRIP_MS and a local CAZY_TEST_SCREENSHOTS folder. Keep private media and screenshots outside the repository. Next verify the export, project recovery and timing paths in the combined editor before delivery.

## Editing audit · safer linked editing and group cuts

An isolated run on 97839c5 reproduced six timeline failures. Restoring sound now checks the exact source and matching sections. The editor asks before discarding independent audio timing or changing track processing. Group moves keep track types and undo history stores the old playhead. Explicit split respects selection, keeps the active right-hand pieces and uses a single pass over the sequence. Ctrl+Alt+K splits all tracks under the playhead unless already assigned. See [editor audit](docs/EDITOR_AUDIT.md).

Changed main, edit_commands, tests/timeline_integrity.inc, tests/creative_render_test and CMake. A 21-test focus suite passed including the real Creative renderer. A paired 1,000-event split check over seven runs reduced the median command time from 81.70 to 1.46 ms. The local QA worker recommended trim and reopening cases. Its text was generic and did not demonstrate a defect. We reproduced the issues separately in real editor commands on Windows. Next verify imported media lifecycle, full speed controls, the render engine and visual navigation.

## Editing audit · split title timing

The native Windows starting revision ran all 63 checks across the offscreen and native graphics runs. The new title-editor check then caught a reveal reset and a faster left half. Stored the original reveal duration and grid offset across trims and multiple cuts. Added an explicit restart control in Title generator and tests for reopening, invalid data, four sampling rates and decoded MP4 comparisons. [Editor audit](docs/EDITOR_AUDIT.md) records the measurements. Changes span edit_clip, edit_commands, edit_project, creative_tools, catalog_grid, title_editor, paused_timeline, video_export and tests/title_editor_test. Next assess linked audio merges, large timeline editing, recovery and the mixed action benchmark. Development only.

## First picture of a clipped speed curve · development build

- Reproduced a failed FFmpeg trim at exactly 211 ms on a speed ramp. The inverse time map left a tiny negative offset, printed as `-2.84217094304e-17` and rejected by the duration parser. `src/video_export.cpp` now expands exponent-form trim and input seek durations to decimal seconds. The curve, frame rounding rules and ordinary decimal durations are unchanged.
- The [origin regression](docs/PAUSED_SEEK.md#clipped-speed-curves) now checks a decoded source marker with interpolation both on and off. The same build also opened, sought and exported 17 generated projects across four output rates with the new `flow` measurement mode. The paired image comparison is a separate check.
- Native and portable Windows Release passed paused-frame, retime-editing, velocity-seek, trim-phase and split-clock. The optional velocity-audio test skipped without a managed Rubber Band folder, then passed on both builds with an isolated local installation. No external downloads, settings or user projects changed.

## Indexed scrubbing and first filter startup · development build

- A newly copied Windows runtime showed a roughly 313 ms pause on the first 169% adjustment even with the source open. `src/paused_timeline.*` now sends a draft before creating the first local graph. A new cold copy gave a 5.9 ms draft and a 311.9 ms final. The first unfiltered open of that copy still took 1.05 s. Later comparisons can use already initialized filters directly.
- A single indexed click now begins original refinement after 12 ms. Superseded indexed scrubs retain 65 ms of coalescing. The local grade no longer inserts an unnecessary second draft. [Benchmark and results](docs/PAUSED_SEEK.md#first-filter-and-indexed-scrubbing) cover 13 jumps and eight interrupts on actual 1440p120 gameplay, plus ID checks on 35 synthetic captures and all 840 exported frames. All original and delivered comparisons stayed local.
- Added `tests/indexed_seek_benchmark.py` and extended `tests/cold_seek_test.cpp`, `tests/interactive_frames_test.cpp` and `tests/paused_edits_benchmark.py`. The 16-test group passed in both Windows Release configurations, native 60.97 s and portable 61.60 s. Paired zoom exports and optional-library failure checks also passed. Next profile first-use optical flow on a single paused picture without changing delivery clocks or predictor inputs.

## Detailed pan and colour at a parked frame · development build

- Extended `src/static_zoom.h` and `src/video_export.cpp` to preserve sample detail through eligible crops, position changes and grades. `src/live_timeline.cpp` samples fully covered pans at the chosen preview resolution. The offset test caught translation being applied twice in a development revision. The direct crop now includes the translation only once.
- `src/paused_spatial.h`, `src/frame_reader.cpp`, `src/paused_timeline.*` and `cmake/FrameReader.cmake` share the existing filter builders with a one-frame software graph using the bundled SDK. The worker can deliver an exact parked edit first. Source validation, cancellation, limited graph threads and file rendering on failure are retained. A recording with no MP4 pixel-aspect box initially missed the local path. Accepting explicit square pixels in both the bitstream and decoded frame made all 26 sampled grade and scale changes eligible without changing any of the 39 comparison images.
- [Measurements and commands](docs/PAUSED_SEEK.md#pan-crop-and-colour-controls) cover the previous build at `811167f`, 150 paired chart pictures, independent MP4 decoding, a reopened three-clip timeline, 13 jumps across a 147.8 s 1440p120 recording, live offscreen playback and the separate renderer with absent and incompatible filter libraries. Inspected saved-project cut boundaries, the shifted live marker and the stripe detail. Tests use `tests/cold_seek_test.cpp`, `tests/paused_edits_benchmark.py`, `tests/interactive_frames_test.cpp` and `tests/preview_safety_test.cpp`.
- The 16-test Windows Release group passed on both the native build (61.07 s) and the portable build with the optional reader disabled (62.78 s). Raw cold seeks can still spend hundreds of milliseconds decoding a long GOP. Next compare the optional temporary seek index with unindexed first and settled captures on the same recording. Profile first-use interpolation separately. No installation, updater or project-format changes.

## Import dialog teardown · development build

- Traced an intermittent access violation to the file picker event filter. It asked the list for its viewport even after the list had been deleted. An instrumented copy of the previous implementation observed 32 late destruction events in four runs. The new close-order check failed on that copy, including a run without screenshots.
- `src/media_picker.cpp` now limits the shared controller and its event filters, timers and context-menu callbacks to the active dialog. `tests/media_picker_test.cpp` confirms the controller is gone before either view is destroyed on both Open and Cancel. It still checks real thumbnail colours, context menus, selection and persistent view choices.
- With the offscreen Qt platform, a local font folder and `CAZY_TEST_SCREENSHOTS` set to an existing writable directory, `ctest --test-dir $build -R '^import-thumbnails$' --repeat until-fail:80 --output-on-failure` passed 80 native runs. The portable build passed 25. Both passed four more runs at each of 100%, 150% and 200% scale. Inspected the selected video and image tiles. The combined 16-test group also passed with screenshot capture enabled in both builds, taking 42.24 s and 42.02 s respectively. No installer or updater change is included.

## Fit zoom detail and paused comparisons · development build

- Reproduced lost texture in the actual paused viewer, live sampler and MP4 renderer. `src/static_zoom.h` shares the even-size geometry. The reader, paused timeline, live timeline and export graph now retain the available detail on eligible static zooms. An initial version triggered unnecessary refinement on same-size footage and lost a return seek. Limiting that pass to larger display samples restored the existing responsive-editing test.
- A/B comparisons now retain two recent edits under one existing cache budget. Tests cover 60/120 fps, Maximum at the same size, toggling interpolation, same-path replacement, explicit clear, opacity, fade, shifted framing, rotated metadata, non-square pixels and P3 rejection. The chart checks the actual stream tags because container and bitstream declarations can differ.
- See [the paired benchmark](docs/PAUSED_SEEK.md#static-zoom-and-repeated-edits) and `tests/paused_edits_benchmark.py`. A 1440p24 source yielded 480 independently decoded frames per build. Both one-to-one paused views matched source pixels exactly. The independent crop audit passed 13 samples and rejected the previous build. Reviewed comparison strips and the white-to-green live playback sequence. A first optical-flow request and fractional zoom refinement can still be slow.
- The previous checkpoint also passed all 15 focused portable tests in 34.05 s. At this checkpoint 16 focused tests including responsive editing passed in 41.05 s native and 41.59 s portable. Separate screenshot stress testing found intermittent crashes during the import-thumbnail exercise, twice in 28 runs of the native build with a reused capture directory. Next isolate that dialog failure before release. No installer or updater action is part of this checkpoint.

## Paused effects and long-GOP seeks · development build

- Benchmarked the unmodified production source at `0019ce0` and the local editor branch using the same test-only harness. The long pause was a second independent source decode for the effects graph. `src/frame_reader.*` now skips eligible early non-reference AVC packets conservatively. `src/paused_timeline.*` and `src/video_export.*` pass bounded, unscaled source planes to a matching paused filter graph. Timeline serialization, delivery encoders, playback and the temporary NVIDIA cache remain unchanged.
- A first optimization made a jump directly to a keyframe wait for the preceding group when blur was enabled. At 8,325 ms on the numbered 1440p120 clip that first picture took 139 ms. Reading the new group first and collecting shutter history in a cancellable pass took 16 ms. Both the shutter and the subsequent brightness edit still matched the independent renderer.
- Local DevCore reviewers `granite4.1:8b` (116 s) and `qwen3.5:9b` (107 s) suggested timing the first useful image, checking presentation order, rotating a non-keyframe and replacing a file at the same path. The verification uses visible source IDs and corner strips. A fixed latency threshold or a timestamp alone would miss stale pictures. The Athena export check accepted 13 graded samples and rejected an otherwise valid unedited control. Reviewed the first, middle and last comparison strips.
- The 15 focused native Windows tests passed in 37.26 s. `tests/interactive_frames_test.cpp` now checks an audio-first BT.709 stream, 60/120 switching, crop, blurred canvas, repeated shutter edits, cancellation, late results and replacement. The CMake test target also accepts `--measure-seeks`. See the [paired timing and decoded output checks](docs/PAUSED_SEEK.md), the [viewer guide](docs/VISUAL_EDITING.md) and the updated catalogs.
- This checkpoint is local. Rerun the portable build, the combined suite, CI and installation checks before delivery. Follow up on static zoom detail, resolution switching, optical flow and the full action-edit benchmark. Indexing and unaccelerated seeks can still take time.

## Two-actor contact solver · development

- Added [video-only timing suggestions](docs/COMBAT_RHYTHM.md) for local reference intervals. Original lossless fixtures detected both movement peaks and the cut at 24, 30 and 60 fps while excluding the flash, blackout and dissolve. A keyframe seek lost up to 13 frames in an early test, fixed by applying the duration limit to the output. A half-tick correction on millisecond clocks eliminated false cadence repeats. These marks are editorial suggestions and require visual review.
- A reachable custom mark can still miss the opponent. The hit report now flags gaps over 45 mm to approximate body surfaces. In 144 target edits it found 32 off-body marks. A two-angle render confirmed a hook reaching the requested point within 5 mm while missing the body by about 280 mm. The warning leaves existing animation untouched.
- Added [lateral evasion](docs/COMBAT_SOLVER.md#lateral-evasion) for both fighters, with foot plant times and a clearance check across the strike. A fixed two-angle render verified weight transfers and counter contacts. In a compact opening kick the support fix cut peak ankle speed from 39.83 to 7.44 m/s. Of 120 deliberately dense hand, kick and sword edits, 28 still triggered speed warnings and four needed blade review. All three original samples remained byte-identical.
- The [rush plan and aerial kick](docs/COMBAT_SOLVER.md#running-jump-and-aerial-strike) add a projected mass trajectory, ground-to-air transitions and explicit launch and landing markers. In 80 dense edits the support fix reduced unintended gaps from 13 to zero. Three combinations retain speed warnings. Checked the original cast at contact from three angles and decoded the full 90-frame side view. The earlier hand and sword sample outputs are unchanged.
- Added the editable [paired combat solver](docs/COMBAT_SOLVER.md) and headless regressions. A stationary Blender check caught the boot stopping 33.19 mm from the guard even with exact landmark agreement. Calibrating the contact proxies reduced the opening to 0.33 mm. Blade centerlines still overlap at a bind.
- All 180 individual exchanges and both plans at 24/30/60 fps passed. Of 100 deliberately dense test sequences, 78 triggered speed or grip warnings. Review those marks visually. Integration, installation and release testing remain separate.

## Studio HQ color delivery · development

- Fixed missing BT.709 primaries and transfer in NVENC H.264 and missing color information in the Media Foundation fallback. In `src/video_export.cpp`, Studio HQ and HDR-to-SDR delivery request limited-range BT.709 and write the same signal into the H.264 sequence header. Native SDR keeps its existing matrix and range policy.
- `hdr-delivery` reproduced missing NVENC metadata before the change and passed with MP4, raw H.264 and decoded patch checks afterward. Windows Media Foundation RGB32 on the limited BT.709 source improved from 5.51 to 0.31 mean absolute channel error at the chart centers. See [decoder comparisons and limitations](docs/COLOR_DELIVERY_CHECKS.md). Package testing remains on the integration branch.

## Transition backgrounds and timeline endpoints · development

- Reproduced stale sidebars, a returning outgoing picture after a black dip, a cut sampled one frame late and a marked export leaking the next shot. `src/video_export.*` now separates the two transition inputs, retains later layers, validates camera effects and resolves marked endpoints on the frame grid. Studio and the two-shot preview opt into the same interval helper. Playback chunk duration and paused requests retain their separate semantics.
- Decoded synthetic clips in the editor regression and an independent harness. Verified straight alpha, moving lower layers, split shots, effect order, nonchronological insertion and hidden native OpenGL rendering. See [transition checks and limits](docs/TRANSITION_CHECKS.md). Combined package and update verification remain on the release branch.

## Project save and recovery conflicts · development

- Verified external edits, autosave ownership, undo, modal dialog races and media relinking with isolated Studio processes. `src/project_files.h` compares the exact project bytes before publication. `src/main.cpp` preserves unsaved edits on conflicts, rechecks delayed opens and distinguishes offline originals from managed copies. `src/edit_project.*` rejects malformed settings while preserving omitted defaults.
- Fourteen focused native tests passed. Offscreen checks covered Unicode Save As, locked files, equivalent recovery metadata, corrupt input and recovery after abrupt process exit. See [project checks, timings and limitations](docs/PROJECT_SAFETY.md). The release branch still requires integration and package testing.

## Quality Lab timing and recovery · development

- Reviewed the export workflow with Athena and reproduced the native and alternate Quality Lab paths on generated clips. The worker now respects measured VFR holds, one-picture cuts, half-tick rounding and audio tails. The alternate window uses a project snapshot, staged delivery and the available local analysis environment.
- A cancellation preserved the previous file. Locking the target and blocking its folder during encoding yielded two independently decoded recovery copies. Twelve audio trims matched pulse markers within one 48 kHz sample. The 12-case native sweep and five small RIFE Vulkan checks passed. See [Quality Lab checks and limits](docs/QUALITY_LAB_RELIABILITY.md).
- Local Release build and both Qt Quality Lab tests passed. The Python guard suite passed 38 cases. Integration, full-package regression and update verification remain with the release branch. The pinned Studio source was preserved.

## Visual editing and defaults · 0.8.1 delivered

- Merged [PR 31](https://github.com/cazymf/Cazy-AI/pull/31) at `ed29fd6` after the [development](https://github.com/cazymf/Cazy-AI/actions/runs/51791380428) and [pull request](https://github.com/cazymf/Cazy-AI/actions/runs/51791388281) Windows checks passed. The release tree matched `09e0eb5`. The [stable run](https://github.com/cazymf/Cazy-AI/actions/runs/51792717855) built, installed, tested and published [v0.8.1](https://github.com/cazymf/Cazy-AI/releases/tag/v0.8.1). Each hosted run passed 55 of the 63 project tests and skipped eight optional checks. All 63 ran and passed on native Windows in 192.02 s. A build without the optional fast reader passed 13 focused checks.
- Verified the release tag, public latest manifest, file sizes, GitHub digests and checksum. Installer size 33,693,778 bytes, SHA-256 `8643669c7fead77a553eaf30d143e4bdbdc7eb9ed7f8b11582932d7963b8652e`. Compiled 0.8.0 updater code downloaded and verified the same installer on both stable and experimental channels. The 0.8.1 updater found no newer release on either channel.
- Verified a complete 79-file rollback copy and the previous published setup before upgrading in place. The installer returned zero. Checked the installed version, desktop shortcut, 11 unchanged media-tool files and existing preview and update preferences. All 26 installed-app checks passed on an isolated Windows desktop. Paused 169% and 100% inspector screenshots and both settings dialogs matched the test build. The clean 45-frame and graded 90-frame H.264/AAC exports decoded completely and matched the test build byte for byte.
- The installed direct path delivered its first picture at 247 ms and a paused seek at 185 ms. Across a separate 62 s layered 360p test, first video and audio arrived at 602 and 599 ms with maximum gaps of 53 and 61 ms and a 191 ms paused seek. These are fixture measurements.
- On the final numbered 1080p60 test, median time to the first new picture changed from 97 to 34.5 ms for plain footage, 82 to 22 ms after trimming, 854 to 23.5 ms for a scaled clip with a title and 948 to 22 ms with Monochrome added. Timing uses six new positions per edit with a two-frame tolerance after opening. It excludes startup and final effects processing. The requested parked picture matched exactly on 60/60 stops versus 44/60 previously. The separate sharpen test matched 15/15.
- On the cached 1440p120 recording, a 180-position slider test at 16 ms intervals delivered 148 distinct positions at 360p and 141 at 720p. The longest gaps were 34 and 113 ms respectively. All ten releases at 4–60 ms input intervals settled correctly. Original media can take longer to refine and first-time seeks can still be slow. Measure those separately in the next [benchmark](ROADMAP.md). No private media, preferences or machine paths are included here.

## Sustained scrubbing · 0.8.1

- Both Windows jobs passed for 1e8cf43. Before merging, a longer stress test exposed an additional freeze. With 180 requests spaced 16 ms apart the previous path showed only 3 first pictures at 360p and 2 at 720p. It kept interrupting and reopening the decoder. Gaps reached 2,862 and 2,879 ms. DevCore QA worker 120 suggested long pointer drags and final seek checks. Replaced its ungrounded 2 ms deadline and exact decoder-close count with actual presentation times, frame identity and mouse release behavior.
- Changed the viewer slider and reconnected the playhead handle in `src/main.cpp` and `src/timeline_view.*`. Range editing retains its existing handles. Dragging now keeps one in-flight read and a single replaceable position. Clicks, release and playback supersede queued moves. In `src/paused_timeline.*` a short indexed read can finish for up to 40 ms before an interrupt closes the stream. Superseded results are still discarded. The regression in `tests/responsive_editing.inc` exercises the actual slider before any worker can finish and checks release, a newer click and project history.
- Tested the viewer slider on a 90.96 s, 1440p120 recording with the temporary index ready. With 16 ms input, picture gaps peaked at 38 ms at 360p and 36 ms at 720p. All 14 stops across 1,720 moves (4–100 ms apart) were correct, with no out-of-order pictures. These measurements count delivered monitor samples, not physical display refresh. Kept the eight-frame GOP and existing decoder settings. Four-frame GOPs with four decoder threads saved only a few milliseconds and grew the same file from 406 MB to 584 MB. The temporary index took about 32 s to prepare. Without it, distant jumps on this file sometimes took over half a second even at 360p.
- Five focused native checks passed on the selected implementation. Rerun the full Windows suite, both GitHub checks and the installed application. See [how to scrub and select a range](docs/VISUAL_EDITING.md). Keep any media from these checks local.

## Keep the playback clock running · 0.8.1

- The previous candidate passed 63/63 local Windows tests in 199.91 s. A further mid-playback test on a 1440p120 recording exposed repeated pauses when switching the viewer selector while playing. The direct and multi-track paths now change the displayed sample size in place. Proxy-source changes, rate changes and rendered segments still use their normal refresh paths.
- Tested paths with Windows backslashes as well as those supplied by the import dialog. The first implementation missed the direct video when Qt returned a local URL with forward slashes. Normalizing the source key fixed it. Tracing five consecutive 360p/720p changes showed new dimensions in 7–8 ms on each call with no player stop or pause after startup. Added editor checks for the held sample, state changes and multi-track decoder identity in `tests/responsive_editing.inc`.
- Reopened numbered projects, rendered two 1080p60 masters with titles and with titles plus Monochrome, and independently decoded all 1,200 exported frame IDs. Both files matched 0.8.0 byte for byte. All 30 corresponding parked pictures matched the exported frame IDs. On the four-case seek benchmark the new run landed exactly on 60/60 requests, previously 44/60. Under sustained uncached scrubbing some requests can be superseded before decoding completes. Only the newest position is retained.
- Changed `main.cpp`, `live_timeline.*` and `preview_monitor.cpp`. Focused editor, preview-safety, migration and proxy tests passed. Next rerun the full native suite and require both Windows jobs on the final commit before merging [PR 31](https://github.com/cazymf/Cazy-AI/pull/31). The existing installation and rollback installer were independently checked. Verify the stable updater and the installed application after publication.

## Visual editing · 0.8.1 release candidate

- The [first Windows build](https://github.com/cazymf/Cazy-AI/actions/runs/51785189375) passed. Further tests found that Qt's fixed item cache could squeeze multi-layer playback into the upper left at reduced quality. Replaced it with capped video sampling at unchanged canvas geometry in `live_timeline.cpp`. Inspected actual Windows GL frames at both limits. The same 62 s edit that previously stalled for 502 ms passed with a 90 ms maximum picture gap at 360p, three distinct full-area samples and a 212 ms return to a mirrored original. Video and audio started 18 ms apart. These figures measure the developer fixture, not an audio synchrony guarantee.
- Fixed VFR holds with reordered packets, orientation flags, reduced crop detail, unsupported wide-gamut sources and temporary cache lifetime in the reader, paused compositor, cache and export sampling. New interactive-frame tests caught all four initial image and lifetime failures on 182ca3b. Rechecked the fallback without optional DLLs. The editor-level test now covers the quality selector, rapid final seek, edits while paused, both zoom readouts, section and clip resets, undo, redo, app-wide and selective preference reset, cancellation, draft preservation and full-area live samples. Passed on the Windows graphics backend and eight consecutive offscreen runs.
- On a 1440p120 capture with GOPs up to 250 frames, the fresh test executable took 1.15 s to show the first Maximum picture including loading libraries. Building the optional seek cache took 36.2 s during other tests. Across 12 new 360p positions the first picture median was 14 ms (previously 104.5 ms without the cache), with a 201 ms median for the original to replace it. All 11 jumps 38 ms apart displayed a picture in 10–19 ms. The twelve forward steps took 2–5 ms. The cache is never used as final output.
- Updated release notes, [editing guide](docs/VISUAL_EDITING.md), pinned dependency documentation and Windows test wiring. The full 63-case native run is in progress. Next verify the release candidate in CI, compare the stable bundle and updater digest, back up the previous installation and smoke-test the installed update. Do not publish test footage or machine-specific logs.

## Visual import and paused editing · 0.8.1 in development

- Reproduced the generic icon list in the import chooser. Large post-import cards did not affect the file dialog. The shared picker now decorates visible files before import. Checked MP4, MOV, MKV, AVI, stills, multi-select, failed files, navigation and the right-click Details switch. Two poster jobs at a time and a bounded cache keep large folders responsive. Private checks at 100–200% display scaling passed.
- Found an independent paused override that left the toolbar showing a playback-only setting. Rapid seeks also restarted an audio/video segment job, and valid inspector drafts only reached the monitor after commit. The preview monitor, sequence, live and paused paths now share a resolution policy. The toolbar sets both qualities. Paused sampling uses project time by default, draws the active layers immediately and refines expensive effects with a silent one-frame request. Fast local decoding uses the same FFmpeg release as the installed media tools. The optional reader and short-GOP cache do not participate in export.
- A fixed numbered 1080p60 source with 12 rapid seeks, individual frame steps and revisits caught both delays and incorrect frame holds. Six new jumps per case on the initial build gave median first correct pictures of 32.5 ms plain, 26 ms trimmed, 22 ms with a title and 22.5 ms with a title and monochrome. The 0.8.0 medians were 97, 82, 854 and 948 ms. The new run matched 60/60 parked frames vs 44/60 previously. These figures exclude project startup and time to complete full effect refinement. A 1440p120 clip with 250-frame GOPs still took up to 426 ms on a first jump. Compare the accelerated and original pictures separately and check half-frame edges on the full renderer.
- Reset now differs from Revert. Clip changes are drafts until applied. Added individual sections, a clip-wide action, grouped app preferences and local dialog resets. Keep folders, trims, linked timing, stored presets, history and authored content out of preference resets. Standalone QA covered 23 inspector preview events, linked retiming from either track, fractional field values, short dense keys, and actual outgoing studio settings. DevCore local QA and review workers 118 and 119 suggested navigation, failure and rapid-switch checks. Verified behavior using real dialog pixels and source frame IDs in addition to their proposed scenarios.
- Work on the isolated development checkout covers the editor shell, clip inspector, picker, FFmpeg reader, transport and settings dialogs, with tests under `tests/`. The initial Windows suite passed 52 cases offscreen, skipped seven and hit a font-sensitive reference check. Those eight cases passed in 73.12 s with the native Windows platform and installed optional runtimes. Next run the complete native suite on the combined code, compare paused and exported pictures, and verify the updater and installed release. Keep test recordings and local configurations outside Git.

## Precision editing · 0.8.0 delivery

- [Release](https://github.com/cazymf/Cazy-AI/releases/tag/v0.8.0) from [PR 30](https://github.com/cazymf/Cazy-AI/pull/30). Windows checks on development 3aef7d7 passed for both the [push](https://github.com/cazymf/Cazy-AI/actions/runs/51777597774) and [pull request](https://github.com/cazymf/Cazy-AI/actions/runs/51777603391). The merge b8eab08 has an identical source tree and its [Windows run](https://github.com/cazymf/Cazy-AI/actions/runs/51779097310) completed publication. Stable installer 33,584,182 bytes, SHA-256 `28ee6001d2eee0faef2cd0828b151095dce88598ad9c63e3f3d8f8ba1fa4c51b`. Confirmed the tag, release files, independent checksum, public update manifest and app download. Verified the 0.7.2 updater can discover 0.8.0 on stable and with experimental entries enabled. The 0.8.0 updater saw no newer version.
- Local clean build passed 58/58 in 158.90 s. Verified the full pre-install backup. Upgraded 0.7.2 in place and verified the unchanged media files and desktop shortcut. Passed 21 installed-app checks including workspace, editing controls, multi-clip canvas, selection, proxy playback, recovery, title timing, graph, settings, direct seek and two real exports. Decoded 45 Clean and 90 Soft Glow frames in 1.5 s files with AAC. Both rehearsal exports matched their installed counterparts byte for byte. The first offscreen catalog check missed a CrossWarp thumbnail. The Windows graphics backend passed all four installed checks of that catalog. Do not use the offscreen plugin as proof of native GPU thumbnails.
- Before installation, the desktop Quality Lab dialog produced the same bytes as the isolated worker with RIFE, Maximum, Anime / Vibrant, Temporal mix and 60 fps. A separate 20.866 s gameplay clip at native 60 fps took 61 s to grade. It needed no extra motion generation. The export covers the 16 ms audio tail with one additional video interval. Five audio comparisons found no measurable lag at 16 kHz. These measurements are specific to this input.
- In eight interleaved offscreen direct-playback trials per build, median first picture was 267.5 ms on 0.7.2 and 270.5 ms on the release candidate. All 16 seeks passed. On the separate original demo, 3/7 automatic preview samples matched a master picture one or two frames later. Native paused quality at project rate matched the nearest intended picture for 7/7. Neural effects can be slow. A 4.3 s full-quality pre-render took 103 s. Using the resulting MP4, eight seeks delivered the expected PTS in 29–389 ms. Do not measure ready state before the actual replacement picture arrives. See the roadmap for the next test.
- Private media, screenshots, local configuration and the optional AI runtimes stay outside Git. Keep the published tag immutable.

## Precision editing checkpoint 11 · 0.8.0 export verification

- A final hardware test on a one-second gameplay excerpt lost picture 60 after RIFE produced all 60. Isolated the failure without a model by placing color adjustment before the FFmpeg 7.1 frame sampler. A separate mixed-tool request selected the base build without the grade filters. Quality Lab now uses the verified optional media tool when supplied, respects exact numbered sequences, trims on the high-resolution clock and supplies bounded lookahead for graded video. Kept the strict output count. A missing frame is still an error.
- Verified the 30 to 60 fps Ultra path at 1920×1080 with RIFE v4.6, Maximum, Temporal mix, six Anime / Vibrant filters, NVIDIA H.264, AAC and a missing destination folder. Decoded each result. Against a separate pass over the original 60 generated pictures without frame resampling, 60/60 decoded pictures matched their own nearest reference on downscaled luma in both corrected runs. Picture 60 had mean absolute error 0.278/255 against 60 and 0.981 against 59. The failed control ended on 59. Inspected a six-picture strip including the last two. The short test uses silent audio. It does not establish long-form playback or interpolation quality.
- Added marker tests including a 303 ms trim at 24 fps. All 22 worker checks passed with both the optional and bundled media tools. Clean matched the reference and Smooth retained 58/58 frames in each constant and variable rate control. Added a second worker suite pass with the actual installed tools to the Windows workflow. No change to the pinned renderer, license terms or existing assets. Recheck both Windows builds, tag, installer, updater and installed app before handing off.

## Precision editing checkpoint 10 · 0.8.0 release candidate

- Extended VideoExport and the preview proxy builder with a shared conversion for fully declared PQ and HLG sources. The SDR pipeline now works with display-referred samples before editing. Direct Quality Lab and RIFE preflight stop on incompatible input. Added a source probe to the worker guards. Checked 684 HDR-derived frames in 49 local exports. Eight SDR comparison exports matched byte for byte before the separate audio correction. Checked automatic and manual proxies with 100-nit patches, actual frame counts, color tags and unchanged project media. The native decoder and existing untagged SDR-only preview can still vary between players.
- Avoid a forced time stretch at normal speed. A real 48 kHz impulse could land 1,024 samples early near the end. All 19 markers in seven 1× edits now landed at their intended sample. The picture stream in all 11 pairs and four complete speed-change exports stayed byte-identical. Included a cropped stereo case in trim-phase. Audio interpolation may remain less precise when the optional stretcher is missing.
- Kept new replacement captures within each detected shot, including background, tracking, Blender subframes and pose recovery. Measured 387/400 hard boundaries in an isolated synthetic set with no false cuts there. Similar edits and short shots require inspection. Verified 11 replacement tests, Blender save/reopen, 19 worker guard tests, 13 RIFE checks and frame parity against bounded constant and variable rate fixtures.
- Added a portable [editor verification workflow](.agents/skills/cazy-ai-editor/SKILL.md), refreshed user and release notes, updated the catalogs and the Windows release workflow. A local planner suggested arbitrary gamut and timing thresholds. Rejected those in favor of generated color patches and known source samples. Verified the workflow through local Codex repository discovery. No third-party tools, media, credentials, personal instructions or model files added to the installer or Git.
- Windows release build from staged source matched Git and passed 58/58 in 174.48 s. Six focused timing, HDR and proxy checks passed in 37.75 s. The prior development push passed Windows CI. Next require successful builds of development and the pull request before merging, then verify the immutable tag, updater, installer and installed application. Keep timeline cut suggestions on a subsequent development cycle.

## Precision editing checkpoint 9 · 0.8.0 development

- Verified the remaining seven entries in the original 33-issue ledger and three additional findings. Live decoder handoff preserved the last picture through 24/24 seeks across small and large timelines, with empty areas left empty. Title edits preserve unchanged keyframes and fonts. Confirm replacing custom motion separately. Added timed placement, an isolated rendered check and track styling. Measured on four Windows scaling settings. Smaller layouts still scroll.
- Bounded optical flow and RIFE to the requested source before end padding. Added explicit failures for empty video. Rechecked 58 frames from a 483 ms output at 120 fps using constant and variable rate input. Confirmed a white marker outside the trim stays excluded. Added consent, checksum checks, repair and compatibility validation for the separate Windows FFmpeg package. Local worker and RIFE suites passed 18/18 and 13/13. A media package download is optional. No extra binary is packaged.
- A native 12.8 s edit with a velocity curve at 20%, RIFE, two GPU passes and transitions exposed a distinct clock error. A millisecond intermediate met per-frame controls at each OpenCL filter. Restored a common time base and consecutive frame numbers before processing. An independent local export verifier counted 184/227 near-repeat pairs in the problem region before the change and 0/227 after it. Checked 126- and 42-frame analytical controls, including audio markers within 8 ms. Inspected the entire timing trace and a contact sheet from a 768-frame 1080p60 master with two titles, three shots and stereo audio. The render took 150.94 s on this RTX 4080 system during concurrent testing.
- Compared the staged sources byte-for-byte through Git with the clean build input. Windows release build passed 57/57 in 167.29 s. Previous development CI passed for 8b0cddf. No user assets or local test files tracked. Continue with scene tools and release testing.

## Precision editing checkpoint 8 · 0.8.0 development

- Reworked native preview pause and media handoff, invalidated changed file stamps on repeat clicks in the media browser and corrected paused sampling in live and direct paths. Retain a valid end frame and avoid restarting a stopped player. In isolated native QA, frame disagreement fell from 104/168 to 0/168 across 14 generated sources. Confirmed 110 keyboard steps, 96 resumes, 48 rapid alternating seeks, changed PNG and MP4 thumbnails and frame 359 at the end of a six-second sample. A live seek between two different videos can still show a short black frame during decoder startup.
- The effect stack and impact designer can pick a point from the cropped, unpadded image at the relevant stage of the actual render graph. Added a single-frame VideoExport path, hold jump drawing and release-only slider refresh. Revised number fields throughout the editor to consume Return after committing the entry. The separate title generator still requires its own fix. [Regression ledger](docs/EDITOR_QA_080.md).
- Isolated Windows specialist passes covered six display configurations, center alignment on rotated and anamorphic sources, cancel and restart, and known ramps. Independently repeated 12 focused integration checks and the full staged Windows suite. 55/55 passed in 161.94 s. Confirmed no sensitive assets or paths in the staged code. Prior development CI passed for 2c316cd. DevCore reviewer 111 proposed subtracting an unnormalized full-frame pixel sum for cut detection. Rejected the formula because frame size dominates its luminance term. No new shot detector in this build.
- Next integrate and test the live decoder change, title edits, short export endpoints and optional codec provisioning. The development updater remains on the previous stable release.

## Precision editing checkpoint 7 · 0.8.0 development

- Added Anime focus lines, Shockwave, Prism dispersion and two editable GPU impact recipes with optional beat sync. Updated the OpenCL kernels, render loop, catalog search and hovering, impact designer, timeline and Director. A repeated ring holds its end before the next hit. Lower overlap lanes reveal on selection without fighting manual scrolling. See [controls and sources](docs/PRECISION_EDITING.md#directing-the-viewers-eye).
- Quality Lab asks the existing Python worker for timeline presets by frame rate. On a two-second generated variable-rate sample, 12 choices went from 10.376 s and 15,790,064 bytes of discarded masters to 0.738 s and no masters. Matched all fields in the comparison and verified decoded video and audio hashes for the initial master, Ultra, TikTok Master and Smooth. File probing and final timeline rendering remain in place.
- Repaired an integration failure that exhausted the local Director budget on a 250-clip edit. Keep the public manifest and reply validation intact. Compact the model's input with readable ranges, types and choices, retaining the selection. DevCore qwen3.5:9b QA job 110 in 154 s suggested UTF-8 and neighbor coverage. Discarded invented file tools and an arbitrary latency target. Added real coverage of a long Unicode name, off-screen selection, beats, range, 24 velocity keys and registry information. Also verified the timeline at four DPI settings after job 109.
- Confirmed all 41 direct effect commands, 11 worker guards, 13 RIFE checks and release download guards. An extra run forcing the offscreen plugin onto the creative renderer failed the animated title pixel check with a system font loading diagnostic. Used the normal Windows backend for that renderer, including a native repeat. Initial integrated run passed 54/55 before prompt compaction. The clean staged-source build then passed 55/55 tests in 178.74 s under load. Checked the source hashes and reviewed changes for private files, credentials and paths. Independently inspected portrait output. A moving split matched every frame, with trim and half-speed worst frame RGB means below 0.60/255.
- Next verify frame stepping, same-path media replacement, title key preservation, numeric entry, effect targeting, optional compatible media tools and short optical-flow / RIFE exports. The candidate still needs integrated validation and a stable installer release. No stable publication at this checkpoint.

## Precision editing checkpoint 6 · 0.8.0 development

- Reworked the editor shell, menus, inspector, viewer, media and effect browsers, timeline, Director history and Quality Lab. Added reusable Qt styling, original icons, Ctrl+Shift+P command search, reversible F11 focus view and project media filters. Locate timeline uses or remove an unused source with Undo. Retained workspace state keys, menu actions and project formats. Tests cover a project switch, hidden selection, context search, speed keys, video frame selection, media and hover states. [Guide, sources and measurement limits](docs/PRECISION_EDITING.md).
- Repaired ramp preview timestamps including the end of a variable-rate source. Seven generated files gave 161/161 frame comparisons. The first version confused a new cursor with an existing speed key. Inspector controls, long paths, pending Director actions and Quality Lab were exercised at narrow desktop widths. Qualified the secondary monitor layout with all eight sections and six transition previews. Fixed an old-size tab cache, clipped clock, changing scrollbar gutter and Director reads from cancelled requests. The viewer height increased from 311 to 448 pixels at 1884 × 982. Portrait still comparison now fits a 720-line screen.
- DevCore qwen3.5:9b job 108 reviewed docking and DPI in 38 s. Used real Qt checks, discarded a nonexistent window attribute and speculative timing targets. Job 109 in 40 s prompted a same-path thumbnail refresh and hidden selection coverage. The proposed persistent filter scenario did not apply. Repeated specialist measurements independently. Cursor-only repaint at 30,000 clips went from 57.7 ms to 0.055 ms with zero pixel differences across four scale factors. Director appends for a 491-message history went from 303 ms to 9–10 ms. These are isolated UI checks. Verified two portrait 60 fps outputs and cancellation in isolated Quality Lab testing. Initial test harness environment syntax was corrected in the generated test list before execution.
- Clean staged Windows build passed 53/53 CTests in 136.83 s, including RIFE and RTX 4080 GPU cases. Also passed 19 focused editor tests, the catalog integration exercise and separate Director and timeline checks. Reviewed the staged changes and scanned for private paths and credentials. No private samples, machine settings or new dependencies included. Previous checkpoint 69007e3 passed Windows CI.
- Next integrate three action graphics, improve visibility of lower overlap lanes and test faster timeline preset lookup. Run the combined suite and verify the installed release and updater after final CI. No stable release from this checkpoint.

## Precision editing checkpoint 5 · 0.8.0 development

- Added selective Paste attributes with timing, layer choice, destination preview and grouped history. Reworked the timeline's linked selection and overlap checks. Protected eased motion on scale changes, the playhead across retiming undo and redo, saves after fractional splits, held color keys and transparent edges in radial effects. Files include paste and attribute dialogs, main editor and timeline, retime and edit commands, project time helpers, radial filters, video export and native coverage. [Reproduction, sources and measured limitations](docs/PRECISION_EDITING.md).
- DevCore reviewer qwen3.5:9b job 107 suggested isolation, offset and atomicity checks. Verified by native tests rather than assuming proposed behavior. Independent QA compared 25,000 randomized timelines, including ambiguous IDs and overlaps. Repeated the 5,000-pair benchmark and inspected the original and target operations. The scoped index improved large edits and preserved single-click behavior. The timings exclude painting and decode.
- Confirmed the prior 56% speed split could make saving impossible, and an untouched zoom field could change horizontal position by 0.08125 canvas widths. Covered the actual editing controls and both failures. Rejected a full RGB overlay for alpha edges because it changed untouched moving backdrops. Localized coverage conversion to the affected layer. Three paired 1080p60 checks on an RTX 4080 measured 1612 versus 1617 ms median for a one-second transparent radial overlay, with zero hidden-color contamination on the resize check. CPU sparse color keys and NVENC preview were checked separately.
- The clean staged-source Windows Release build passed all 52 native tests in 139.67 s. Reviewed the complete staged diff, paths and credentials. No private fixtures included. Previous checkpoint c0e4862 passed Windows CI. Stable updater remains on the earlier release.
- Next implement the requested editor redesign, inspect monitor scaling, validate the ramp source frame at fractional timestamps and recheck startup, projects and export. Preserve panel names and workspace state. Verify public installer and stable update after the final integrated build.

## Precision editing checkpoint 4 · 0.8.0 development

- Impact designer can analyze a soundtrack, filter the hits and apply editable accents to a clip in one history entry. Added layer bypass, silent comparison, OpenCL Zoom Blur, Spin Blur and Light Rays with a position control. Changes cover the catalog, planner, impact analysis and dialog, stack, renderer, project codec and tests. See [workflow, references and limits](docs/PRECISION_EDITING.md).
- Fixed a split audio dropout after independent gain edits, the flipped matte crash, disabled Vector Motion preview, small-screen controls, a scale clamp and legacy saves near the 16 MiB limit. Detect incompatible or short relink candidates before committing. A 0.4 s replacement previously froze 50 of 72 frames in a fixture. Verified 99 before/after exports with identical video packet hashes. Half-speed audio immediately before a gain change measured 0.272 versus 0.271 unsplit and 0.002 before. Separate time stretches can still differ. Verified compact save, reopen and recovery on 25,000 events (14,614,081 bytes).
- Rejected DevCore qwen3.5:9b QA job 106's beat clock. It omitted the soundtrack start and rate. Independently checked 200 ms source trim, 180 ms project start at 2× and target start 333 ms. Hits at 900, 1200, 1600 and 2350 ms map to project frames 32, 41, 53 and 75 at 60 fps. Also verified 20/20 generated pulses in local audio analysis, manual accents on rendered frames and a 90-hit project reload.
- Clean staged Windows build passed 50/50 native tests in 138.57 s. Replaced an overly strict cross-renderer color assertion with separate timing, color and transparent-edge tests. A deliberately faulty shader fails the hidden-color test. Six additional Quality Lab export checks passed. Reviewed staged changes for private files, credentials and dependencies.
- Next address transparent media scaling, held color keys on the software encoder, large linked selection latency and selective attributes paste. Test the integrated package, then release via the stable updater. The development branch is still ahead of the published version.

## Precision editing checkpoint 3 · 0.8.0 development

- Added a searchable transition editor with real two-clip preview, favorites, timing in frames or milliseconds, manual fade protection and a straight-cut option. Added six original GPU transitions and three CPU transitions. Fixed dissolve color loss, incoming and outgoing duplication order, orphaned audio fades, relinking, clipboard and ripple deletion through overlapping material. Changes touch the catalog, shared preview loop, editing commands, timeline, project codec, renderer and native tests. The [editing notes](docs/PRECISION_EDITING.md) include controls and primary sources.
- Preserved front-trim frame phase through save, split, excerpt, slow seeks and Vector Motion. Live playback retries failed or changed files. Previews check source, proxy and LUT stamps and free the monitor before temporary files. Independent offscreen QA completed 20 shutdown trials without leftovers. A split with new link IDs had 2.32% relative PCM error before the repair and byte-identical decoded audio after it. Reproduced a duplicate covering the dissolve with red and recovered midpoint RGB 123, 125, 0 on the red-to-green test.
- Isolated Windows release build from the staged source passed 48/48 native tests in 127.11 s, with optional GPU and local audio paths active. Additional checks drew 456/456 GPU shaders, rendered 73 software transitions and passed 13 RIFE tests in 14.56 s, 8 Quality Lab tests and installer download checks. Inspected the original test plate sequences and full editor screenshots. DevCore QA job 105, qwen3.5:9b, suggested legacy fade cases. Rejected automatic conversion of older fades because ownership cannot be inferred. Checked authored fades independently through inspector, duplicate, remove, relink, retime and project reload. Reviewed the complete staged diff for secrets, binaries, unrelated changes and private paths.
- Known follow-ups include a short audio gap at a split when levels differ, legacy projects exceeding the size limit when re-saved, and long names forcing the import browser past small screen edges. Next validate these fixes, add beat-synced impacts and multi-clip effects transfer, then test and publish the stable updater. No installation over an active editing session.

## Precision editing checkpoint 2 · 0.8.0 development

- Implemented clip-level RIFE with a compact source clock and selected stream PTS, version-aware Rubber Band slow audio, new camera and light layers, five editable impact styles with real isolated preview, SDR scopes, overlap-aware duplicate/split, inspector draft protection, durable recovery, mute recall and cache checks. Updated export software fallback and editor/Director integration. Touched the native editing, storage, monitor, catalog, QA, Studio worker and release staging paths. See [design choices and reproduction](docs/PRECISION_EDITING.md).
- Tested a clean local Windows release build from the staged source. All 44 CTest cases passed in 92.42 s including the optional hardware tests. The 12 Python RIFE cases ran against the real GPU in 13.83 s. The 8 Quality Lab guards and download fallback checks on PowerShell 5.1 and 7 passed. Native 20% speed at 60 fps measured a 0.915 px peak marker error across 120 frames. With a ramp the peak was 1.296 px across 126 frames. Fixed-rate audio shifted from about −66 ms to −0.74 ms. The two ramp markers were −6.51 and −7.93 ms on the test signal. These are controlled measurements.
- An initial split-parity test failed with 2.61/255 mean error. Intermediate NUT files lost their color tags. Applying the same BT.709 conversion at encoding and declaring the actual color space during assembly recovered zero mean difference in all ten split, excerpt and extension comparisons. The test threshold stayed unchanged. An independent crop comparison caught floating-point position rounding. The native GPU layered crop error fell from 21.14 to 1.96/255. The light mask test detected a 37 vs 147 hidden-color mismatch when coverage was deliberately disabled. With the fix the samples matched.
- DevCore QA worker qwen3.5:9b job 104 suggested a split-transition duplicate scenario. Rejected its predicted positions. Native tests verified five paired sections at 0, 1000, 1600, 1800 and 2600 ms. Independent Windows QA exercised applied and unapplied inspector edits, recovery, protected overwrite paths, GPU overlay placement, clock alignment and real offscreen modal interactions. Checked the complete staged change for unrelated files, credentials, local paths and binaries. No user footage, dependencies or model data is included.
- Pending work includes stale pre-renders after a same-path source change, a black one-frame scrub on a slow ramp, front trim sampling phase and cumulative chroma loss in stacked transitions. Next compare exact edits to exports, improve replacement and removal of transitions, and test the installer and updater. No user project was replaced.

## Precision editing checkpoint 1 · 0.8.0 development

- Added the speed graph, source frame preview, search shortcuts, layer curve editor, preset round trip and animated transition browser. Changes cover the Qt shell, inspector, timeline, catalog, clip timing, creative tools, retime and both dialogs. The retime operations preserve linked sections and map effect and transform times through source time.
- Corrected first-play GL parenting, stale decoder and cache behavior, short transition defaults, GPU staging with overlays, mono seek alignment at multipart render boundaries, and both axes of animated Gaussian blur. See [engineering notes](docs/PRECISION_EDITING.md).
- Local Windows release build passed 35/35 CTest cases in 48.30 s including all new tests. Baseline was 28/28 in 24.73 s with fewer tests. The separate RTX 4080 sweep drew 450/450 shaders. The effect test compares rendered pixel data. The large preset test round-trips 4,096 keys. QA fixed a mistaken comparison between different timeline slots. DevCore qwen3.5:9b suggested useful trim and linked-audio cases. Discarded its unverified timing predictions and tested observed 600/1600 then 850/1850 ms positions instead.
- Reviewed staged paths, diff and media/credential checks. Only source, QA, build configuration, original icons and documentation are included. Release is pending. Next fix the split-inside-transition mismatch, test per-clip RIFE, add creative impact editing and audit persistence. No app replacement while editing.

## 0.7.0 MMD Studio

Added the MMD workspace, shared studio worker lifecycle, full-rate capture option, VMD writer, Blender rig and physics worker, and render handoff. Montage previews inherit the Qt platform so deployed Windows installations can use their bundled platform plugin. All 27 local Windows tests and four motion tests passed. The interactive entry point test created a 30-frame 60 fps ProRes alpha video with a local PMX and VMD, inserted it and verified undo. A 494-frame GPU test exposed pose errors during a handstand and leg close-up. The solver now rejects unsupported inversions and records capture gaps. More work is needed for acrobatics and diverse rigs. See docs/MMD_STUDIO.md.

## v0.5.5 - Replacement depth, camera and detail

- Updated MotionStudio, capture, vision, replacement, Blender retargeting and local runtime setup. The report distinguishes detector coverage from rig controls. See docs/3D_STUDIO.md and docs/3D_STUDIO_RESEARCH.md.
- DevCore qwen3.5:9b QA suggested depth, camera, identity, missing-weight and rig tests. Corrected the initial silhouette exclusion after observing that pose masks included foreground heads. The new filter checks outside support for depth-connected components. It can still miss small or narrow occluders.
- 27 Windows and six Python checks passed. The local moving-shot test produced a 45-frame MP4 with aligned 1.5 s audio, added to the timeline and undone. A separate detailed fixture verified a smile, articulated fingers and camera travel in a reopened Blender file. Staged changes exclude private assets, paths, weights and credentials.
- PR #24 and the stable workflow passed. Verified setup size (33,175,002 bytes), SHA-256 and updater metadata. Installed v0.5.5 passed startup, shortcuts, proxy, manual preview, Motion Studio and replacement checks. The installed moving-shot MP4 matched the reviewed output byte for byte. Next evaluate longer sequences with clearer hands. Low-resolution faces and changing backgrounds remain challenging.

## v0.5.4 - Character Replacement beta

- Extended MotionStudio with a single mode picker, per-track MediaPipe masks, temporal plate reconstruction and OpenCV inpainting, Blender camera and hip registration, foreground controls, shared playback and audio-preserving MP4 timeline integration. See docs/3D_STUDIO.md.
- Local QA worker qwen3.5:9b recommended timing, identity isolation, scratch storage and alpha checks. Inspected the composite and improved arm coverage with a five-frame mask union. The bottom control preserves a horizontal strip only. Visible remnants and occlusion errors remain possible.
- 27 Windows checks and two local Python tests passed. Native replacement integration added the rendered clip to the timeline and undid it. The 1.5-second fixture decoded to 45 frames, with 1.5 s AAC and video starting at zero. Reviewed staged files for private paths, weights, recordings and secrets.
- PR #23 and stable build passed. Installer size (33,169,554 bytes) and SHA-256 verified against GitHub and updater. Installed v0.5.4 passed startup, shortcuts, proxies, manual preview, Motion Studio and replacement tests. The installed replacement MP4 matched the reviewed development output byte for byte. Next evaluate longer fixed shots.

## v0.5.3 - Preview performance

- Updated the monitor, live timeline, sequence renderer, proxy workflow and export filters. See docs/PREVIEW.md for controls and limits. Temporary proxies stay separate from project media and full exports.
- Local QA worker qwen3.5:9b suggested cancellation, cache pressure and lifecycle checks. The worker assumed a disk frame cache. Transformed frames actually use RAM and the separate segment cache stores files.
- MSVC desktop suite passed 27 checks including expanded proxy, preview-cache and creative-render tests. Checked source invalidation, a paused render reused by Play, frame eviction, cache clear and 30 decoded frames for a one-second optical-flow blend. Checked staged paths and diff for private material.
- Windows PR #22 and stable release checks passed. The v0.5.3 setup matched the GitHub and updater SHA-256 and size (33,161,053 bytes). Verified installed version, startup, playback shortcuts, proxy workflow, manual preview and Motion Studio.
- A synthetic 1440p60 direct-playback comparison (three runs per version, offscreen) gave median first frames of 265 ms on v0.5.2 and 269 ms on v0.5.3. All seeks passed. Next benchmark interactive latency on a real multi-layer edit. Hardware proxy timings are in docs/PREVIEW.md.

## v0.5.2 — Playback and capture setup

- Source probing uses a hidden process on Windows. Pause cancels pending playback immediately and schedules paused refresh through the existing scrub timer. The shortcut regression exercises four consecutive Play and Stop cycles.
- Motion Studio installs into configured primary storage and recognizes an existing AppData runtime. The pinned pose runtime processed a local sample successfully.
- Local MSVC Windows build and 27 tests including the OpenGL test passed. GitHub Windows pull request and stable workflows passed. The published installer matched the checksum and updater manifest. The installed v0.5.2 passed startup, editor shortcuts and 3D Studio checks.

Updated December 5, 2026.

## Latest checkpoint - v0.4.6

Reference-guided lyrics are implemented, tested and released as v0.4.6. The native workflow analyzed the supplied example, isolated/transcribed the selected song into 29 editable titles, preserved every original clip, passed one-step undo/redo and project reopen, and exported a sample with the new typography. The installed editor lists both newly prepared models. Windows PR and stable build, deterministic renderer/editor tests and installer checks passed. The stable installer, checksum and updater entry were verified. Next collect hands-on feedback and retain the documented limits of sampled style estimation and local transcription. Historical checkpoints follow; see the v0.4.6 section at the end for scope and validation.

## v0.3.6 release checkpoint

- Reproduced the Windows editor-shortcuts failure without FFmpeg. The assertion immediately after starting timeline playback expected the Play button to show “Cancel playback.” The preview reports unavailable tools and stops playback when FFmpeg or FFprobe is missing.
- The Windows workflow runs CTest with the FFmpeg and FFprobe already verified by the installer checks. v0.3.6 includes the linked-audio and seek fixes and the Studio HQ profiles on development.
- The local MSVC Release build, startup and editor-shortcuts passed. Next, verify the Windows pull request checks and publish through the stable workflow on main.

## Current checkpoint

Development continues on `development`. The latest stable updater release is v0.3.1, published from merge commit `73dc8435072cc0eb29932d0a6a43467fd54b91cb`. The v0.3.0 release from commit `2d4cb18be055b993128d8c3309fdd03238d3c5a4` remains intact. [v0.3.1 release](https://github.com/cazymf/Cazy-AI/releases/tag/v0.3.1) [v0.3.0 release](https://github.com/cazymf/Cazy-AI/releases/tag/v0.3.0)

## Completed

- v0.2 established single-track editing, trim and split, clip speed and volume, source preview, project save and reopen, and H.264 export.
- v0.3 adds multiple video and audio tracks, overlapping clips and gaps, snapping, edge trimming, track-local ripple delete, and undo and redo. Projects from v0.1 and v0.2 open in the new model.
- The shared renderer handles titles, still images, transforms and keyframes, point tracking, crop, masks, blend modes, color, preset effects, and three transitions. Track and master volume join the per-clip audio controls. Trims and splits preserve active fades.
- The timeline renders 480p preview segments and prepares the next segment during playback. MP4 export offers settings up to 4K and 60 fps, with NVIDIA compositing and encoding where supported and a software fallback.
- The updater preserves the install directory on another drive. An upgrade reuses matching media tools after hash verification. Setup fetches the pinned upstream package when tools are missing or damaged.
- The checkpoint rules and remaining plan live in this repository. The Windows workflow builds `development` and pull requests into `main`. Only a successful build on `main` can publish a stable update.
- The v0.3.1 patch resolves the relocated app directory before choosing writable storage. A regression test verifies that the cache and new-projects folders are created beside the app on the same drive.

## Modified files

| Area | Files |
|---|---|
| Editor and timeline | `src/main.cpp`, `src/edit_clip.h`, `src/edit_project.*`, `src/edit_commands.*`, `src/timeline_view.*`, `src/clip_inspector.*` |
| Preview, rendering, and storage | `src/video_export.*`, `src/preview_monitor.*`, `src/sequence_preview.*`, `src/motion_tracking.*`, `src/storage_paths.*`, `src/updater.cpp` |
| Build and packaging | `CMakeLists.txt`, `installer/CazyAI.iss`, `scripts/stage-ffmpeg.ps1`, `.github/workflows/windows-release.yml`, `THIRD_PARTY.md`, `README.md` |
| Checkpoint system | `AGENTS.md`, `DEVELOPMENT_LOG.md`, `ROADMAP.md`, `.gitignore`, and the split Windows build and publish jobs |
| v0.3.1 storage patch | `src/storage_paths.cpp`, `tests/storage_paths_test.cpp`, `CMakeLists.txt`, `README.md` |

## Build status

- Local MSVC Release compilation and startup passed. Windows integration tests covered import, trimming, splitting, transitions, undo and redo, project reopen, layered preview, and H.264/AAC export.
- Renderer tests passed for CUDA composition and NVENC on an RTX 4080, software encoding, and multi-window export. Targeted tests covered fade continuity and preview handoff.
- Isolated installer tests passed for fresh install, verification failure, damaged-tool repair, and upgrade into the existing directory with a clean environment.
- v0.3.0 passed the GitHub release workflow. Local v0.3.1 MSVC Release compilation and both CTest checks, startup and relocated storage, passed.
- The first development checkpoint and the v0.3.1 pull request both passed Windows CI. Both runs skipped the stable publishing job. [Development build](https://github.com/cazymf/Cazy-AI/actions/runs/47125956036) [Pull-request build](https://github.com/cazymf/Cazy-AI/actions/runs/47126251121)
- The v0.3.1 release workflow passed both the build and publishing jobs. The updater downloaded and verified the public v0.3.1 asset in a cache on the secondary drive. The v0.3.0 release asset retained its original SHA-256. [Passing v0.3.1 release workflow](https://github.com/cazymf/Cazy-AI/actions/runs/47126848297)

## Known limitations

- v0.3.0 can use the Windows default cache and projects location after a relocation. The v0.3.1 patch fixes this for the `CazyAI/App` installation layout. The installer preserves the registered app location in both versions.
- Complex transforms and effects can fall back to CPU compositing. Preview can pause if a new segment is still rendering.
- The current FX library has presets and basic point tracking. A general shader editor, advanced tracking modes, and a wider transition and effects library remain in the roadmap.
- The tested export workflow uses H.264/AAC MP4. Other output formats and broader performance coverage remain open.
- AI editing controls are deferred until the editing workstation is ready.

## Current tasks and exact next steps

The master creative-engine program is active on `development`. v0.3.1 remains the stable update.

- This checkpoint adds 22 registered FFmpeg operations, a searchable categorized browser, ordered clip stacks, project persistence, validated selected-clip JSON batches with undo, and manifest export. Modified files include `src/creative_tools.*`, `src/edit_clip.h`, `src/edit_project.cpp`, `src/main.cpp`, and `src/video_export.cpp`.
- Local Windows MSVC build passed startup, relocated storage, and `creative-render`. The render check exercised every registered tool in one stack, round-tripped the project, and compared decoded preview-range and export frames. CI runs this test with the installed, pinned FFmpeg.
- No model weights or new dependencies were downloaded. [FX master catalog](FX_MASTER_CATALOG.md) [Third-party research and dependency catalog](THIRD_PARTY_CATALOG.md)
- The second checkpoint registers clip move, trim, split, removal with optional ripple, and stack clear. Actions accept an explicit zero-based clip index or use the current selection. A batch stages its work atomically and the app commits it as one undo step. Automated tests cover edits and rollback after an invalid target.
- The local planner reuses an existing Ollama model over loopback, constrains its response to structured actions, and allows review before applying the validated batch. The optional `CazyCreativeTest --local-plan` check used the installed `qwen2.5-coder:7b` model. No runtime or weights are distributed.
- Known limitations include static parameters for new effects, clip indices tied to the current project order, software processing for the new filters, and no frame-aware AI review loop or external plugin host yet.
- The browser now supports local favorites. Ordered creative stacks can be saved as portable JSON presets and reapplied through the same effect validation. The preset test verifies order and parameters and rejects timeline commands atomically.
- Hue, saturation, and vignette now accept linear clip-local parameter keyframes from the action registry and stack editor. Project and preset round-trips and a mid-clip preview/export comparison pass on Windows.
- Integrated the pinned FFmpeg `xfade` library as a shared timeline transition backend. The registry exposes 58 styles through `transition.library`. All 58 rendered in the local Windows sweep. A preview starting inside a wipe was compared against the corresponding export frame.
- Imported 12 MIT GL Transitions ports from the pinned xfade-easing RGB expression bundle. All 70 styles rendered in a Windows sweep. Mean decoded pixel difference at the sampled points was 2.245/255 for the native wipe, 3.983/255 for GL CrossWarp, and 1.613/255 for the animated effect stack. GL port rendering uses one filter-graph thread because the upstream expression registers race across slices.
- Native shader checkpoint: imported the pinned MIT shader source catalog and added an offscreen desktop OpenGL renderer and isolated render worker. All 450 compatible two-input shaders compiled and rendered on the RTX 4080. Shared timeline tests passed for GPU CrossWarp, Cube and Swirl, including a CrossWarp preview-range/export comparison (mean absolute channel error 3.860/255). Each active GPU transition currently needs the topmost video layer. Its bounded temporary RGBA windows keep RAM usage predictable but add disk I/O; playback remains proxy-based. The two shaders requiring additional textures are excluded from selection.
- Expanded effect animation to 16 registered numeric parameters using FFmpeg expressions or verified runtime options. Added hold, ease-in, ease-out and smoothstep alongside linear, exposed them to the JSON action and local planner schema, and persisted easing through projects and presets. Trims and splits carry time offsets so partial easing curves retain their original timing. Windows tests render the animated stack and compare an interior preview frame against the export. Grain, lift, contrast, and native shader uniforms remain static.
- The [OpenFX reference target](tools/openfx-smoke/README.md) now builds pinned ASWF HostSupport and runs the official invert effect in its own executable. Local Windows CTest verified the rendered pixel. The reference host scans only its fixture location. This validates the host and plugin ABI; timeline frames and external effect parameters still need an adapter.

1. Fetch `development` and `main`, inspect the worktree, and resume on `development`. Read [ROADMAP.md](ROADMAP.md) before starting the next editor milestone.
2. Add stable clip targets to `src/creative_tools.*`, extend registered timeline commands, and add parameter keyframes and separate reference tests for the next effect family.
3. Extend the isolated OpenFX reference host to accept Cazy AI frame buffers and enumerate supported filter contexts and parameters. Measure frame transfer and compare preview/export output before enabling external plugins. Extend the GL worker with typed uniform values, optional texture inputs, and layering beyond the topmost track. Keep broader linked editing, audio, typography, and AI milestones in the master catalog.

## Dual-drive checkpoint

- Primary development and active model storage moved to the NVMe workspace. The existing toolchain was reused and the development build, GPU shader sweep, local Qwen inference, and G-to-F preview/export checks passed.
- Added configurable storage roots and reserve, primary scratch with atomic secondary delivery, a Storage and Resources dialog, and explicit verified background staging. See [STORAGE_ARCHITECTURE.md](STORAGE_ARCHITECTURE.md).
- Application payloads were smoke-tested on the primary drive. Installer registration still points at the earlier installation after an automatic approval rejection. Production updater cutover and full model/cache management are open.
- Resume by verifying this branch from the NVMe checkout, then continue the OpenFX frame adapter and shader parameter work. Implement automatic cache placement and eviction as separate tested milestones.

## Local model inventory checkpoint

- Storage and Resources now discovers installed and loaded models across the same trusted loopback Ollama ports as the local planner. Search and refresh show each local service, model size, loaded state and reported VRAM without loading or downloading weights. Updated the inventory widget, shared request settings and editor wiring.
- Windows build and four app tests passed. A separate Qt integration check exercised the inventory against the active NVMe Ollama service and verified search across a refresh. The relocated OpenFX reference target rebuilt from existing source and passed its reference render.
- Provider discovery beyond Ollama, offline library indexing, model transfer, downloads and scheduling remain open. Next, pass real RGBA frames to the isolated OpenFX worker and verify the output before wiring preview and export.

## OpenFX frame transfer checkpoint

- The isolated Windows SDK fixture worker now accepts a real top-down RGBA frame per invocation and returns the plugin-rendered RGBA buffer. The new worker driver and generated SDK clip adapter use caller dimensions, square pixels and explicit Source and Output buffers.
- Rebuilt the host and fixture from existing dependency sources copied to the NVMe. Reference CTest passed exact RGBA comparison at a non-PAL resolution, rejection of a mismatched byte count and refusal to overwrite a valid output.
- The fixture still uses a CPU effect at frame zero. Next, add persistent worker sessions, enumerate opt-in filter capabilities and parameters, and measure frame transfer before connecting OpenFX to the shared preview and export path.

## Storage usage checkpoint

- Storage and Resources measures application, model, creative asset, plugin, cache, project, archive, and development folder sizes on demand in the background. The usage scanner skips links and junctions and avoids counting the nested portable build twice.
- Windows MSVC build and four CTest checks passed, including a folder usage fixture for the nested portable build and the optional reserve and cross-drive staging checks.
- Next, route managed cached sources into preview and export while preserving original project references. Add automatic placement and eviction only after the renderer can tolerate a missing cache entry. For OpenFX, create a persistent frame worker and compare shared timeline output against the isolated fixture.

## Cached render sources checkpoint

- Source preview and shared timeline preview/export now resolve explicitly staged media through the centralized storage layer. A checksum-addressed cache and atomically saved source index use the original size and modification time to reject stale entries. Project files continue to store the original media path.
- Windows build and four tests passed, including cached lookup and invalidation after modifying the original. With a source on the HDD and its cached copy and scratch on NVMe, the shared renderer passed three GPU transitions and a preview/export comparison. The cached copies used by the test were isolated from the user's projects.
- Next, add configurable background staging for frequently accessed archive footage and track cache entry usage before adding eviction. Add cancellable transfer progress for large assets. OpenFX still needs a persistent worker and editor integration.

## Automatic archive staging checkpoint

- Adding an archive clip to the timeline or reopening a project queues eligible media for verified background staging. Storage settings expose the policy, minimum file size and reserve. The editor uses the original while staging and can cancel active and pending transfers from Settings.
- The transfer worker reports progress during hashing and copying, checks cancellation between blocks, and serializes cache writes across app processes. The storage regression passed with cross-drive fixtures for policy opt-out, threshold enforcement, cancellation, reserve handling and verified reuse. All four Windows app tests passed.
- Next, add usage-aware pruning and a configurable cap for managed copies, with active-media protection. Production model download and scheduling, installed-updater cutover and OpenFX preview/export integration remain open.

## Offline model library checkpoint

- Storage and Resources now shows Ollama models from managed primary and archive disk stores even when the archive has no running server. The Qt worker reads legacy Ollama manifests and checks each unique blob's presence and declared size. Search includes both disk and live-service rows.
- All four Windows app tests passed, including malformed manifests, shared digests and incomplete blobs. A local Qt integration check loaded both managed drives and the live primary Ollama service, then exercised search and refresh.
- Next, add verified model promotion and relocation using provider-supported paths and stream checksums. Add provider discovery beyond Ollama and resource scheduling. Offline listing currently covers the legacy store format used by the installed runtime, and does not hash model weights during refresh.

## Verified model transfer checkpoint

- Storage and Resources can copy a selected offline Ollama model from archive to primary or from primary to archive. The worker checks free space, hashes each blob, reuses only verified existing content and publishes the tag after verifying the blobs. Transfer progress is visible and cancellation preserves the source and any previously verified blobs.
- The Windows build and four CTest checks passed, including model reserve refusal, successful transfer and reuse, and rejection of same-size corrupt data. The current portable development binary passed startup on the SSD.
- Cache eviction and download/provider scheduling remain open. The next creative milestone is to reuse one OpenFX plugin instance for multiple editor frames, then connect the worker to the shared render graph.

## OpenFX sequence host checkpoint

- The isolated worker now streams a raw RGBA sequence through one OpenFX filter instance, with the caller's dimensions and frame rate. The worker reads and writes in bounded frame buffers and executes the OpenFX begin, render and end actions for the sequence.
- Windows OpenFX CTest passed a two-frame exact RGBA reference, invalid-length handling and output collision refusal. An independent channel-by-channel check matched the complete RGBA output of a 12-frame 1080p run on the NVMe workspace.
- The next OpenFX milestone is to map plugin parameters and connect the isolated render step to preview and export under the same registry action. Arbitrary plugin loading and temporal frame requests are still open.

## Hardware memory meter checkpoint

- Storage and Resources now samples Windows physical RAM and NVIDIA VRAM while the dialog is open. It uses Windows system memory reporting and the existing NVIDIA driver utility, and displays system-wide values alongside Ollama per-model VRAM.
- Windows Release and all four CTest checks passed. The live widget integration check verified RAM reporting, RTX 4080 VRAM, both managed disk stores and the dedicated local Ollama service.
- Remaining infrastructure work includes usage-aware cache eviction, provider detection and download/resume, model scheduling, and a verified registered-installer cutover. Continue creative work with OpenFX parameter mapping and shared preview/export dispatch.

## Updater storage and preview isolation checkpoint

- The stable updater now observes the free-space reserve, avoids system-drive fallback when a primary workspace is configured but unavailable, and reuses a cached installer only after checking its length and SHA-256. The portable development marker prevents the preview from applying a stable installation.
- Windows Release and all four CTest checks passed. A separate updater test exercised automatic and interactive checking from a marked preview folder. The registered Windows installation remains v0.3.1 on the archive drive. Installer relocation remains blocked by automatic approval and has not been verified end to end.
- Next, complete a supported updater/installation cutover with authorization and verify it before removing any original. Continue cache eviction, additional AI providers and shared OpenFX timeline integration from the existing development checkout.

## Experimental 0.3.1 testing checkpoint

- Built, installed, and verified the local experimental edition under its own Windows registration, settings, and desktop shortcut on the primary drive. Packaged Qt, FFmpeg, the full embedded transition resource, and license notices. The stable updater cannot launch from the experimental edition.
- Added the requested vertical export preset and a gameplay-format verification mode. Release CTest passed four checks, the separate OpenFX reference passed, 450 native shaders rendered on RTX 4080, and 70 CPU library styles rendered. Local Qwen generated a grain action and it rendered successfully. A synthetic 1440p60 source and edited timeline played, its project reopened, and NVENC produced a verified 1080 × 1920 60 fps H.264/AAC MP4. The portrait preview-range sample matched the export within 0.416 mean absolute color error.
- See [EXPERIMENTAL_RELEASE.md](EXPERIMENTAL_RELEASE.md) for packaging files, test scope, and limitations. The Varesa materials were not yet supplied. Next step is the user's hands-on test. Major implementation stays paused until requested again.

## Editing copilot timeline checkpoint

- The editing copilot now sees the playhead and a timeline range set by the editor. The action registry supports unambiguous timestamp and track targets, timeline-range trims and cuts, existing transition duration, and the current motion-trail control. Direct commands support cutting at the playhead, cutting or retaining a marked range, and undo and redo through the editor history.
- Windows Release and five CTest checks passed. The real editor exercised scoped edits, preserved a separate track, and replayed undo/redo. Render tests checked timestamp targeting, rejected an ambiguous overlap, and exported a shortened transition. The local Qwen planner still generated and rendered its test edit.
- Next, analyze source audio with a local beat tracker, persist the resulting source-relative timestamps, and let the same action registry split footage on detected beats. Continuous retiming, optical flow and advanced lyrics remain open.

## Source audio and beat edit checkpoint

- Added optional local librosa analysis using an isolated workspace Python environment. The existing FFmpeg decodes the clip for BPM, beat, transient and low-frequency onset analysis. Project files retain markers as source timestamps, so the timeline projects them through trim, move and speed changes.
- The shared registry can split a selected video range on detected beats or move a selected clip's user-specified impact timestamp to the nearest beat. The timeline shows beat marks and uses them when snapping. A synthetic 120 BPM test measured 120.19 BPM, created 17 edits, round-tripped the project, and verified a 0.031 mean preview/export pixel difference.
- Next, connect this and the existing scoped command registry to a persistent docked AI Director chat. Beat-aware animation, musical-drop detection, continuous retiming and automatic lyrics are later tasks.

## Docked AI Director checkpoint

- Replaced the modal planning flow with a right-side AI Director dock visible on startup. It uses nonblocking local requests, multiline editing with Enter to send, local model selection, saved per-project conversation and attachment references, and Apply, Reject, Regenerate, Undo and Redo. The UI keeps the timeline usable while planning and rejects proposals against changed project timelines.
- Follow-ups include recent dialogue plus selected clip, playhead, range, asset names, existing effects, transitions and detected beats. Direct editing commands and the music-analysis button use the same project operations as the prior copilot. Attachments remain local references.
- Windows Release and five CTest checks passed. The editor test typed into the chat input, exercised Enter, made a real cut, undid it, and reopened saved conversation and attachment metadata. The installed local Ollama generated a real effect proposal that the app reviewed, applied and undid.
- Next, validate plans before review and correct unsupported effect parameters. Add actual frame analysis for visual edits, beginning with a reference-guided keep-range workflow. Current attachment names alone do not let the text model see footage.

## Action correction and visual-analysis checkpoint

- The copilot now sends tool-specific parameter schemas, applies registered defaults, normalizes unambiguous numeric aliases, and validates the batch against a project copy before review. Invalid model output gets up to two repair requests. Natural-language default prompts passed for all 22 registered effects, including cinematic vignette and directional blur.
- The local Qwen2.5-VL 7B model is present on the managed SSD Ollama endpoint. The frame-analysis worker and keep-ranges action are saved as work in progress. The Director does not yet invoke that worker. Validate it on the provided gameplay before claiming visual-edit completion.
- Priority moved to Cazy Studio migration. Resume the unfinished vision wiring after the Quality Lab and manual parity milestones.

## Cazy Studio Quality Lab checkpoint

- Added a standalone Qt Quality Lab workspace, using the verbatim Studio v0.4.29 backend for the original presets, codecs, interpolation, Fluid Motion, spatial preview, restoration settings and color filters. The bridge uses existing Python and the Studio compatibility FFmpeg stored on the primary drive. Project-independent rendering progresses in the background and copies the completed file to the archive atomically.
- The Windows build and five CTest checks passed. The installed renderer test through the Qt workspace produced a 1080 × 1920 60 fps NVENC export on the archive. Five source-to-source Studio/Cazy AI comparisons matched decoded frames, frame counts and sizes on supplied footage. See [CAZY_STUDIO_PARITY.md](CAZY_STUDIO_PARITY.md) for the inventory and measured results.
- Next, port persistent project canvas behavior, then import Studio project and template data into editable native objects. External models and the original editor's Ultra, vector, FX and auto workflows still need parity checks. Experimental installation is gated on verified manual parity.

## Project canvas checkpoint

- Added a persistent project canvas with built-in Studio frame sizes, portrait timeline preview, fit or fill, and a blurred track-one background. The blurred mode follows Studio's reduced-resolution center crop, Gaussian blur and limited-range luma gain in Cazy AI's shared render graph. Existing projects retain their default landscape fit. Project canvas changes are undoable.
- Windows build and all five CTest checks passed. The canvas test rendered fit, fill and blurred versions. The gameplay fixture decoded a 480 x 854 interactive proxy and exported 1080 x 1920 at 60 fps with the native GPU transition and blurred canvas. An interior preview range and final export had 0.585 mean channel difference.
- Next, import legacy Studio projects as editable Cazy AI projects while preserving the source JSON. Direct preview transform handles and exact Studio templates remain separate parity milestones.

## Studio project import checkpoint

- Added File → Import Cazy Studio project for the original version 1 project JSON. Converts relative media links, ordered video and image clips, trims, frame dimensions and frame rate, blur and foreground framing, editable captions, music and detached game audio into a new Cazy AI project. Reports unsupported Studio track/FX metadata when present.
- The native renderer now accepts Studio's 0.10x minimum speed and up to 240 fps. Audio tempo chains remain within FFmpeg's preferred range. The local development preview now saves its own application settings separately from both registered editions.
- Windows build and five CTest checks passed. The Studio-format fixture verified a 0.10x clip, mixed Arabic/Numeric title, detached audio, portrait canvas, import/save/reopen, and shared rendering. The original Studio JSON matched its original bytes after import.
- Next, apply Studio's original track-level audio effect recipes in the shared preview/export mixer. Keep full manual parity and the experimental cutover open.

## Studio track audio effects checkpoint

- The native audio mixer now applies Studio v0.4.29's Bass Boost, Voice Clarity, Low-pass and Compressor recipes per track. The setting is undoable, saved with the project, imported for Studio's game, detached game and music tracks, and passed to the shared preview/export render graph.
- Windows Release and all five CTest checks passed. The renderer test compared the processed track against its unfiltered reference using a 6500 Hz tone and confirmed attenuation. Modified files cover the edit project, Studio import, audio mixer, preview, export and render test.
- Next, migrate studio editor templates and preserve per-clip canvas framing, then continue with Studio visual FX recipes and direct canvas controls.

## Source matching and timeline preview checkpoint

- Workspace → Match canvas to source uses Studio's supported-format and frame-rate selection policy. It examines the selected video first and then timeline and library fallbacks. Only the canvas dimensions and rate are changed, in one undo step.
- Playback → Preview quality and frame rate sets portrait-aware proxies from 480p through the project canvas and a frame-rate limit through 240 fps. The preference is independent of export settings and is saved in the edition's workspace preferences.
- Windows Release and five CTest checks passed. The real supplied 1440p/120 gameplay played at source and in both portrait proxies, and produced a verified 1080 × 1920 60 fps timeline export. The longer TikTok Master Quality Lab run independently matched 1,200 frame hashes and file size. See the [parity inventory](CAZY_STUDIO_PARITY.md) for timing and GPU measurements.
- Modified preview settings, source matching, the shared sequence preview, the gameplay fixture and the Quality Lab comparison harness. Next, map the Studio editor template library and the project-only Visual FX and vector motion settings. Continue with timeline waveforms, direct text/frame handles and native audio relinking. A new experimental installer still awaits manual feature parity.

## Quality Lab render feedback checkpoint

- The native Quality Lab now reports render stage, available frame counts, elapsed time and an estimated time remaining. It uses the pinned Studio weighted-progress estimator and keeps the estimate separate from archive delivery. Cancellation clears active progress feedback.
- A 30-second Native Fluid Motion gameplay comparison matched 1,800 frame hashes and identical output size against the original Studio renderer. The worker reported timing events, and a cancellation regression preserved the destination file. The editor's standalone render check now also verifies the completion timing display.
- Modified the Quality Lab worker protocol and Qt view, the Quality Lab comparison harness and the parity pages. Continue with Studio editor template import and remaining editor-only rendering, timeline and typography parity. Keep the experimental installer gated on the full verification.

## Studio clip duplication checkpoint

- The editor has a Duplicate button and Ctrl+D, matching Studio's placement after the current clip. In the multitrack editor only later clips on the selected track move. The new clip keeps its trim, effects, transforms and keyframes and can be edited independently.
- The Director and structured action registry use the same undoable operation. The editor test verifies the ordinary-language instruction, selection, undo and redo. The action test verifies the copied effect stack and exact timing on both affected and unrelated tracks.
- Modified timeline commands and controls, the action registry and planner, the creative renderer test and Studio parity pages. Next, port Studio editor templates, native gameplay audio detach/relink, timeline waveforms and the remaining rendering and text workflows. Keep the experimental installation and multimodal resumption gated on verified manual parity.

## Studio Visual FX checkpoint

- Effects → Studio Visual FX exposes the full 22 effects and 12 profiles from Studio v0.4.29, including ordered stacking, enable switches, per-effect controls, and local .cube LUT selection. Native projects persist the stack and Studio project import resolves relative LUT paths.
- The shared Cazy preview/export compositor feeds the pinned Studio graph through the existing local FFmpeg 7.1 compatibility tool. The intermediate is lossless FFV1 with PCM audio. Cazy's original timeline renderer and the standalone Quality Lab worker keep their existing FFmpeg paths.
- Windows Release and all five CTest checks passed. The opt-in Studio effects sweep rendered every effect and profile and checked the project round trip. A Cinematic Soft Glow sample produced a 0.000 mean preview-range/export difference at the checked frame. Long temporal-window continuity and Studio Ultra's source-foreground-specific processing remain to verify.
- Next, reuse Studio's original per-foreground Vector Motion routine with the isolated OpenCV runtime, preserving unprocessed background, audio, and titles.

## Studio Vector Motion checkpoint

- Effects → Studio Vector Motion exposes Studio's original presets and editable amount, shutter, motion sensitivity, maximum distance, ghost guard, quality, scene protection and edge protection. Projects persist it, and Studio project import reads the original settings.
- The shared renderer processes source video foregrounds through Studio's original CPU OpenCV routine before transforms and compositing. Original audio, background and title inputs remain independent. It stores temporary FFV1 foregrounds on active scratch storage. Exports process source geometry and the timeline preview uses proxy dimensions.
- Windows Release and five CTest checks passed. Separate checks confirmed moving frames changed on a synthetic reference and the supplied gameplay. Sampled preview/export mean color difference was 4.513 for the synthetic source and 2.145 for the gameplay on a 0–255 scale. The local runtime uses OpenCV 4.12.0 and NumPy 2.2.6. Long renders and GPU flow acceleration are open.
- Modified editor controls, project import and persistence, the shared preview/export pipeline, an isolated Python worker, render checks and dependency notes. Next, connect editable Studio templates to canvas/profile/motion settings, followed by direct text and canvas controls.

## Studio editing templates checkpoint

- File → Editing templates supports saving portable setups, applying them and choosing a template directly from the original Studio library. Canvas, foreground framing, captions, Visual FX, Vector Motion and render recipe selections are carried into editable project state. Applying a template is undoable, optional caption wording is explicit, and new clips inherit the applicable style.
- Native export makes the template's original numeric quality choice available. Pipeline and sampling metadata are preserved for the remaining exact Studio Editor render migration. Source media and trim values remain independent of templates.
- Windows Release and five CTest checks passed. The creative renderer suite covered legacy-style application, creation of an editable caption, omission of caption wording when saving, and project save/reopen.
- Next, add mouse-based caption and foreground controls in the preview, then timeline waveforms and explicit gameplay audio links.

## Direct text and foreground framing checkpoint

- The preview's Edit framing mode allows direct moves and corner resizing of selected captions and footage. The overlay follows the project canvas, source aspect where known, crop and current transform. Clips without animation receive a static change. Animated clips preserve other keyframes and add or update the current one. Each gesture is undoable.
- Windows Release and six CTest checks passed. The editor framing check sent actual mouse events to the preview, verified position and scale at a 500 ms keyframe, and exercised undo and redo.
- Modified the Qt preview/editor and Windows test registration. Next, port Studio's timeline audio waveforms and explicit gameplay audio links.

## Audio waveform checkpoint

- The timeline draws source-aligned waveforms for audio clips and video clips with sound. On-demand decoding uses Studio's 2 kHz mono peak approach with up to 180 peaks. It streams samples, caches visible source ranges, and updates the timeline off the UI thread.
- Windows Release and six CTest checks passed. The reference checked a timed silence and tone, seeking to the trim point and a media file with no audio.
- Next, implement explicit gameplay-audio detach/relink, including legacy project link import, round-trip persistence and shared audio routing.

## Optional Quality Lab model verification

- Installed the original Windows RIFE ncnn Vulkan and Real-ESRGAN ncnn Vulkan distributions into the local managed dependency folder. The existing standalone Quality Lab worker found both packages. Cazy Studio was left intact. Model weights and executables stay local.
- Real-ESRGAN Anime and General each processed eight gameplay frames and rendered 1920 × 1080 at 30 fps. RIFE v4.6 and the separate RIFE GPU Fluid Motion path each produced 480 × 270 at 60 fps from the same 30 fps excerpt. The worker reported actual Vulkan model use and NVENC delivery in these runs.
- RealBasicVSR and EGVSR remain unverified. The latter requires the compatible video adapter contract in Studio's pinned engine. Next, continue timeline audio-link support and verify optional restoration environments independently.

## Gameplay audio links checkpoint

- Edit → Detach gameplay audio checks the selected clip's streams and puts the original audio on a separate track while preserving trim, speed, volume, pan and fades. Relink gameplay audio works from either layer and joins split parts by their original link. Duplicated clips have independent audio.
- Windows Release and six CTest checks passed. A known source with game audio exported with equivalent audio level before and after detachment. Tests also covered save/reopen, Studio link import, relinking split parts, and no duplicate source audio.
- Modified edit commands, project import and persistence, editor controls, waveform routing and the shared render mixer. Next, finish Quality Lab recipe persistence, custom scratch and recent output without changing the original processing settings.

## Quality Lab storage preferences and codec verification

- Quality Lab now preserves the last successful render recipe when footage changes and across sessions. Current source trims stay independent of saved recipes. The dialog supports a custom scratch directory and opening the most recent successful export. The managed active drive remains the default scratch path.
- Windows Release and six CTest checks passed. A Qt Quality Lab run using a custom scratch directory produced exactly the same SHA-256 as its prior TikTok Master verification export. The independent codec sweep verified libx264, HEVC NVENC and AV1 NVENC alongside the existing H.264 NVENC. CPU Optical Flow and optical-flow Fluid Motion rendered with the original engine.
- Modified only the Qt Quality Lab options and its verification entry point. Next, connect the optional editor FX overlay to Quality Lab's original renderer and verify its restoration preflight. Full Editor export pipeline parity still gates installation.

## Quality Lab FX overlay and setup check

- Quality Lab can explicitly apply the current editor project's Studio Visual FX stack to a standalone source render and still comparison. The existing standalone mode leaves the option off by default. The Check AI setup command uses the original add-on and restoration preflight checks.
- Windows Release and six CTest checks passed. The standalone TikTok Master render matched the previous checkpoint byte for byte. A separate opted-in Studio Visual FX render produced different output on the same footage. Preflight recognized both installed Vulkan add-ons and reported the missing EGVSR adapter and checkpoint.
- Modified the Quality Lab Qt dialog, its worker bridge and the editor entry point. Next, verify optional RealBasicVSR using its official model and the isolated Windows CUDA environment, then continue with the independent Studio editor workflows.

## Monitor Auto preview and workspace reset checkpoint

- Playback → Preview quality and frame rate has an Auto mode based on the monitor pixels and project aspect ratio. It caps the render at the project canvas and debounces monitor size changes without changing the export format.
- Workspace → Reset workspace layout restores the Qt editor's default docking layout. Windows Release and all six CTest checks passed, including landscape, portrait and native-size caps for Auto preview.
- Modified monitor sizing, sequence preview, workspace controls and the renderer test. Next, verify the isolated RealBasicVSR run and continue track layout and exact Studio editor export recipes. The upgraded experimental installer still depends on full verified parity.

## RealBasicVSR Windows CUDA checkpoint

- Installed and tested the author's RealBasicVSR source, checkpoint and a separate Python 3.11 CUDA 11.8 runtime. The engine and model cache use the active drive. The official checkpoint stays in the archive model library. Qt resolves the managed files when the user selects RealBasicVSR with blank custom fields.
- The bridge maps the Studio-supplied hyphenated inference option to the actual official Python CLI's underscore spelling. The pinned Studio Quality Lab files and the RealBasicVSR algorithm remain verbatim.
- Windows Release and all six CTest checks passed. The Qt Quality Lab development build restored a local 480 × 270 gameplay excerpt to 1920 × 1080, 30 fps with H.264 NVENC. It retained the original AAC audio with alignment within one output frame. Sustained and high-resolution restoration remain unverified.
- EGVSR still needs its video adapter and confirmation of the supplied checkpoint's use terms. Next, continue exact Studio timeline export pipelines, track-header layout and the separate Studio workflows in the parity inventory. Keep the new experimental installer and AI Copilot resumption gated on verified parity.

## Combined studio and shader regression checkpoint

- Windows Release and all six CTest checks passed. The full OpenGL sweep compiled and rendered all 450 catalog shaders on the RTX 4080. The Studio FX sweep rendered all 22 effects and 12 profiles, verified the sampled preview/export frame, and rendered the Cinematic Soft Glow stack together with a native CrossWarp transition.
- The isolated G-drive development shortcut points at the verified build. The source Studio checkout is clean. GitHub main and the registered Cazy AI editions stay on their existing checkpoints.
- Next, migrate the exact Studio editor render recipes and verify them against the pinned original source. The parity inventory identifies additional older Studio workflows, track controls, mixed-language verification and EGVSR. The experimental installer and Copilot/multimodal resumption remain gated on verified parity.

## Experimental.2 preliminary testing checkpoint

- Installed the private, registered v0.3.1-experimental.2 edition on the active drive. Its desktop shortcut and dual-drive configuration were verified. The stable binary hash stayed the same.
- All six automated Release checks passed. Installed smoke tests and real Quality Lab renders passed, including a byte-identical TikTok Master baseline and a local RealBasicVSR export. See [EXPERIMENTAL_RELEASE.md](EXPERIMENTAL_RELEASE.md) for the setup checksum and model details.
- Unfinished Studio parity remains documented independently. Continue immediately with local footage analysis in Director, natural-language editing and real music tests.

## Director visual review checkpoint

- Director routes selected-footage commands to the existing local Qwen2.5-VL provider. FFmpeg supplies real frames, up to two attached images supply visual references, and cached source timestamps are refined at classification boundaries. The transcript identifies matching, absent and uncertain ranges.
- Keep-only requests produce a validated editable proposal with explicit review. Uncertain ranges survive. A stale project prevents applying a proposal. Source files and unrelated timeline layers stay independent of the edit.
- Windows Release and all six CTest checks passed. On the supplied gameplay, Qwen distinguished the white Spiral Abyss loading screen from the dark arena, proposed two retained ranges from 14 frames, and the real editor applied, undid and redid the edit. Character identity accuracy and continuous tracking still need validation.
- Next, make a beat-cut command automatically analyze the overlapping music and test it on the local music library and supplied gameplay. Then continue scene boundary and reference-guided character verification, continuous velocity and word timing.

## Director automatic beat cuts checkpoint

- “Cut this clip on the beat” uses the marked range or the selected clip. When markers are absent, it analyzes the overlapping music track through the existing local librosa worker. The chat records tempo, markers, transient and bass-hit counts, and the resulting cuts. Analysis and the requested cuts are one undoable edit.
- Windows Release and all six CTest checks passed. The real Qt Director test used supplied gameplay and a local music track. It found 116.13 BPM and 21 beats, made 21 cuts, preserved the original music clip, undid and redid the edit, and exported the result.
- A separate visual run sampled 18 frames in a 12-second gameplay section. Qwen labeled possible in-frame Varesa visibility, produced a reviewable keep-ranges proposal, and the editor applied, undid and redid it. Character labels are sampled model observations and still need broader reference-guided accuracy checks.
- Next, keep Director proposals readable and cancellable, expand scene-boundary and character checks, then implement a single continuous clip-time mapping shared by preview, export and pitch-preserving audio. Word-level transcription and animated typography remain open. The registered experimental build remains the earlier testing snapshot.

## Director review and cancellation checkpoint

- Director remembers the selected local model between launches, presents validated proposals in editor language, and provides Stop during analysis. The structured action registry and validation remain the execution path. A cancelled visual request leaves the project unchanged.
- Windows Release and all six CTest checks passed. The local model proposed a real grain edit on the supplied gameplay and the app applied it and undid it. The live visual regression also exercised proposal application, undo and redo, and cancellation.
- The experimental.2 build remains installed for preliminary Studio testing. The G-drive development shortcut has the newer Director changes. The stable branch remains at v0.3.1.
- Next, verify scene boundaries and character observations with independent reference images. Build a monotonic shared clip-time map for true velocity curves and evaluate variable-ratio audio stretching using the existing FFmpeg pipeline and Rubber Band interface. Continue word-level lyrics and typography with a local Whisper backend after retiming.

## Continuous velocity and beat-ramp checkpoint

- The editor and action registry accept 2–24 editable source-time speed points from 0.1× to 4×. Clip duration, source seeks, trims, splits and mapped beat markers use the same time map. Preview and export use the equivalent FFmpeg timestamp expression. The managed local Rubber Band 4.0.0 utility provides pitch-preserving ramped clip audio.
- The Director command “Slow this down on the beat” uses the playhead as the impact frame and proposes a ramp onto the nearest analyzed beat. Applying it moves the selected clip in one undoable edit. The validator rejects new same-track overlaps.
- Windows Release and all six CTest checks passed. Real gameplay with a local soundtrack measured 127.60 BPM. The ramp aligned the impact to 3.077 seconds. Project reopen, actual sequence playback and H.264/AAC export passed. The sampled 60 fps render range and full export averaged 2.359 levels of decoded RGB difference on a 255-level scale.
- Modified the CMake source list, native clip timing, project serialization, edit commands, creative action registry, Director, timeline, inspector, visual-scanning mapping, shared video exporter and creative render integration tests.
- Known limits include advance music analysis for a beat ramp, manual entry of source-time anchors, and conflicts with detached linked audio, adjacent library transitions and project-wide Studio Vector Motion. Ramped clip audio requires the local CLI and reprocesses the trimmed clip when rendering a preview range. Next, add opt-in motion-compensated retiming with guarded frame history, measure the real output, and continue with local stems and word timestamps. The registered experimental release remains gated on the requested Copilot capability verification.

## Retime interpolation and vector shutter checkpoint

- Editor velocity controls and Director proposals support optional motion-compensated interpolation and a 0–360° vector shutter. FFmpeg estimates bidirectional block motion at the requested frame rate. The existing Studio Farnebäck worker applies vector-directed blur to the interpolated, lossless retimed foreground. It also accepts velocity curves when the project-wide Studio setting is active.
- Windows Release and all six CTest checks passed. A 640 × 360, 60 fps preview and export played and rendered using the supplied gameplay and local music with both operations active. The sampled motion-enabled range differed by 2.679 decoded RGB levels from the plain ramp. The full render and corresponding motion-enabled range differed by 4.688 levels.
- Modified clip settings and serialization, the action registry, Director, velocity dialog, shared exporter, the dedicated Studio Motion worker and the real-media test. The standalone Quality Lab source and presets were left intact.
- The interpolation and dense blur CPU stages can delay initial playback and high-resolution exports. Next, retain the managed local model runtimes outside the repository, add cancellable vocal separation and word timestamp extraction, then register editable lyric placement and typography tools. Test them on a vocal-bearing excerpt before packaging.
- The standalone Quality Lab TikTok Master regression produced the same SHA-256 as the verified baseline on identical gameplay footage.

## Local vocal separation and timed lyric checkpoint

- Director recognizes “Add animated lyrics to this section,” uses the selected or overlapping soundtrack, and runs the managed HTDemucs and CUDA Whisper workers. The panel shows audio preparation, separation and word transcription progress and supports cancellation. A plain transcription command can bypass stem separation.
- The action registry places timed words as separate editable title clips on the top video track, with per-word scale and opacity keyframes. Stale proposals and invalid source timings are rejected. Apply, undo and redo act on the complete set of lyric clips.
- Windows Release and all six CTest checks passed. The in-app workflow on supplied gameplay and a local vocal-bearing track generated 22 title clips, applied and undid/redid the placement, reopened the project, rendered the actual preview path and exported H.264/AAC. The matching decoded preview and export frame measured 43.07 dB PSNR.
- Modified the CMake source list, local lyrics analysis module, action registry schema, Director review and lifecycle, and the real-media Director verification entry point. Separate runtime installations and model weights remain outside the application and repository.
- Known limits include an analysis range of up to three minutes and up to 300 timed entries per proposal, variable accuracy with sung vocals, and a requirement for the managed CUDA model runtimes. Next, add a richer title style and editor controls, test the animation and renderer at real samples, then extend visual character and action observations with explicit review.

## Kinetic typography checkpoint

- Title Typography controls and Director proposals set installed fonts, text and gradient colors, glow, outline, letter spacing and title transitions. Fade, pop, rise and a shaped character reveal use the existing shared preview/export pipeline. Word animation works across editable lyric titles. Existing unstyled titles use their original renderer.
- Windows Release and all six CTest checks passed, including a mixed Arabic/Latin character animation render, save/reopen and preview-range comparison. The real Director test created 22 synced word titles, styled their track, changed the font and enabled character animation through conversational proposals. Adjustments survived undo, redo and project reopen. The matching decoded preview/export frame measured 43.08 dB PSNR.
- Modified the clip schema, action registry, Director planner and review, Typography dialog, Qt glyph rendering and creative render verification. Qt supplies right-to-left shaping and glyph layout. The font selector uses installed fonts.
- Next, improve frame-based character matching and detect gameplay events from timed consecutive frames. Add more robust user correction for lyric timings and verify a combined editing workflow before preparing another experimental edition.

## Reference-guided character and gameplay action checkpoint

- Director compares a labeled gameplay frame and attached identity image side by side. The prompt and schema require evidence in the video panel for a positive match. References, HUD portraits and names alone do not count as visible characters. Action requests inspect ordered frames around each sample, refine label changes and report the source frames as timeline timestamps.
- Real Qwen2.5-VL gameplay verification returned two likely combat event timestamps from 12 temporal samples, with uncertainty on unclear portions. A Varesa identity reference cropped from the supplied gameplay correctly separated an earlier nonmatching section from visible matches. The actual Director proposed the keep-only edit, applied it, undid and redid it while preserving an unrelated overlay. The test also covered cancellation.
- Windows Release and all six CTest checks passed. Modified the frame-analysis worker, structured vision schema, reference composition, cache fingerprint and Director review.
- Temporal observations are sampled estimates. Independent reference images, obstructed action types and continuous tracking still need broader validation. The ramp proposal uses existing music beat markers and chooses the detected event nearest the playhead. Next, verify the integrated release package and exercise the new Copilot controls with the registered experimental app.

## Automatic analysis for beat and bass ramps

- The Director now analyzes overlapping music when a speed-ramp request needs markers. It displays the exact proposed clip position and impact time. Applying the proposal stores the markers and adjusts the clip in one undoable edit. Ramps select a marker that keeps the clip within the timeline.
- Windows Release and all six CTest checks passed. The in-app bass-ramp request on supplied gameplay and local music detected 23 beats and 47 bass hits, applied the editable speed curve, undid and redid the result, and exported successfully. “Bass drop” requests use the detected bass-hit markers. Musical-drop section classification remains open.
- Modified the beat marker mapper, action schema, Director planning and review and the app verification entry point. Next, finish the release package and verify the installed edition.

## Experimental.3 Copilot release

- Built the private setup and a packaged test app on G: from source checkpoint `dcc2f79`. The versioned desktop shortcut opens this test app alongside the existing installations.
- Packaged Windows Release passed all six CTest checks and the 450-shader RTX 4080 sweep. Verified the provided 2560 × 1440 gameplay in portrait preview and NVENC export at 1080 × 1920 and 60 fps. Decoded preview-range and export comparison averaged 0.315 levels of RGB difference on a 255-level scale.
- Repeated the real-media tests for the 60 fps motion-enabled ramp, the bass-hit analysis and edit, and 22 word-synced lyric titles with typography. The packaged Quality Lab matched the verified TikTok Master baseline byte for byte, and the local RealBasicVSR path completed a 1920 × 1080, 30 fps restoration.
- The packaged Director applied, undid and redid a reference-guided Varesa keep-only edit. A fresh temporal scan reported two sampled combat events. The tested styled lyric frame measured 43.08 dB PSNR between preview and export.
- Changed release notes, development log, roadmap and catalog statuses. See the release notes for the setup checksum, commands to try and known limits. Next, review the user's hands-on results, then continue motion performance, independently referenced visual validation and manual timed lyric import.

## Preview monitor quality checkpoint

- Added direct quality controls from 360p through project-native and full-quality inspection, separate paused and playback frame-rate settings, and render-speed adaptation for Auto. The shared renderer keeps project geometry and uses its existing asynchronous preparation and NVENC path. Maximum uses full-quality effect preparation without changing export settings.
- Windows Release compiled and all six CTest checks passed. Modified the monitor controls and sequence preview. Next, exercise both quality modes and native dimensions in the app, then verify the combined usability release.

## Manual keyboard and selection checkpoint

- Audited released Studio editor bindings against the pinned source. Migrated its editor defaults into the searchable Shortcut settings, with conflict checks and reset. Added both redo bindings, clip copy/paste, multi-selection, group moves and frame-accurate navigation. Text entry keeps native editing shortcuts.
- The Windows build passed the existing test suite and the Qt UI shortcut smoke exercised split, both redo bindings, frame stepping at 60 fps, multi-clip copy/paste/delete, Director typing and the monitor quality selector. Modified the main editor, timeline and test registration. Next, verify native paused rendering and continue adaptive visual analysis.

## Adaptive gameplay evidence and editor verification

- Director now runs an inexpensive whole-range FFmpeg and OpenCV motion scan with dense refinement around leading movement and flash peaks. Consecutive high-detail source frames and optional OCR digit cues support local vision. Schema validation retries malformed responses and keeps unresolved candidates available for manual inspection.
- Tesseract found two stable party compositions in the actual 48.6-second Varesa recording. The review carried Varesa, Durin, Nicole and Xianyun from the confirmed party transition through the HUD-hidden combat. A keep-only proposal preserved uncertain ranges and survived apply, undo and redo. Short action requests can reuse confirmed party context from the same footage.
- Source-frame inspection provides an editable event time. Confirmed markers save with their source clip, appear on the timeline and give the beat-ramp command its anchor. Manual inspection of the real 120 fps source located a combat hit around 29.23 seconds and a landing flash around 46.20 seconds. These are footage-specific checks, and model labels can still be false or late.
- The dense scan surfaced a candidate at 46.208 seconds for the manually inspected landing. The actual Qt review dialog stepped a source frame, confirmed its marker and exercised undo and redo. The combat rescan recovered a malformed model response and presented valid observations, with imperfect timestamps still requiring review.
- Windows Release and all seven CTest checks passed. The real portrait workflow played two proxy profiles, rendered a single full-resolution paused frame and exported 1080 × 1920 at 60 fps using NVENC. File drops, header resizing, framing wheel control and a monitor framing reset were added after the shortcut checkpoint.
- Modified Director, the vision worker and Python resource, project marker serialization, timeline marker rendering, editor interactions, tests and parity documentation. Next, run the final release regression and install the separately registered experimental build on G:.

## Final party and paused-preview guard

- A partial roster can extend continuity but cannot mark footage absent or replace a confirmed party. The complete-recording apply/undo/redo test still passed after this guard. Full-resolution paused inspection uses the project frame rate when the paused rate is inherited.
- Windows Release and all seven CTest checks passed. Regenerate and install the private experimental.4 setup from this verified source checkpoint.

## Installed experimental.4 release

- Built and installed the private experiment from source checkpoint `cd24484`. Verified the registered version, desktop shortcut, offline setup checksum, G: active storage and F: archive. Backed up the previous experimental edition on F:. The stable binary retained its checksum.
- All seven automated checks passed, along with the installed smoke tests and the full 450-shader RTX 4080 sweep. The Quality Lab TikTok Master output matched the previous verified baseline byte for byte.
- The installed app repeated the real Varesa party and reference-guided keep/cut tests and the source-frame plunge marker review. The observed timing precision depends on visual cues and manual confirmation. Additional HUD layouts, independently confirmed combat events and Qwen3-VL inference remain open for verification.
- The installed bass-ramp and animated lyric preview/export regressions also passed with the real gameplay and local music.
- Updated the release notes, log and gameplay status. Next, collect personal-test findings, profile slower preview and vision settings, and compare OCR on more Abyss recordings with changing parties and hidden HUDs.

## Single primary installation and update channels

- Traced the outdated title to the old experimental.3 staging executable. Verified experimental.4 and consolidated the desktop launch path to the single Cazy AI shortcut targeting G:/CazyAI/App. Backed up the old applications on F: before removing obsolete launch paths and uninstalling the old registrations.
- Stable and experimental setups share one registration and shortcut. The updater passes the current directory to both installers, verifies GitHub asset size and digest, and snapshots the primary app for rollback. Help → Include experimental updates enables eligible GitHub prereleases. The primary path keeps the existing experimental settings through stable and experimental updates.
- All seven Windows Release CTest checks passed for the combined package. No GitHub prerelease was published. A future experimental feed entry must be a prerelease tagged vMAJOR.MINOR.PATCH-experimental.N with the immutable CazyAI-Experimental-Setup.exe asset and GitHub SHA-256 digest. The previous stable release remains on GitHub.

Verified the unified registration and launched G:/CazyAI/App/CazyAI.exe with the title showing v0.3.1-experimental.4. Installed startup, shortcut, framing and Copilot smoke tests passed. The unified offline setup is under Build/PrimaryChannel/dist, SHA-256 6655a800add7832718d0d2ab4cf2c8663ec2a34176d62f11b88780ff0587d171.

## Playback and workspace overhaul checkpoint

- Preview keeps the decoded frame during a segment handoff, distinguishes buffering from actual playback and cancels queued autoplay on pause. Shortened the initial render window while retaining a longer background prefetch. Added a native rapid Play/Cancel regression.
- Added a timeline zoom slider and project fit control. The Resource Browser now provides working Project Media, Video FX and Transitions tabs with search and selected-clip double-click application. Director offers opt-in automatic application for beat ramps anchored to confirmed impacts.
- Modified the preview monitor, preview sequencer, timeline and editor. Continuous decoder/audio handoff, the complete workspace layout and resource tabs, effect drag/drop and automatic visual edit batches remain unfinished. Next, prototype a continuous preview transport that can append synchronized audio/video without reopening the player, then measure a 60-second full-timeline run. FFmpeg's concat demuxer requires matching streams/time bases and can introduce gaps when stream durations differ. See https://ffmpeg.org/ffmpeg-formats.html#concat.

- The first iteration also connects catalog dragging to clip hit testing. Native build and all seven automated checks passed. The supplied real gameplay passed both portrait playback profiles, the full-resolution paused frame check and 1080 × 1920 NVENC preview/export comparison. Sustained playback and drag/drop still need dedicated end-to-end checks.
- The packaged experimental.5 application reproduced the verified Quality Lab TikTok Master output byte for byte on the supplied gameplay. The primary installation remained on experimental.4 at verification time because the running editor had unsaved changes. Install the private setup in G:/CazyAI/App after the project is saved and the editor is closed.
- Installed experimental.5 in the primary directory. Verified its running title, registration, executable hash, single desktop shortcut and installed shortcut, Copilot and framing checks. Rollback snapshot is under F:/CazyAI_Storage/Backups/Before-playback-5-736f27b0.

## Manual editing checkpoint after experimental.5

- Paused AI Director development. Retained the existing Director dock and editing features.
- Inspected the local VEGAS Pro 15 workspace. Its Video FX browser groups plug-ins and provides search. Video Preview exposes quality selection and the timeline toolbar keeps transport and frame navigation visible. The public VEGAS scripting API exposes selections, timeline zoom and OpenFX metadata. It is a reference for behavior. No VEGAS plug-ins or proprietary code were imported.
- Made Video Preview a native Qt dock, added nesting and a Panels menu, and retained automatic workspace persistence. The first launch with this layout revision starts from the new default. Added persistent Video FX and Transition favorites plus tabs for current text, audio FX and template commands.
- Added a render-ahead preview option in Preview settings. It renders the remaining range with the existing FFmpeg-based preview path and plays it from one file, avoiding decoder reopen at ordinary preview segment boundaries. Initial playback waits for the full range to render. The existing quick-start mode remains available. Preview configuration remains separate from final export and Quality Lab.
- Added a real-media playback diagnostic in tests/creative_render_test.cpp. It measures startup, delivered video and audio spans, largest callback gaps and decoder timestamp separation. The next priority is a continuous transport with bounded startup and cache. GStreamer playbin3 prerolls the next decoder and reuses sinks, but would still require timestamp-safe audio and Windows deployment work. See https://gstreamer.freedesktop.org/documentation/additional/design/playback-gapless.html and https://help.magix-hub.com/video/vegas/22/en/content/topics/external/vegasscriptapi.html.
- Remaining manual work includes the Explorer, generator and preset browsers, cached previews, transition cut-point drops, dedicated effect and audio dock controls, and interactive velocity and keyframe graph work.
- Windows Release compiled and all seven standard CTests passed. The real-media diagnostic and private in-place installation were in progress at this source checkpoint.
- The real-media run used two 31-second timeline events from the supplied 2560 x 1440 at approximately 120 fps recording, plus the supplied music. The 854 x 480 at 30 fps NVENC preview opened one file. Time to first frame was 22,175 ms. Delivered frame and audio callback spans were 61,922 and 61,970 ms. Largest delivery gaps were 37 ms for video and 26 ms for audio. Largest observed decoder timestamp difference was 23 ms. Callback timing measures the software path and does not measure physical output latency.
- Installed experimental.6 in G:/CazyAI/App, verified its application hash and registered version, and launched it from the primary location. The desktop has one Cazy AI shortcut. Installed startup, editor shortcut, framing and Copilot checks passed. The packaged Quality Lab TikTok Master render matched the verified baseline byte for byte. The rollback snapshot is F:/CazyAI_Storage/Backups/Before-manual-6-20261204-122010.

## Dark theme consistency

- Moved the editor-only theme into the application palette and stylesheet. Removed duplicate Clip Inspector tab and Timeline scrollbar styles so both use the shared colors.
- Updated resource and inspector tabs, menus, dropdowns, input controls, dialog surfaces, scrollbars, splitter handles and main-window dock separators. Resource labels keep their natural width and use tab scroll buttons when space is limited.
- Use themed Qt file and color dialogs to keep those controls consistent with the application. No timeline, rendering, storage or AI behavior was changed.
- Windows Release and all seven CTests passed. Experimental.7 packaging and installed visual checks follow this source checkpoint.
- Installed experimental.7 in the primary location after verifying the setup and executable hashes. The single Cazy AI shortcut points to the primary location. All seven package tests and installed startup, shortcuts, framing and Copilot checks passed. The live accessibility tree exposed all six resource tab labels. Screen capture timed out, so there is no screenshot-based check of dock resizing or dialog colors. Rollback snapshot: F:/CazyAI_Storage/Backups/Before-dark-theme-7-20261204-131154.

## Visual preset browser

- Added the searchable category column and resizable thumbnail grids to Video FX, Transitions, Text, Media Generators and Presets. Existing effect and transition favorites, validation, undo and application remain in the editor path.
- Rendered representative sample cards from the existing FFmpeg/GL transition and typography pipelines. The Presets browser previews built-in Studio visual profiles and saved clip preset files from the selected folder. Basic generators write project-owned image assets. No effect algorithms or third-party assets were added.
- Catalog rendering is limited to visible cards, deferred during scroll, and scheduled through asynchronous Qt processes. Changing tabs, filters or scrolling a card out of view cancels stale work. Completed thumbnails persist as versioned, content-keyed PNGs in the active cache.
- Added a targeted visual-catalog check covering different FX and title samples, CPU fade and GPU CrossWarp, a generator, a Studio profile, cache reuse, double-click effect application and native timeline drops for an effect and styled title. It passed in the Release build. Verified rendered samples visually. Preset previews are still images, with transitions sampled at their midpoint. Existing effect defaults and saved presets are shown without manufacturing new effect variants.
- VEGAS Pro's category list and thumbnail panel informed the interaction model. See https://help.magix-hub.com/video/vegas/21/en/content/topics/window_videofx.htm. No proprietary assets or code were imported.
- Installed and launched experimental.8 from G:/CazyAI/App. The packaged and installed visual catalog checks both passed. The targeted startup, editor framing and shortcuts checks passed. Preserved the single desktop shortcut and its custom icon. Rollback snapshot: F:/CazyAI_Storage/Backups/Before-visual-catalog-8-20261204-132650.

## Manual editing overhaul checkpoint

- Audited the open VEGAS Pro Track pane, snapping and preview controls against the installed Cazy AI editor and official references. See VEGAS_MANUAL_PARITY.md for the feature-by-feature status.
- Added click-to-seek inside clips and Shift-drag range marking on the ruler. Zoom and modified multi-selection retain their existing semantics. The preview pauses without a replacement render when paused quality and frame rate match playback.
- MP4 export can use the marked timeline range through the existing render window, preserving the normal encoding and effects path. Entire timeline remains the default. No changes to AI models or Quality Lab code.
- Persistent segment handoff, loop playback, full track controls and linked audio/video remain open. Next, prototype a persistent synchronized audio/video transport or prerolling decoder pair and measure it against the render-ahead baseline, then take linked source events and track controls through preview and export together.
- Targeted Release tests passed for click-to-seek, cursor zoom preserving the edit, Shift-drag marking, keyboard shortcuts and framing.
- Added Loop marked timeline range in Playback. The preview render is bounded to the range end and the transport returns to the start after the final segment. A native Qt test verified that the player crossed the range, wrapped, and paused without modifying the project. Looping still uses the existing segment playback architecture.
- Experimental.9 installed and launched from G:/CazyAI/App. Verified the registered version, packaged/installed hash, the sole desktop shortcut and its custom icon. Installed timeline gestures, loop, shortcuts, framing and visual catalog tests passed. Rollback snapshot: F:/CazyAI_Storage/Backups/Before-manual-overhaul-9-20261204-133906.
- The 62-second real gameplay and music render-ahead check used one preview load and took 22,991 ms to its first frame. Delivered video and audio spans were 61,924 and 61,970 ms, largest callback gaps were 43 and 31 ms, and the largest observed decoder timestamp difference was 23 ms. The quick-start segment handoff remains open. Real gameplay also passed both portrait previews, full-resolution paused inspection and 1080 x 1920 at 60 fps NVENC export, with mean sampled preview/export difference of 0.315. Installed Quality Lab matched the verified baseline byte for byte.

## Direct timeline source playback

- The normal timeline playback and seek paths now reuse the Qt Multimedia source decoder, embedded audio output and playback clock for eligible original recordings. A background format probe is shared across requests. Cancellation and source changes suppress obsolete probe callbacks.
- Verified a real 2560 x 1440 120 fps recording on a timeline with contiguous splits. Packaged startup to first decoded source frame was 330 ms. A seek across the split reached 7 seconds within 50 ms timestamp tolerance. The test does not benchmark cold OS disk cache, physical audio latency or GPU decoder selection.
- Eligibility requires the entire source in original time order, matching aspect, constant gain and no additional tracks or visual processing. Playback displays decoded source frames at monitor size. Explicit paused-quality overrides continue through the existing renderer. Hardware decoder selection remains automatic in the Qt backend.
- The packaged loop, gesture, startup, shortcut and framing checks passed. Next, add timestamped decode queues for separate sources, sample-clock audio mixing and effect-range-only caching. Validate sustained playback on an actual multitrack gameplay/music timeline before treating the full transport replacement as complete.
- Experimental.10 installed in place with the previous binary backed up on F:. The installed build delivered the first decoded source frame in 484 ms and passed the seek check. The installed Quality Lab render matched the reference SHA-256.

## Live multitrack preview

- Added an independent source decoder for each active or upcoming supported timeline event. Trims, movements and reordering use the event's source and timeline timestamps. Upcoming events begin loading 700 ms before their in point. Ended events release their decoders.
- The live viewport uses OpenGL through Qt Graphics View and video items. It supports multiple video layers, normal blending, animated and static transforms, opacity and registered mirror/flip effects. Audio streams use Qt outputs on the system mixer with clip, track and master gain. An active separate-audio stream disciplines the shared timeline clock, with bounded synchronization corrections on other decoders.
- Unsupported active events use the existing render path, bounded at event boundaries. Studio project-wide processing, non-fit canvas modes, gains above unity, titles, speed curves, transitions and most FX still use the renderer. The direct full-recording path remains available. Export and Quality Lab rendering are unchanged.
- The real-media diagnostic uses three trimmed events from a 1440p/120 FPS recording in non-source order, separate music throughout, a mirror effect and a fourth translucent scaled video event on a second track. The first 62-second development run reached decoded video and audio at 757 ms. Windows reported both video decode and 3D GPU activity. Tests measure delivered media samples and frames, not physical speaker or display latency.
- Packaged Play test on the real 62-second edit delivered first video/audio at 627/626 ms, maximum delivery gaps 44/58 ms and maximum clock offsets 103/136 ms. The monitor showed gameplay and the paused 25-second seek landed within 50 ms in 177 ms. Loop, gesture and direct-source regressions passed. The Quality Lab gameplay export matched the experimental.10 reference SHA-256. Further work includes a single audio-device sample clock and rendered-to-live handoff verification.
- Continued manual parity with an MP4 export option for the timeline span from the first selected clip start to the last selected clip end. Overlapping tracks and intervening gaps are included. The export dialog gesture regression verified that the entire timeline remains the default and both marked and selected ranges are available.
- Installed experimental.11 in the primary G: application folder. Verified the installed executable against staging and preserved the one desktop shortcut and its custom icon. The rollback copy is on F:. The installed 62-second workflow reached first video/audio at 659/659 ms, with maximum sample delivery gaps of 44/57 ms, maximum sample-to-clock offsets of 122/156 ms, and a 204 ms seek. Process-specific Windows GPU counters showed Video Decode and 3D activity. A 12-second default audio endpoint observation returned 12 seconds of active samples. Screen capture over the edit found static stretches consistent with verified static or black frames in the original recording (source seconds 1.0–3.55 and 21.8–25.2). This does not establish sample-accurate device synchronization. Next verify higher-density cuts and GPU effect handoffs, and implement common-device sample mixing.

## v0.3.2 stable promotion

- Packaged the experimental.11 checkpoint with stable branding, Windows file metadata and an offline x64 installer. Kept the previously published v0.3.1 tag and assets.
- Startup, framing, shortcut, storage, timeline gestures and loop checks passed. The stable build delivered gameplay and separate music in 540 ms on the 62-second edit and sought in 174 ms. Quality Lab matched the reference SHA-256.
- Verified a clean install with an isolated installer registration and the actual in-place upgrade using the existing registration on G:. Opened the existing Gameplay Verification project. Preserved the custom desktop shortcut and backed up experimental.11 to F:.
- Playback limitations remain tracked in VEGAS_MANUAL_PARITY.md. Release publishing is manual so the uploaded artifact is the locally verified package.
- Published v0.3.2 from commit 33e2b7a with the verified installer and checksum. The latest-release API returned the expected stable tag, asset filename, URL, byte count and SHA-256 used by the updater. The installed editor exported the existing project to 1920x1080 H.264/AAC successfully. A separate legacy portrait-preview diagnostic stalled and was stopped, so this release check does not certify that diagnostic.
- Set the supplied artwork as the Cazy AI Windows executable and Qt window icon. The existing desktop shortcut now uses the same multi-resolution icon. The Windows build and startup smoke test passed.
## v0.3.3 editing hotfix

- Separated source and timeline transport callbacks so stale monitor events cannot update the active timeline position or stop playback during handoff. Pending seeks also cue during Qt buffering states.
- Video placement creates linked audio events for sources with audio. Timeline move, trim, split and removal act on the pair. Unlink gameplay events allows independent editing while keeping the video side silent. Existing projects keep their current audio layout. Use Edit > Detach gameplay audio for older events.
- Verified installed mouse seek and immediate Play on landscape and portrait gameplay projects, including a separate music track and a visible gameplay waveform. Verified linked move, trim, split, removal and undo from the actual timeline. Startup, framing, keyboard shortcuts and storage checks passed. Quality Lab matched the reference SHA-256.
- Installed v0.3.3 in place using the bundled installer. v0.3.2 rollback copy: F:/CazyAI_Storage/Backups/Stable032-before-hotfix-20261204-143045.
- Added the timeline audio header mute and volume controls and the customizable U shortcut for unlinking gameplay audio. U also separates older embedded-audio clips and selects the independent audio event. Verified track mute, volume and the physical U then Delete workflow with actual gameplay and music in the packaged v0.3.4 editor. User asked to keep the existing editor open, so the verified installer is staged for later installation.

## Update delivery

Ship verified Cazy AI updates through Help > Check for updates by default. After targeted verification, publish a GitHub release with the tagged version, updater-compatible Windows x64 installer filename and SHA-256 checksum. Verify that GitHub exposes the release and installer digest on the intended stable or experimental channel. Keep development checkpoints on the development branch and use the in-place update path. Use a local-only installer when explicitly requested.
- v0.3.5 adds Delete track to the timeline header context menu. Empty tracks are removed immediately. Occupied tracks require confirmation and deletion is undoable. Verified both paths in the packaged app using a copy of a gameplay and music project. Startup, framing and keyboard checks passed.

## v0.4.3 direct timeline Quality Lab

- Ctrl+L opens the complete Quality Lab immediately, including presets, profiles, interpolation, temporal blur, restoration and encoding controls. Removed the original-footage workspace entry and the manual snapshot workspace action.
- Every Quality Lab media operation prepares a fresh edited master internally at project canvas dimensions and FPS, including current selected timeline span (all content when nothing is selected), retiming, layers, project FX and audio. Final settings remain in Quality Lab. Intermediate preparation supports progress and cancellation; FX are not applied twice.
- Source picker is hidden in the editor-bound Quality Lab. Standalone diagnostics retain source loading. Worker processing and timeline preparation share the busy guard.
- Validation pending Windows CI build, startup and existing retiming/render regression suite. No dependencies or media added. Next verify CI before stable merge and publication.

## Next update backlog — December 5, 2026

User is testing v0.4.3 and gathering bugs and feature ideas. Record feedback now; defer implementation and another release until requested.

- Add a dedicated top-level Quality Lab section to the main menu bar alongside File, Edit, Effects and Playback; do not hide it under Workspace.
- Make the complete Quality Lab the primary Export / Render interface. Route the normal export action/button and export shortcut to the same editor-bound Quality Lab; retain Ctrl+L access.
- Preserve all Quality Lab presets, profiles and processing/encoding settings, with the edited timeline (speed changes, cuts, layers, titles, audio and FX) connected automatically. Avoid introducing a separate preparation/settings dialog or original-footage export workflow.
- v0.4.3 validation is complete: pull-request Windows build, installer checks, editor and shared renderer suite passed; stable workflow 47468914894 passed and published v0.4.3 with installer and checksum. User reports everything works so far.

## v0.4.4 — Timeline range handles and primary Quality Lab export

- Implemented visible draggable time-range boundaries in the ruler. Double-click a clip, then drag either handle across adjacent cuts. Drag the upper highlighted ruler band to move the whole range; drag elsewhere in the ruler to create a range. Supports crossing boundaries, clip-edge snapping, Alt bypass and edge scrolling.
- Explicitly adjusted ranges remain independent of clip selection. Playback/looping use the updated bounds, Shift+B prefers the marked range, and Quality Lab export prioritizes it over the selected clip.
- Promoted Quality Lab to its own top-level menu. File Export / Render, the main export button, Ctrl+E and Ctrl+L open the same complete editor-bound Quality Lab with all existing presets and processing settings.
- Added the timeline-range-and-export CTest mouse regression: double-click, right extension across a second cut, left adjustment, whole-range move, ruler range creation and handle crossing. Verifies unchanged media, preview/export range agreement and shared Quality Lab entry points.
- Windows compilation and targeted local checks are in progress; require passing Windows CI and installer/render checks before publishing v0.4.4. No new dependencies or media.

- Completed: local MSVC Release build passed. Mouse range/export routing, startup, framing, shortcut and staged pre-render checks passed. Windows PR workflow 47536703626 and stable workflow 47537434602 passed all build, installer, editor and render checks. Published immutable v0.4.4 installer and SHA-256; latest-release API verified stable v0.4.4 with both assets. Next collect user testing feedback; no unfinished work in this scoped update.

## v0.4.5 — AAC channel-label export fix and local AI preparation

- Reproduced the reported SWR LFE+LFE2 failure with the supplied song and project. Stream metadata was stereo, but its final four AAC frames changed speaker labels without changing the channel count.
- Canonicalize audible two-channel sources in a bounded float-PCM pass before the timeline mixer; preserve source offsets and reuse the canonical audio during windowed rendering and variable-speed audio preparation. A simple in-graph remap was rejected because filter reinitialization doubled audio duration.
- Applied channel-index mapping in the simple waveform, music-analysis and lyric-transcription decode passes. Mono and multichannel paths retain normal downmix behavior.
- Added a synthetic two-channel FC+LFE fixture with distinct 440/880 Hz signals; the render regression verifies left/right separation and duration. Local test passed. The user project failed before this change and exported at 19.633333 s with equally long stereo audio afterward (diagnostic export preserved clip timing, with vector motion disabled for the audio check).
- Downloaded Qwen3-VL 8B Instruct and Qwen3 14B into the existing primary Ollama model store through the native model manager. Both generated local test responses. Existing Whisper large-v3-turbo Q5 and Demucs weights/runtimes were found and reused. Reference-style planning integration remains unfinished; do not claim a downloaded model automatically reproduces a video edit.
- No weights, private media, transcripts or local test paths are included in Git. Next: complete speech runtime checks, pass Windows build/installer/render CI, and publish v0.4.5 before collecting further editor feedback.

- Completed: Qwen3-VL 8B Instruct and Qwen3 14B generated local responses; every expected manifest blob is present with matching size. The vision model accepted the reference contact sheet, although its font/case classification was imperfect; reference-style automation needs cropped-frame analysis and result verification.
- Whisper produced 29 timed entries from the sample. Demucs reported CUDA availability and completed a two-second CPU separation into vocal/instrumental stems. Existing resources were reused without new duplicate speech-model downloads.
- Local full creative render suite passed after waveform/music/lyrics decode changes. Windows PR workflow 47542640315 and stable workflow 47543414167 passed. Published immutable v0.4.5 with installer and SHA-256; latest-release API verified the stable tag and both assets.
- The editor UI model-dropdown inspection could not be completed because native app access approval timed out. Disk models and native Ollama inference were verified. No pending work remains for the scoped audio hotfix/download task; next implement and test reference-style planning separately, and inspect the editor model selector when access is available.

## v0.4.6 - Reference-guided editable lyrics

- Added a dedicated local video-reference path for natural requests such as "Add lyrics like this reference; keep my cuts and effects." Explicit attachments take precedence over older conversation references. Ambiguous/missing references and unreadable text produce an actionable error.
- Samples six decoded frames and enlarged lettering details. Runs the existing compatible local Qwen vision model over loopback with a bounded JSON schema; validates and aggregates observed font category, casing, placement, size and blend. Sparse stills establish appearance only; hard word changes are used rather than claiming unobserved motion. Model confidence and the estimated style are shown before Apply.
- Chains reference analysis into existing local Demucs/Whisper transcription. Reference footage supplies typography, while the selected timeline audio supplies words and speed-aware timestamps. Adds editable titles as one atomic, undoable proposal; existing cuts, retiming, audio and effects are preserved. Cancellation and project-change checks cover both phases.
- Extended the existing alpha-preserving FFmpeg blend path with Difference. Preview, export, project persistence and the clip inspector use the same appended enum value; previous blend values remain compatible.
- Local MSVC Release build and full creative-render suite passed. Synthetic regression passed unchanged cuts/retiming, strict style validation and rollback, project round-trip, preview/export parity, 951 inverted text pixels and 55,105 untouched background pixels. Startup, Copilot and timeline gesture checks passed. Per-frame analysis recognized uppercase serif lettering and Difference blending in the supplied reference. The real-project workflow completed local vocal separation/transcription into 29 timed titles, unchanged original clips, undo/redo, saved-project reopen and sample export. This verifies workflow mechanics, not exact typography or every recognized word/timestamp.
- Removed added text labels from analysis images after they confused per-frame font classification. Aggregate independent observations instead of trusting a multi-image summary. Small lettering and font/size estimates remain imperfect, so show the estimated style and retain editable titles. Confirmed Qwen3 14B and Qwen3-VL 8B Instruct in the installed Director model selector; Automatic selection is preserved.
- Modified native Director, reference analyzer, lyric action registry, blend validation/inspector/exporter, build/test sources and catalogs. No new runtime, weights, private media, transcripts or local paths are shipped. The real-project workflow, Windows CI and installer checks are complete; stable v0.4.6 is published.

- Completed release: PR workflow 47551887126 and stable workflow 47552591803 passed. Stable merge 730dd532b6036a3f7b42bbd3ef08f43ed1cafcb8 published immutable v0.4.6 with CazyAI-Setup.exe (32,720,517 bytes) and checksum. Latest-release API verified the stable tag, merge target, uploaded assets and installer digest a838a82a96c82a401fa8eba50a15e6fd6a85ccc1164e196df27ae92c27c83983. The user installed v0.4.6 and resumed editing the existing project. No unfinished work remains in the scoped release.

## v0.4.7 - Timeline tools and preview batching (2026-12-06)

- Implemented empty-space rectangle selection, Ctrl/Shift additive selection, drag scrolling and Escape cancellation. Selection uses existing multi-event move commands without altering clips until a move is committed.
- Added top-edge fade handles and visual fade ramps for video/title and audio events. Duration is frame-aligned and bounded by the event; commits use existing undo and persistence. Matching linked A/V events receive corresponding fades together.
- Fixed live-preview eligibility scanning: unsupported active events no longer shorten the fallback render window, and future live boundaries are applied only when live playback is actually eligible. This removes forced per-word fallback windows on lyric sequences.
- Added timeline-tools regression covering real viewport selection, group movement, additive selection, cancellation, fades, undo/redo, linked fades, project round-trip and fallback boundaries. Pixel-resolution movement tolerance is explicit; relative spacing remains exact.
- Reused existing Qt mouse/paint APIs and FFmpeg shared renderer. Research: official VEGAS event-selection manual and Qt 6 QMouseEvent documentation; no external source copied and no dependency/model changes.
- Modified CMakeLists.txt, src/main.cpp, src/timeline_view.{h,cpp}, changelog, roadmap and capability/dependency catalogs. No private paths, media, transcripts, credentials or weights included. Local regression and Windows CI results will be recorded before release.
- Follow-up work remains on the roadmap: recent-range cache/proxies, slip/slide/ripple refinements, graph editor, audio envelopes, caption workspace, recovery/relinking and finishing workflow. Scope intentionally remains a reviewable incremental release.

- Local validation completed: MSVC Release build, timeline-tools, startup, timeline-range-and-export, Copilot actions, framing, shortcuts and full creative-render suite passed. Shared preview/export pixel differences remained within existing tolerances (1.515, 2.965 and 1.695 mean). Release awaits clean GitHub Windows installer CI.

- Completed release: PR Windows workflow 47642244005 and stable workflow 47642869683 passed. PR #7 merged as 2986e5e6e508767af6fb3e705878c8d101f57daf. Stable v0.4.7 published CazyAI-Setup.exe (32,730,123 bytes) and checksum; latest-release API verified uploaded assets and installer SHA-256 e09eae07818a105a369bcc5770a45bae643e0fdd20e307c7d55d264e099f0716. Local migration-preview check also passed. No unfinished work remains in this scoped release; larger editor milestones remain on the roadmap.

## Development checkpoint: recent preview reuse (2026-12-06)

- Keep up to 12 recently displayed preview ranges, capped at 256 MiB excluding the current and prefetched ranges. Revisiting a matching range skips its foreground render. Project revisions retire saved ranges, and prefetch skips a range already in the cache.
- Local MSVC Release build, preview-cache regression and creative-render suite passed. Changed SequencePreview, CMake test registration and the creative render test. No dependency changes or private assets.
- Next: test longer layered projects, then work on proxy management and trim tools. This checkpoint is on development for Windows CI.

## v0.4.8 release checkpoint

- Includes the recent preview cache, periodic atomic recovery copies, and File menu recovery and missing-media relinking. Recovery opens as a separate unsaved project. Relinking updates all matching clip and library paths together through undo.
- Local Windows Release build, startup, timeline tools, recovery round-trip and preview cache regression passed. Windows release CI pending. Remaining: real-media stress tests, proxies, advanced trim and graph tools, audio automation, lyric timing and finishing workflow.

## v0.4.9 checkpoint

- Added lyric/title timing table, selected row offset, waveform reference timeline, and source slip for fixed-speed clips with known source lengths. Source slip preserves linked A/V sync and timeline placement. Local Windows build and both undo regressions passed.
- Long playback harness now logs preview failures and starts its request inside the event loop, avoiding stalls after synchronous setup failures. Full stress verification is tracked separately from this editing checkpoint.
- Remaining work: proxies, preparation progress, slide and ripple trimming, graph, audio automation, automatic lyric alignment, final review.

## v0.4.10 checkpoint

- Added guarded, undoable slide and ripple end trim, transform keyframe graph with numeric editing, preview progress, and Quality Lab range and missing-media review. Added Windows dialog regressions for slide, ripple and transform edits.
- A 62-second real-media preview with gameplay and a separate song track completed with one load, 14.347 s startup, 55 ms maximum frame gap, 71 ms maximum audio callback gap and 105 ms maximum timestamp difference. This is one local configuration.
- Remaining: editable media proxies, audio envelopes and metering, automatic lyric alignment, drag curve editing and more codec coverage.

- Dense-effects stress result remains open: a 62-second run with constant-speed retiming, vignette and 36 Difference titles timed out before the first decoded frame in continuous mode. Start profiling preview render windows and overlapping title composition there.

- Release validation: v0.4.8 shipped with installer and checksum after stable workflow 47669065390 passed. v0.4.9 PR workflow 47669205225 passed and the merge started stable publication. Local v0.4.10 Windows build, transform and trim dialogs, timeline, recovery, title timing, and creative-render suite passed.

## v0.4.11 checkpoint

- Clip gain points are persisted at source time so trims and fixed or variable retiming keep them attached to the media. The existing FFmpeg volume filter evaluates each window at its actual clip offset; regression measures a quiet midpoint in a range export and verifies save/reopen. Playback meters use Qt audio buffers and present live track peaks separately from decoded preview output.
- Session proxies use bundled FFmpeg scaling and OpenH264 video encoding, with audio streams copied, and are never written into the project. They are opt-in and a source size/mtime check rejects stale copies. Proxy generation and original project preservation are tested.
- Alignment matches normalized selected word titles to existing Demucs/Whisper local transcript timestamps in order. A repeat-word regression verifies nearby matching and unchanged unmatched words. Timing proposals stay in the lyric dialog until Apply. Phoneme-level alignment and song-specific validation are future work.
- Preview render planning gives blended layers higher budget cost, reducing simultaneous full-frame intermediates. Basic real-media playback passed. The original dense run timed out and the repeat was stopped because local playback interrupted the desktop session. Keep subsequent local checks silent.
- v0.4.9 published after Windows installer checks, and v0.4.10 PR Windows checks passed before merging.

- Published stable v0.4.10 after workflow 47670548490. Published stable v0.4.11 after PR Windows workflow 47671128575 and stable workflow 47671967097 passed. The latest release targets fbfceefce28c342a5929718d66fb54e80f0c39bc and includes the Windows installer and checksum. Installer SHA-256: 6564d91cbdaab3c8ec7a1fe0893fbdbf768a291c93225cdaeed541a1568a9b4a.
- Muted offscreen dense-media rerun passed after blend budget tuning: one load, 23.314 s startup, 61.918 s video and 61.971 s audio delivery, 36 ms maximum frame gap, 31 ms maximum audio callback gap, 23 ms maximum observed A/V timestamp difference. Conditions: one existing recording, separate music, retiming, vignette and 36 Difference titles. This verifies continuous mode for one workload and does not close the startup latency or broader codec coverage backlog.

## v0.4.12 Director drafts

- Stage reviewable proposals through the existing creative batch executor on an isolated project, including newly detected music for ramps. Show actual event counts and duration, reject stale and empty edits and commit the reviewed result as one undo step. Immediate editing shortcuts retain their existing behavior. Added integration coverage to the offline Copilot smoke test. No additional model dependencies.
- Windows Release build and offscreen Copilot smoke passed, including draft isolation, exact apply, undo and stale-proposal protection. The unpackaged local executable needs Qt on PATH. CI also checks the deployment contains Qt6OpenGLWidgets.dll before installer assembly.

- Stable v0.4.12 published from 9639054b87256ecee601c0b8f5e5c7a56a395a08 after Windows PR run 47675308678 and release run 47675789315 passed. Verified the installer and SHA-256 sidecar are present. Next run labelled action and lyric timing benchmarks before changing model selection.

## Creative expansion checkpoint A (development; not released)

- Added eight static creative looks to `src/creative_tools.cpp` via the existing native registry, expanding the registry from 22 to 30. The existing manual effect browser, saved effect presets, and Director manifest consume this registry. No separate export path or new dependency.
- Added individual render, preset round-trip and preview/export parity checks in `tests/creative_render_test.cpp`; retained the original stacked-effects test separately. Updated both FX and third-party catalogs. Filter expressions and Windows C++ integration still require verified execution; actual RTX preview validation is pending. This checkpoint is not a stable release.
- Next: inspect Windows workflow results; fix any integration failure before a release PR. Continue with adjustable effects, title styles, editable project templates and separately validated plugin adapters. No model weights, private assets, or credentials included.

## Director text and context-limit fix (development)

- Added a native `text.add` action for editable overlays above the selected clip, with literal quoted-text parsing before any Ollama call. The overlay spans the selected clip; explicit 'on top of'/'above' defaults to upper-frame placement. New title track is allocated only if needed. Existing action undo and validation paths are reused.
- Added bounded planning context: compact duplicated catalog metadata first, then prioritize selected/range/nearby clips while preserving original indexes and marking partial timelines. Whole-project understanding is not claimed for partial context. The 24 KB budget and full action schema remain unchanged.
- Added regression cases for the exact reported prompt, case/spacing preservation, a 250-clip project, original target indexes and overlay geometry. Windows build and render verification pending. No stable publication yet.

## VEGAS-style title generator (development)

- Consolidated title text, font, size, bold/italic, alignment, XY placement, scale, rotation, colors/alpha, tracking, leading, gradient, outline, glow, shadow, shear and reveal/transition controls into Edit, Placement, Properties and Effects tabs. Shared title raster provides checkerboard placement preview with drag positioning. Edits are committed atomically, preserve existing transform animation unless placement/transition is explicitly edited, and persist new appearance fields with backward-compatible defaults.
- Existing Edit framing continues to support placement on the actual video. New dialog can be opened from Text resources, Edit menu, title-event right-click or preview right-click. Existing timeline double-click behavior is retained. Outline feather, kerning threshold, rich text per-character styling, other deformation modes and dedicated animation timeline remain open. Added project round-trip and raster smoke assertions; Windows CI and hardware validation pending.

## v0.4.13 release candidate

- Set version and changelog for native title generator, Director context and literal overlay fixes, and eight creative looks. Development builds for the look pack and Director fix passed (47679355617 and 47741244953); full title generator and release-candidate Windows validation still pending. Do not publish until the release PR build and smoke tests pass.

## Quality Lab timeline input and canvas zoom (development)

- User reported raw footage output after canvas/title edits. Existing native route already composes a timeline master, so the precise failure on the user's PC is not confirmed. Hardened the native route: explicit full timeline (default), marked range, selected clip scope; no silent selection-based cropping; preserve canvas by default; master identity, size, dimensions and duration checked at worker handoff; reject original-source load in editor mode. Output trim is controlled by the timeline scope rather than stale presets. Prior temporary master deletion is restricted to owned masters.
- Exposed a numeric 5–400% foreground zoom directly in the preview controls; enables existing framing mode and commits the same transform as drag/wheel. Canvas dialog enables framing in all canvas modes. Added scope smoke assertion. Full Windows build and end-to-end render validation pending; actual original-footage report not yet reproduced.

## v0.4.14 release candidate

- Added a Windows end-to-end Quality Lab test using a synthetic landscape red video, portrait canvas, scaled foreground and editable title, with a deliberately conflicting Quality Lab resolution and trim. Checks final decoded dimensions, visible white title, red foreground and black side area. Actual user's project still unavailable. Added Auto H.264 OpenH264 fallback for the bundled LGPL media tools and native High master software fallback. Windows CI required before merging.

## v0.4.19 candidate - CAZY AI 3D Studio

Added the dedicated reference-to-rig workspace, local pose capture, per-track assignments and timestamped ID correction. Blender retargets and exports the shared scene, the embedded preview uses WebView2 and Three.js, and the editor can add the transparent render in one undoable edit. Windows local build and 21 editor tests passed. The permissioned two-performer integration test passed with actual changing bone rotations, one shared GLB animation, FBX, alpha encoding and CAI timeline compositing. A separate VRM import produced both GLB and FBX. The first backend runs pose inference on CPU, with moving cameras, close occlusion, physically locked contacts and larger casts still needing validation. See the [workspace guide](docs/3D_STUDIO.md) and [benchmark](docs/3D_STUDIO_RESEARCH.md). Verify the Windows PR, then the tagged stable installer, checksum and updater manifest.

A local visual check of the new window caught encoded punctuation in the first candidate. Corrected the labels and added workspace setup information to the GitHub release description. The installed v0.4.18 also passed its original startup smoke. The existing edited-timeline export regression passed separately on the v0.4.19 local build.

In an extra stress check, a wide clip made by duplicating the licensed footage side by side did not yield four sustained IDs. The detector found at most two poses in a frame. Group scenes with several small performers need further validation.

Before publication, an additional Blender FBX round-trip exposed a multiple-skin import issue. Grouped the exported FBX roots under one scene node so Blender retains both bindings on re-import, and extended the fixture test to check bound meshes and changing bones in both actors. Restart the stable workflow from the corrected source after Windows checks pass.

## v0.4.19 published

Published the stable installer from merge commit 3de8ada after both Windows PR checks and the stable build, installer and full renderer smoke passed. Verified the public installer size and SHA-256 against GitHub's asset metadata, the checksum sidecar and both stable updater manifest URLs. The v0.4.18 updater implementation downloaded and hash-verified the same installer using an isolated cache. Its original relocated installation passed startup. [Release](https://github.com/cazymf/Cazy-AI/releases/tag/v0.4.19) [CI and publish run](https://github.com/cazymf/Cazy-AI/actions/runs/47975672862)

The final licensed test and a VRM-plus-GLB test retained both skinned meshes and animated bones when the generated FBX was re-imported in Blender. The final two-performer run used 15.46 seconds for CPU capture, 6.29 seconds for Blender retargeting, FBX and rendering, and 0.41 seconds for alpha encoding. A separate render sampled Blender at 289.4 MiB peak observed dedicated GPU memory across three Windows counter samples. This is a lower-bound observation for the lightweight sample. The installed MediaPipe Windows wheel explicitly disabled its GPU delegate. Next evaluate a GPU-capable capture backend, moving-camera and occlusion recovery, and stronger wide-shot recall before extending the verified cast.

## v0.4.20 - Large view for Project Media

Added a maximized import browser with image and Windows Shell thumbnails, source preview, playback and seeking. Closing the browser returns the selection to Project Media. Files without a thumbnail use a generic file icon. Changed the editor entry point, import browser and Windows build configuration. All 22 local Windows tests passed, including opening the large view from Project Media, displaying a decoded thumbnail, switching images and preserving the project. Next run the Windows release checks and verify the updater package.

## v0.4.20 publication and v0.4.21 group scaling

Verified the published v0.4.20 Large view installer through the stable updater, including its manifest, checksum and downloaded installer.

Updated Project Canvas to apply the chosen foreground size across selected video and image clips, with a mixed-value state that preserves individual sizes until a value is chosen. Resizing in the preview applies the same absolute scale to each selected visual clip at the corresponding clip-local time. For animated clips a preview edit updates or inserts a scale key at that time. The inspector propagates base scale edits to selected visual clips while retaining their individual placement. Group edits preserve selection and use one undo step. Added a native regression test for Select All, partial selections, mixed sizes, audio, titles, animated overlays, group preview/inspector resizing and undo/redo. All 23 Windows tests passed locally. Next verify the stable updater release.
Published v0.4.21 after both PR checks and the stable Windows build passed. Verified the public installer (33,085,233 bytes), checksum, stable manifest URLs and download through the existing updater using an isolated cache. Next collect feedback on the multi-selection editing workflow.

## Motion graphics milestone 1 — direct keyframe graph editing

Started the native compositing roadmap. Audited the latest development checkpoint in an isolated worktree because DevCore's registered checkout was behind and contained a local AGENTS change. DevCore researcher chat 20 (qwen3.5:9b) returned a source map based on old project memory, including unrelated render experiments; rejected the map and checked the actual origin/development code. DevCore symbol investigation identified both transformAt implementations; direct source inspection confirmed the linear FFmpeg ramp and current graph table.

Added direct time/value dragging to the existing transform graph, with nearest-point selection, bounds and unique ordered key times. The existing numeric table remains available. Changes use the existing undoable project transaction and shared renderer. Verified key movement changes interpolated scale, then Undo restores the original project. Local MSVC build and all 23 CTest cases passed in 23.48 seconds. Easing/tangent controls, hierarchy, nested compositions, vector layers and related features are still separate milestones.

Next verify v0.4.22 through the normal Windows build and stable updater.
Published v0.4.22 after both PR Windows checks and the stable installer build passed. Verified installer (33,087,394 bytes), SHA-256 and both manifest URLs, and downloaded it through the existing updater in an isolated cache. Next implement and test segment easing.

## v0.5.0 integrated motion graphics workspace

Composition Studio stores editable shape, text, image and particle layers with parent IDs, nested timing, transforms, mask keys, effects and local AI generation. The same native renderer previews and exports transparent MOV snapshots. Graph easing preserves cubic interpolation through save and trim. 3D Studio adds camera, lighting and explicit bone key corrections to its existing Blender backend.

Verified all 27 Windows tests. The original vector rig example exported 180 decoded ARGB frames at 1280x720 for six seconds in 2.57 seconds. Blender 5.3 reopened a two-performer scene with animated camera, orthographic zoom, area light and Hips quaternion correction; rendered a lit transparent frame. Local qwen3.5:2b produced validated editable JSON in 11.65 seconds, but returned a rectangle instead of a requested ring. DevCore chat 21 proposed indexing an outdated checkout and was rejected. QA chat 22 could not start because Ollama already had an active model; direct testing provided verification.

Remaining work: visual roto/path and bone controls, automatic rotoscoping, general expressions, timeline-native nested compositions and integrated 3D scene editing. Current timeline clips are rendered snapshots of saved composition source. Next run stable release CI and updater verification.

## v0.5.0 publication and v0.5.1 visual mask editing

v0.5.0 stable Windows build and updater verification passed. Installer 33,143,046 bytes, SHA-256 verified with both manifests and isolated updater download. Independent decode of the six-second original composition at 1.1 seconds matched the native preview RGBA byte-for-byte.

Composition Studio now displays editable vertices for vector polygons and masks. Create polygon mask adds a starting contour, dragging a mask vertex saves a key in the layer's remapped local time, and existing keys remain editable. Shape vertices edit the vector path directly. The editor and renderer now share the layer transform; nested keyframe insertion also uses the correct local clock. Native pointer-event regression covers selecting a layer, creating a mask, dragging a point, saving/reopening and Undo/Redo. Additional deterministic pixels check transformed parents and animated masks. DevCore QA chat 23 qwen3.5:2b suggested coordinate mapping and persistence checks; independently implemented and verified the checks. No worker patch was applied.
Published v0.5.1 after both Windows PR checks and the stable build passed. Verified installer size 33,152,905 bytes, SHA-256, both manifest URLs and existing updater download. First isolated download timed out, second fresh-cache attempt succeeded. All 27 local tests passed. Next address live nested timeline composition rendering.

## 0.6.0 Montage Replicator

Windows build passed all 27 existing CTest checks. Two new signal tests passed. The local Furina run used clean replacement plates and completed two native exports. The selected preview matched 14 of 14 detected reference cuts within two frames and had 13 additional detected cut points.

### Installed release verification for 0.7.0

Both Windows checks passed on PR 26. Stable release run 51185591545 succeeded. The published installer matched the updater manifest and checksum file. The installed 0.7.0 executable passed the hidden MMD integration test using a local Qt offscreen plugin. The test imported an authored VMD, baked 303 rigid bodies on a PMX model, rendered 30 ProRes 4444 frames at 60 fps, inserted the clip and verified undo. A separate authored body and camera VMD with an original PMX stage rendered 494 frames at 1440 by 1080. The saved CAI project reopened and produced a 494-frame timeline preview. Video capture remains experimental on inversions and occluded poses. PMD is still unverified. DevCore QA was offline, so local specialist implementation and direct checks supplied the results.

## 0.7.1 Reference pose review

Added optional RTMW 2D review for ranges up to 20 seconds in MMD Studio. Results include an inspection sheet, timestamps and editable JSON data. Local test on a stylized 3.2-second excerpt found confident body candidates on 10 of 24 samples. Motion conversion remains on the existing capture path. Manual pose correction, Kimodo, and temporal tracking remain open.

## 0.7.2 Shot-range capture

MMD Studio can capture only the selected shot. It extracts a lossless video segment, preserves aligned reference audio, and shows a warning for sparse capture. Large RTMW is an optional inspection model alongside the lightweight pack. Larger-model confidence still needs visual review. It returned false positives on an empty frame during the local anime test.

Local Windows suite passed all 27 tests. The end-to-end rig test rendered a 48-frame 60 fps shot with 0.800 seconds of AAC audio matching the video duration. Pose coverage was only 17 percent on the isolated anime shot. The original compressed source yielded no usable performer in that range, which the worker reported before rendering. TAPIR and BootsTAPIR stayed experimental after their seeded points lost visibility on the fast movement.

### Installed verification for 0.7.2

The stable Windows workflow passed. The installer matched the updater manifest and checksum file. Installed 0.7.2 passed the startup smoke test and the MMD integration test. The latter loaded a VMD retarget of a bundled SOMA sample, rendered 30 ProRes 4444 frames at 60 fps, inserted the result on the timeline, and verified undo. The isolated Kimodo build and BVH conversion work on Windows. New generation still requires authorized text-encoder access.

## 0.7.3 Quality Lab export safeguards

- Updated the native controls, Studio Tools, embedded worker, resource list and parity harness. Explicit Fluid Motion uses native samples and Lanczos. Conflicting restored settings keep frame generation, upscaling, FPS and quality and switch to Temporal mix. The pinned renderer is unchanged.
- Check the output folder before preparing the timeline and before encoding. Create missing parents again at delivery. Preserve atomic file replacement, cancellation and existing outputs on failure. Check original project media as well as temporary inputs.
- Local Windows validation passed all 28 CTest cases, eight Python regression cases and the edited timeline integration test. The latter refused the source path and rendered the title and canvas into a new nested folder. Added settings and worker tests to the build. A native Windows run was used for graphics and font tests.
- On a synthetic 30 FPS clip, the previous worker reproduced the incompatible settings failure at 0% and missing folder failure at 99%. The updated worker completed both in one job using RIFE v4.6 and NVENC. All 59 decoded frames at 60 FPS matched the explicit Temporal mix control. This checks parity, not exact duration preservation.
- Recorded the separate speed ramp and interpolation discovery issue in ROADMAP.md. With a 60 FPS moving pattern at 20% speed, the bundled filter sequence produced 296 distinct frames out of 300 with clip interpolation, compared with 60 without it. No timing behavior changed.
- Reviewed the changes for private paths, media, credentials and weights. Only source, tests, workflow and documentation are included.

### 0.7.3 release verification

PR #29 and the stable Windows workflow passed, including clean installation and upgrade. A transient HTTP 503 fetching a required license cleared on retry with all checks intact. An isolated build of the 0.7.2 updater found v0.7.3 and verified the 33,241,598-byte installer. The latest download manifest, GitHub release digest, checksum file and local SHA-256 all matched. The verification stopped before installation to preserve ongoing editing.

A separate synthetic test saved and reloaded four source-time velocity points, held 20% speed for one timeline second and returned to normal speed. CAI rendered both the preview and final export at 60 FPS with 114 frames each. Next address the speed search and graph usability work in ROADMAP.md. Consider retrying transient license download failures during packaging.

### Local speed sections and selection interpolation · development checkpoint

- The previous six editor checks passed while a new reproduction starting at source 1.203 s landed at 2.223 s after 60 right-arrow steps at 60 fps. The ruler and time field now accumulate frame intervals from the original position. They reach 2.203 s and return without drift at 24, 25, 30, 50, 60 and 120 fps, including a manual 1 ms offset.
- The graph accepts timed sections with eased shoulders and keeps existing points elsewhere. The constant-speed dialog hands off its uncommitted settings. Graph undo includes interpolation. The source pane caches up to 20 thumbnails per dialog, with size and timestamp invalidation. Search and both speed menus expose a separate selection action. The mixed-selection test focuses a title, expands linked audio, changes only adjacent videos and verifies selection, one undo and redo.
- The existing clip renderer, project format and 24-point limit remain in use. The implementation is in main, catalog_search, retime and speed_ramp. See the [editing guide](docs/PRECISION_EDITING.md#slowing-just-part-of-a-shot). The tests are in retime_edit_test and velocity_seek_test.
- Windows Release, offscreen Qt. All 22 editor regressions passed, plus velocity-audio and vector-clock. To reproduce the focused checks, run CTest for editing-controls, retime-editing and velocity-seek. Set CAZY_TEST_SCREENSHOTS to a fresh writable directory to capture the dialog images and generated marker videos. No user media or runtime dependencies were added.
- Both 25-to-60 fps marker exports decoded to 172 frames after project reload. The 400 ms section at 20% lasted 120 output frames. Every native frame selected the expected marker. Optical flow gave 51 distinct rounded marker positions versus 10 native during the hold. Independent measurement gave 0.483 px versus 2.752 px RMS error there. Four independent range requests covering 37 frames agreed with the optical flow export within 1 px. These are measurements of a translating bar. Real-world occlusion quality and RIFE inference still need separate review before release.

### Accurate clip gain and visible transients · development checkpoint

- A new regression exposed three missing 16 ms gain dips in the full export and inconsistent audio in the rendered range. The waveform also measured zero for both opposite-phase stereo and a high-frequency pulse. The original point table reused an occupied end time after the second addition.
- The clip gain dialog now includes a zoomable playback-time graph, source-time fields, all-points table, timed dips and boosts, local undo, reset, and a compact layout. The host commits only gain points on the linked audio or embedded sound. The waveform worker reads channel peaks before reducing resolution, with cancellation and a deadline. Gain interpolation uses sample indices after trim and stretch, with a fixed-gain fast path for constant ranges. No project migration is required.
- The new audio-automation CTest runs on generated pulses. Put the supported Rubber Band executable on PATH to include variable-speed delivery. A new CAZY_TEST_SCREENSHOTS directory retains small diagnostic files. Windows Release checks covered drag undo, reset, repeated table insertion, a 490 × 440 dialog, source timing, muted and restored levels, normal and 0.5× speed, a continuous ramp, independent preview ranges and a 400 ms linked transition. These are decoded-file measurements. Speaker output was left silent.
- The raw 32-key stress test matched 96,000 stereo values within half a 16-bit unit. An independent AAC inspection of 72 edges measured errors up to 0.125 ms and maximum preview-to-export disagreement of 0.146 ms. A mute produced digital silence and restoring a 42.3% level produced 42.24% RMS relative to the original. The waveform read 0.60 and 0.40 peaks as authored. The linked transition had up to 0.00232 absolute RMS error across its sampled windows.
- See [the editing steps](docs/PRECISION_EDITING.md#making-room-for-an-impact-or-a-line-of-dialogue) and [filter costs](THIRD_PARTY_CATALOG.md#clip-gain-and-source-peaks). Changes are isolated to audio_envelope, gain_dialog, audio_waveform, the existing audio gain command and export filter, tests and build registration. Next check long multichannel inputs. This is a local development build.

### Master mute and embedded sound during relinking · development checkpoint

- The original export failed a muted-master ramp when Rubber Band was unavailable even though track mute worked. VideoExport now checks master gain at both audio preparation and mixing. A generated moving marker with stereo pulses rendered 92 matching video frames through both mute paths, and each decoded to 73,728 silent stereo samples per channel including AAC padding. The audible ramp keeps its original dependency check.
- RelinkUse now records the latest potentially audible embedded source time separately from required audio-track use. A 1.2 s video replacement with missing audio or a 0.4 s audio stream previously passed without warning. Both now reach **Keep cuts** confirmation. Intentional clip mute and detached picture use remain valid. Legacy clips can lack stream provenance, so the warning distinguishes possible embedded sound from an actual edited envelope. An explicit audio-only event still rejects a file without audio.
- Regression paths are in audio-automation and project-safety. See the [audio guide](docs/PRECISION_EDITING.md#making-room-for-an-impact-or-a-line-of-dialogue). The changes leave project storage and media untouched.

### Audio mixer audition · development checkpoint

- Changing Master to 42% in a group containing a title, video and linked audio previously left zero of three selected. Studio now keeps all three through apply, undo and redo. The editing-controls test also delivers a concurrent title edit, track count change or focus change during the modal event loop. None is overwritten.
- MixerDialog keeps controls private until OK. **Hear draft mix** pauses the monitor and routes enabled sound to distinct temporary audio buses in the existing exporter. It keeps gain curves, time stretching, track effects and master limiting, excludes detached picture audio, and needs no visual effects runtime. Revert, cancellation, new edits and changed sources invalidate in-flight work or cached results. **Play / pause monitor** retains normal playback.
- In audio-automation, a 350–1600 ms excerpt of mixed synthetic stereo pulses prepared in 372–480 ms in three isolated runs. All 60,416 decoded PCM frames including AAC padding matched a separate movie export exactly in the measured comparison. Using the original faders changed the maximum windowed RMS by 0.06839. Qt decoded into its audio buffer and meter with no physical speakers attached. Tests also cover a full 4 s limit, 16+16 tracks, natural completion, tampered cache and end-of-timeline replay.
- Windows offscreen build passed 30/30 editing, audio, timing, recovery and preview cases plus a 150% scaling rerun of audio-automation. The 466 × 336 logical pixel layout fits the normal 2+2 channels. See [mixer instructions](docs/PRECISION_EDITING.md#hearing-a-mix-before-applying-it). Next verify a physical output device during interactive QA and compare long compressor tails with a full render. No public release built here.

### Q/W ripple trim · development checkpoint

- The Edit menu previously offered only a numeric end adjustment at unity speed. Studio now invokes ripple_trim.cpp from the timeline, command search or Edit menu. It reuses splitParts, the project frame grid and exact audio-section indexing. It checks all selected edges, linked clocks, existing overlaps, later cuts and virtual source origins before committing one undo step. Unselected tracks stay in place.
- editor-shortcuts exercises actual Q/W events, held keys, mixed selection, undo, redo and literal typing in search, command and title fields. ripple-playhead checks 294 first, middle and last frame edits across seven project rates and seven speed maps. A synthetic 8,000-event sequence shifted 7,998 later events in 12.26 ms in one measured run, excluding UI drawing and decoding.
- Reopened linked projects at 24, 30, 60 and 120 fps kept all 468 expected frame numbers after Q and W. Across 129 sounding stereo windows, the largest measured RMS difference was 0.000964. The [instructions](docs/PRECISION_EDITING.md#ripple-trim-at-the-playhead) cover track scope and safety limits.
- Outstanding stress case found separately during review. A variable-rate source previously trimmed at an off-grid position yielded three neighboring source samples out of 43 on Q. Next compare the shared ramp seek path against native time-base correction and verify pause, flow, retime and full-render consistency before release.

### Fractional native ramp seek · follow-up

- Fixed the preceding stress case. Demuxer seeks snapped to the input clock while the nonlinear mapping retained the exact fractional time. Native ramp renders and vector pre-processing now seek on the stream grid and restore the missing fraction before the velocity filter. No project schema changes.
- The same off-grid Q trim now keeps 43 of 43 source codes, up from 40. All 218 retained codes match across Q/W after previous trims at half rate, nonlinear and unity. The 12-case clock group and velocity-audio passed. The separate crop-clock check completed its CPU stages and skipped native OpenGL under offscreen Qt.
- An initial broader fix changed five settled Optical flow samples in a ramp. Scope was narrowed to preserve the existing interpolation cadence. In the final 19-case paired paused_flow_benchmark run, both builds matched exactly on 221 first pictures, 221 settled pictures and 3,757 movie frames. Time to settled frame measured 397.79 and 304.45 ms median on 130 control and optimized targets respectively. Those times include the previously integrated paused-flow optimization. Retain the paired harness when changing sample clocks.
