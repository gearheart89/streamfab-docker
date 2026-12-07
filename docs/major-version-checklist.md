# StreamFab major-version compatibility checklist

This checklist records differences found by the 6.1.2.5 fresh-install test on
2026-12-07, to guide a future major-version review. Version 6 support is not a
current goal; the observations do not predict what version 8 will do.

## Observed in the 6.1.2.5 test

- The initial activation and authorization-status screens use different layouts
  from version 7. An update offer appeared above the first screen; its Cancel
  button retained 6.1.2.5. The first screen had not been dismissed automatically.
- The main window layout and settings access differ. The version 7 bottom-left
  My Account control is absent from the observed version 6 home screen, which
  has menu icons at the upper right. The user reports different settings access;
  the exact navigation, control names and storage paths have not yet been
  inventoried.
- First-install detection did not recognize the running application during its
  ten-minute wait. Before the user advanced past the prompts, process inspection
  found the installed executable on disk but no matching running StreamFab64
  process. The precise handoff and launch arguments remain unconfirmed.
- The generic ten-minute notice appeared, followed by the folder-setup failure
  notice. Both occupied the same corner and alternately raised themselves. The
  failure notice did not identify the installed major version in this initial
  timeout path. After a manual container restart, the folder-setup warning did
  identify version 6 as untested. A direct file-metadata lookup returned major
  version 6 without a window handle; the revised initial-timeout warning still
  needs an end-to-end test.
- The browser-memory optimization was deferred on first install. After restart,
  its helper loaded in all ten observed StreamFab/QCef processes, and seven had
  the shared browser cache mapped. This verifies use of the mapping in those
  processes, not an exact amount of memory saved or every browser workload.

## Review when a new major release arrives

1. In an isolated installation, record the installed executable name, location,
   version and process launch arguments. Check installer handoff and timing before
   changing first-install detection or the restart gate.
2. Check the welcome, activation, authorization, update and news windows, including
   their order, labels and which process owns them. Ensure unexpected windows stop
   automation safely and viewer input is restored.
3. Check how settings open, the storage page's accessibility controls, folder
   pickers, checkbox state, pending changes and Save behavior. Verify saved values
   independently; use full searches when validated shortcuts are unavailable.
4. Confirm the unsupported-major warning appears even when first-install process
   detection fails, and that simultaneous notices remain readable. Do not claim a
   version was detected unless it was actually read.
5. Confirm the browser library's PE layout and cache compatibility, then verify
   actual mapped files and memory usage after restart. Unknown layouts must use
   Wine's normal loader. Check the enabled and disabled notice behavior.
6. Verify restart gating, control recovery and input restoration without changing
   account state or removing an existing installation.
