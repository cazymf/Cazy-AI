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
