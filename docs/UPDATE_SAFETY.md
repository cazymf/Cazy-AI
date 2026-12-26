# Update handoff safety

## 2026-12-26 · Windows editor

The editor owns consent and exit. Setup starts only after the user agrees to install,
the timeline and Fight Studio both allow the operation, and a final check confirms
that no foreground job or modal dialog blocks exit. The editor checks again after
each prompt because a job can start while a dialog is open. Declining or cancelling
leaves the application open. After the blocking job finishes, retry from **Help >
Check for updates**.

The existing installer verification, backup and destination logic still runs.
A failed launch keeps unsaved recovery data available. Explicit saves remain in
effect. A successful launch retires the approved recovery entries and exits the
event loop once, avoiding a second round of save prompts after Setup has started.
The regular window-close flow remains independent.

### Verification

Run from a Windows build directory with tests enabled and Qt on the path.

```powershell
$env:QT_QPA_PLATFORM = 'offscreen'
ctest -R '^update-safety$' --repeat until-fail:5 --output-on-failure
ctest -R '^(project-recovery|project-safety|inspector-draft|fight-studio)$' --output-on-failure
```

The update test uses isolated INI settings, a temporary project and a recovered
fight plan. It clicks real modal buttons and counts requests to a simulated
launcher. It covers reentry, active jobs, jobs starting during each prompt,
decline, both editors' cancel paths, failed handoff, explicit save, successful
handoff and recovery cleanup. It makes no network request or installer launch.

On the local Windows build based on `469910a`, all five consecutive update
runs passed in 1.91 s total. The four related checks passed in 9.09 s total.
These checks cover application behavior up to the installer handoff. They do
not certify an installer package or retrofit an older installed client.

## 2026-12-26 · Protect edits during rollback

Keep a copy of the original project when testing a newer editor. The v0.8.1
reader used to accept a development project with timeline markers, an embedded
finishing recipe and trimmed title timing. Resaving it in v0.8.1 silently erased
all three. CAI now saves schema 5 whenever any of these edits are present. This
lets the older reader refuse the project before edits can be lost. Open those
files with a current editor. Never lower the schema number by hand.

Projects without these additions stay at schema 4. This includes ordinary title
reveals and edits after all three additions have been removed. Either a retained
reveal duration alone or a retained duration with elapsed time needs schema 5.
An advance without a positive duration is invalid. The current reader still
accepts earlier schema 4 development drafts containing the newer fields and
protects them on the next save.

The project writer is shared by manual saves, automatic recovery and highlight
validation. The Director and montage integration load ordinary CAI projects
through the same reader. The Edit DNA compiler still emits schema 4 because its
output uses compatible fields.

### Cross-version checks

A private offline Windows test linked the actual v0.8.1 and development
project readers and writers in separate processes. A four-clip, seven-track
1440p60 project used a Unicode media path and title, linked speed ramps,
gain keys, a muted track, transform animation and Director history. Saving
in v0.8.1, loading and saving a copy in development, then reopening that
copy in v0.8.1 preserved every modeled field. SHA-256 checks confirmed that
the original projects, test media and both isolated INI settings files were
unchanged. This covered the stable and experimental namespaces using synthetic
settings. No live user settings or project files were used.

Across 12 combinations of markers, finishing settings and reveal timing,
v0.8.1 could edit the plain copy and refused all 11 protected copies. A
separate offline check of the v0.8.1 and development metadata parsers passed
11 cases including a synthetic valid v0.9.0 entry, fallback, stale versions,
wrong channel and invalid installer attributes. These tests made no network or
installer calls.

For ongoing regression checks, run the following from the Windows build
directory with both application and creative test targets built.

```powershell
$env:QT_QPA_PLATFORM = 'offscreen'
ctest -R '^(project-schema|update-safety|project-safety|project-recovery|finishing-presets|inspector-draft|timeline-integrity|timeline-highlights)$' --output-on-failure
```

The project schema test exercises the 12 combinations, pre-guard drafts,
removal of new fields, invalid timing and refusal of unknown future schemas.
The update safety test reloads an actual recovery file with a marked range.
All eight tests passed in 6.72 s on the local Windows build.

## Processor compatibility

Leave **Settings > Processor compatibility** on the Windows default for normal editing. If independent diagnostics repeatedly associate a fault with a specific logical processor, the setting can exclude that one index for Cazy AI. Use the logical processor number from Windows. Save your projects and restart Cazy AI for changes to take effect.

The setting can only narrow the current process mask. Child tools normally inherit the restriction. Existing process limits remain in place. No services, firmware, power plans or system-wide settings change. There is no automatic fault detection. An exclusion is a temporary workaround. Seek system support for recurring faults outside the editor.

Use **Use all processors allowed by Windows** to clear the preference, or reset the processor, RAM and storage group under **Settings > Reset to defaults**. Relaunch from Windows to regain the default. An unavailable selection, a change in the system mask or multiple processor groups leaves the existing scheduling in place. Check the number again after hardware or firmware changes, even if the processor count is unchanged.
