# StreamFab major-version compatibility checklist

This checklist records differences found by the 6.1.2.5 fresh-install test on
2026-12-07, to guide version 6 automation and a future major-version review.
The observations do not predict what version 8 will do.

## Observed in the 6.1.2.5 test

- The initial activation and authorization-status screens use different layouts
  from version 7. An update offer appeared above the first screen; its Cancel
  button retained 6.1.2.5. The first screen had not been dismissed automatically.
  On E2E-12 a bounded accessibility scan found exactly one button named `Try`
  on the visible welcome window. Enabled and invoke accessibility properties
  returned `E_NOTIMPL`; safe action handling still needs to be tested. After
  `Try`, the authorization window was a visible owned Qt5 window over a hidden
  main window; a full scan found one `Start` button among 132 nodes. The same
  accessibility properties returned `E_NOTIMPL` there as well.
- The main window layout and settings access differ. Version 6 opens Settings
  from the upper-right menu. Its General page contains `Use documents directory`,
  `Use drive with most free space`, `Customized directory`, Log, Temp and Output
  Directory fields, the folder-opening checkbox and OK/Cancel buttons. On the
  observed fresh profile the document-directory option and folder-opening checkbox
  were selected, and both directory fields showed the same defaults as version 7.
  The user reports the folder picker can be opened without first selecting
  `Customized directory`. The Temp picker was a standard Wine dialog owned by
  the Settings window, and the existing read-only picker check found it when
  given that owner. A guarded test selected `E:\StreamFab` without saving the
  Settings dialog. A separate version 6 prototype uniquely found the Temp and
  Output buttons, folder-opening checkbox and OK; its Output action opened the
  picker after the Temp field changed. The saved INI had the original two paths
  and no `OpenFolderAfterFinish` key before those unsaved changes.
- Selecting both folders, unchecking the folder-opening option and pressing OK
  saved `E:/StreamFab`, `D:/Downloads` and `OpenFolderAfterFinish=false` in one
  operation. A full home-window accessibility scan found five unnamed title-bar
  buttons but hit its time limit; it does not establish a unique menu selector.
  The open version 6 Qt5 popup exposed no children through either UI Automation
  or MSAA in a background read-only scan. Menu navigation therefore needs a
  runtime-validated fallback, an independently verified Settings dialog, and a
  safe stop if the controls or layout cannot be identified. The version 6 path
  must not be restricted to an exact application build or executable hash. A
  local OCR experiment identified `Settings` in a supplied screenshot, including
  a crop painted into a disposable X11 desktop. Live popup capture, accuracy,
  focus and post-click verification are still untested. A separate shape
  prototype recognizes the observed three-bar menu icon among the five observed
  title-bar buttons, without relying on their order; live detection is pending.
- First-install detection did not recognize the running application during its
  ten-minute wait. Before the user advanced past the prompts, process inspection
  found the installed executable on disk but the Linux process-name check did not
  identify a matching StreamFab64 process. The Windows-side inspector nevertheless
  identified the welcome window as belonging to StreamFab. The precise handoff
  and launch arguments remain unconfirmed.
- The generic ten-minute notice appeared, followed by the folder-setup failure
  notice. Both occupied the same corner and alternately raised themselves. The
  failure notice did not identify the installed major version in this initial
  timeout path. After a manual container restart, the folder-setup warning did
  identify version 6 as untested. A direct file-metadata lookup returned major
  version 6 without a window handle. A fresh E2E-12 run displayed the revised
  initial-timeout folder warning with major version 6 and a Dismiss button.
- The browser-memory optimization was deferred on first install. After restart,
  its helper loaded in all ten observed StreamFab/QCef processes, and seven had
  the shared browser cache mapped. This verifies use of the mapping in those
  processes, not an exact amount of memory saved or every browser workload.
- During the failed initial setup the tray host remained at the upper left.
  The user also observed a tutorial briefly appearing over the app when
  maximizing; whether this is a stacking or repaint issue is not yet established.
  Version 6 maximize, restore and window-recovery behavior remain to be tested.
  The existing hidden-to-tray restore callback explicitly matches Qt 6 classes;
  version 6's Qt 5 tray path requires independent verification.

## Review when a new major release arrives

1. In an isolated installation, record the installed executable name, location,
   version and process launch arguments. Check installer handoff and timing before
   changing first-install detection or the restart gate.
2. Check the welcome, activation, authorization, update and news windows, including
   their order, labels and which process owns them. Ensure unexpected windows stop
   automation safely and viewer input is restored. Check tutorial windows for
   stacking and repaint issues, including while maximizing and restoring.
3. Check how settings open, the storage page's accessibility controls, folder
   pickers, checkbox state, pending changes and Save behavior. Verify saved values
   independently; use full searches when validated shortcuts are unavailable.
   Inspect unnamed title-bar controls and owned dialogs for ambiguity and report
   incomplete accessibility walks rather than assuming a match is unique. Check
   whether opening a picker selects the custom-directory mode, which window owns
   each picker, whether checkbox state is exposed, and whether one save persists
   both folder selections and the folder-opening option.
4. Confirm the unsupported-major warning appears even when first-install process
   detection fails, and that simultaneous notices remain readable. Do not claim a
   version was detected unless it was actually read. Once version 6 is supported,
   test the unknown-major warning with a simulated version 8 rather than treating
   version 6 as unsupported, and keep the supported-major list in sync.
5. Confirm the browser library's PE layout and cache compatibility, then verify
   actual mapped files and memory usage after restart. Unknown layouts must use
   Wine's normal loader. Check the enabled and disabled notice behavior.
6. Verify restart gating, tray docking, maximize/restore, window recovery and
   viewer-input restoration without changing account state or removing an existing
   installation. Check that each version's startup behavior remains independent.
