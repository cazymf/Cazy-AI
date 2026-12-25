---
name: cazy-ai-editor
description: Reproduce and verify CAZY AI timeline, speed, proxy playback, title, effect, color or render defects in this checkout. Use for CAI editor changes that can diverge between preview, saved project and final media.
---

# Compare the edit against the exported picture

1. Read the nearest AGENTS.md, current development log and [editing guide](../../../docs/PRECISION_EDITING.md). Check the branch, staged work and [regression ledger](../../../docs/EDITOR_QA_080.md). Preserve unrelated edits. Work on a copy of any user project. Prefer a small generated fixture with independent markers.
2. Name the first failing stage. Compare the source timestamps and clip trim with timeline time, local source mapping, view scaling, the actual render graph and the final encoder. Reopen a saved project and compare the same frame in the paused viewer and decoded output. Check an unaffected frame and one immediately outside the edit. An export of unedited source can have the correct metadata.
3. Use the repository's CMake build and the CTest names below. Run from a fresh build folder with the intended Qt tools and FFmpeg first on PATH. Use `ctest --test-dir <build> --output-on-failure -R 'trim-phase|velocity-seek'` to focus on two checks. Run the complete suite before a release. Record missing hardware, unavailable optional runtimes and skipped tests separately.

| Symptom | First checks | Independent evidence |
| --- | --- | --- |
| Playback flashes or advances on pause | preview-proxy, preview-cache, editor-workspace | Step a numbered frame in both directions, replace media at the same path and seek repeatedly. |
| Burst, trim or sync | retime-editing, trim-phase, velocity-audio, velocity-seek, split-clock | Use a moving marker and timed clicks. Count decoded frames. At 0.20× a half-second constant-speed segment occupies 2.5 seconds. For ramps, integrate the reciprocal speed across source time. |
| A filter shows up in only one path | effect-stack, paste-attributes, gpu-stack, clip-rife-radial | Measure the edited area and a control region. Inspect a full sequence for unexpected repeats. Bypass and restore the layer. |
| Tone or titles change | hdr-delivery, color-key, title-editor, title-timing | Decode tagged calibration patches. Compare sample values and stream tags separately. Verify title bounds, timing and saved keys. |
| Accidental edits | canvas-selection, editor-shortcuts, project-recovery | Check one and many selections, linked audio, cancel, undo, redo and save/reopen. |

4. Keep a failing example, repair its cause, then rerun the same checks on clean sources. If a hardware path falls back, identify which path actually ran. Inspect output visually at real speed and by frame. Describe any discrepancy, test environment and remaining uncertainty. Exclude fixtures, credentials, machine paths and private reports from Git.
