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
  The updater offer belongs to `StreamUpdate.exe`, has Windows title
  `LiveUpdate`, and exposes a unique Cancel button plus the offer text and
  Update Now control. A guarded live test recognized these and closed the offer.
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
  live OCR prototype identified `Settings` twice in the popup and a guarded click
  opened the Settings dialog. Launching a Wine helper after the popup opened
  coincided with the popup closing; starting the helper in advance allowed the
  popup to remain visible and the hit test to pass. This was one successful live
  test, not proof across all version 6 releases or languages. The implementation
  must recheck popup visibility, process, geometry and hit target, and verify the
  resulting dialog; reject ambiguous or obstructed targets. A separate shape
  prototype recognized the three-bar menu icon live among five title-bar buttons,
  without relying on their order. Clicking that icon automatically remains untested.
- First-install detection did not recognize the running application during its
  ten-minute wait. Before the user advanced past the prompts, process inspection
  found the installed executable on disk but the Linux process-name check did not
  identify a matching StreamFab64 process by argv[0]. The Windows-side inspector
  nevertheless identified the welcome window as belonging to StreamFab. A later
  read-only check found that process with an empty argv[0], both install flags,
  and the exact installed StreamFab64.exe mapped from the Wine prefix. Detection
  now accepts that combination without relying on an executable hash.
  The first integrated E2E-13 attempt identified version 6 and locked viewer
  input, but stopped on a temporary unowned `Qt5QWindow` splash before the
  welcome screen appeared. The guard sent no click and input was restored.
  Navigation now rediscovers windows after this explicit no-click result; it also
  retries known no-click results when a prompt is replaced or covered, while
  treating an uncertain click outcome as a failure. A fresh test is required.
  A subsequent E2E-13 navigation probe dismissed the updater and both prompts;
  the previous attempt's folder warning overlapped the title-bar controls, so
  the X11 guard correctly stopped. After that warning was dismissed, a second
  probe reached Settings and docked the tray. Setup notices now support a
  temporary control-area reservation and normally return to the upper right;
  the reservation still needs verification in a fresh integrated test.
  E2E-14 completed the version 6 folder flow and independently verified both
  destinations and `OpenFolderAfterFinish=false`; viewer input was restored.
  The 30-second restart countdown completed, but cleanup detected update activity
  and canceled the restart. Two StreamUpdate processes were subsequently found;
  one started in the same second as the canceled cleanup and another ten seconds
  later. Their exact relationship to Wine session exit is not established. The
  RAM optimization therefore remains unverified in this fresh install.
  E2E-15 repeated the successful folder setup and identified the failure more
  precisely: the updater was detected after `wineboot -e` requested Wine session
  exit, so the safety gate canceled restart. This proves ordering, not that the
  exit request caused updater creation. Wine 11.23's `wineboot -e` subsequently
  processes normal startup entries unless shutdown-only is requested; version 6
  cleanup now uses `-e -s` to avoid that extra startup while retaining both updater
  checks. A controlled startup-entry fixture confirmed that `wineboot -e` runs
  a test Run entry and `wineboot -e -s` does not. E2E-17 then completed the
  version 6 setup, restored viewer input, saved the expected settings, and
  performed exactly one automatic Docker restart. The restarted container logged
  memory optimization enabled; the helper was mapped and one observed process
  had the cached browser text mapped. This does not measure RAM savings.
  A rectangular shadow appeared behind
  the main window; the user reports that clicking the desktop clears it. Its
  source and relationship, if any, to shutdown remain unverified. Read-only X11
  scans before and after the desktop click showed the same two visible main-sized
  Wine windows at the same geometry; no separate short or large underlying Wine
  window was found. The comparison does not distinguish repaint from stacking.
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
  In E2E-12, starting the existing tray-only watcher with version 6 Settings open
  left that dialog visible and placed the actual tray host in the bottom bar
  (`tray count=1`, `styled=1`, host rectangle 1892,1032–1920,1080). The version
  6 flow requests the watcher before changing folder settings; the isolated
  watcher respects disabled recovery controls and virtual desktops. The version 6
  navigation and first-install dispatch passed the E2E-17 fresh-install setup
  and restart. Verify native tray interaction throughout setup and after restart.
  The user also observed a tutorial briefly appearing over the app when
  maximizing; whether this is a stacking or repaint issue is not yet established.
  In the subsequent E2E-13 navigation probe, the tutorial remained visible for
  approximately a minute and the tray had not yet docked; that probe started its
  watcher only after opening Settings. The version 6 state machine now requests
  the watcher when an authorization candidate appears, before advancing to the main UI.
  In E2E-16 the tutorial visibly covered the menu while an updater Cancel action
  repeatedly failed its window hit test; setup timed out before reaching the menu.
  Determine the actual overlapping window and test explicit tutorial handling.
  The revised updater action sent Cancel after bringing the verified updater
  forward; subsequent window discovery found no updater. A fresh viewer later
  showed the home page without a tutorial, but the transition was not observed;
  this does not establish that the tutorial was deliberately dismissed.
  A restart-pending notice also appeared while folder setup was still running;
  the notice now waits while the setup worker is active. The long-running
  overlap case still needs a live verification.
  After the E2E-17 restart, the version 6 trial home window maximized and
  restored; Recover Windows returned it after minimization, with content visible.
  The user subsequently confirmed that version 7's maximize-window behavior
  works as expected in version 6.
  Other recovery cases, including off-screen windows, remain to be tested.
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
