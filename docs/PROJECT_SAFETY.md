# Saving, recovering and relinking a CAI project

### Expected behavior

- **Save** writes normally when the open project is unchanged on disk. If the file has changed externally, been moved or disappeared, CAI preserves the current edits and offers **Save a copy** or **Cancel**. Save to a different name to keep both versions. If a folder is missing or permissions prevent staging the new file, use **Save As** to choose another location.
- **Save As** confirms an existing destination after applying the file extension. CAI checks the destination again after confirmation. A concurrent replacement cancels the overwrite and prompts for a separate copy.
- **Open** validates the requested file before asking what to do with unsaved edits. If a dialog intervenes, CAI reads the selection again before switching. If the new version cannot be opened, the previous project stays open.
- **Recover autosaved project** opens the recovery file as unsaved work without binding subsequent saves to the original. Save this version under a separate name. Autosave is periodic. An abrupt shutdown can still lose changes since the last valid snapshot.
- **Relink missing media** skips originals that still have a usable managed copy. The prompt for unavailable files includes the original folder to distinguish identical filenames. Cancel leaves the project unchanged.

### Boundaries

CAI compares the bytes it read or wrote with the current file immediately before committing a staged save. Each open document and active autosave retains one shared buffer in memory, bounded by the existing 16 MB project limit. CAI stores no additional project files or private paths in preferences for this check. Undo and redo do not restore file ownership. Recovery cleanup also checks the file length, modification time, link status and contents.

This is an optimistic conflict check. It does not lock other applications out of the project. A writer racing the final comparison and rename can still win. Saving to slow or network storage can take longer than the local measurements below. Back up important work separately.

The project format has not changed. Absent legacy fields still use their original defaults. Invalid types for known settings such as speed, volume, transforms, keyframes and titles now fail to load instead of silently discarding those edits. Keep the original file and use a valid recovery copy or correct the reported field in a separate copy.

### Verification

Run the Release build's `project-safety`, `project-recovery`, `inspector-draft` and `relocated-storage` CTest cases with Qt's offscreen platform. Use a temporary work area for manual checks. Keep test media and project histories separate from real projects.

1. Open a project, change a title and wait for autosave. Replace the autosave with another valid project of the same byte length and modification time. Undo the first change. The replacement must survive.
2. Edit a project in one window. Replace its on-disk contents from another writer, then save in the first window. Cancel, verify the unsaved edits and recovery, then save a copy under a new Unicode filename. Reopen both.
3. Change a target during the Save As replacement prompt. Repeat with an Open target during the unsaved-work question, first with a valid replacement and then with a truncated file.
4. With only a temporary project open, wait for a complete recovery file, interrupt the test process, then recover from a separate launch. Verify the original remains intact.
5. Add two offline media paths with identical basenames. Make a managed copy available for exactly one source. Only the other path should need relinking.

The local Windows run passed 14 focused native tests. A separate offscreen Studio harness also passed the dialog races, conflict cancellation and copy, late Director reply, moved file, blocked folder, locked file, equal-metadata replacement, Unicode paths, schema 1–4 round trips, unsupported schema refusal, 13 malformed settings and mixed-cache checks. The recovery timer wrote a complete copy after 15.02 seconds. A second process reopened the edit and saved it separately.

Median local save times for synthetic caption projects, alternating ordinary and protected writes in the same build, were as follows. The timings cover serialization and file publication. They exclude the file picker and initial open.

| Captions | Attempts per mode | Ordinary save | Protected save |
| ---: | ---: | ---: | ---: |
| 25 | 35 | 6.77 ms | 6.91 ms |
| 200 | 21 | 10.87 ms | 11.11 ms |
| 1,500 | 11 | 37.68 ms | 38.62 ms |
