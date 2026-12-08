# Development conventions

Copyright (c) 2026 GazillaByte. Source code is licensed under MIT.

## Scan data and test fixtures

Commit test source and entirely synthetic fixtures only. Do not copy cartridge captures, chip IDs, cartridge/drive serial numbers, labels, UUIDs, usage history, logs or generated JSON reports into source, documentation or screenshots. Documentation examples must be explicitly synthetic. Inspect source fixture changes and images during review; a file-policy check cannot determine whether arbitrary text or an image contains real cartridge data.

Raw dump formats, generated JSON, local scan/report directories, scan screenshots and `handover.md` are Git-ignored. The user explicitly approved publication of `docs/images/lto-squiz.png` and supplied `docs/images/acr122u-reader-example.png` for the README. These are the only approved documentation images. JSON is restricted to the four explicitly listed build/upstream metadata files. Keep local diagnostic material under ignored `build/`, `tmp/` or capture directories. Do not force-add ignored files. Before committing, stage changes and run `python scripts/check-source-data.py`; CI runs the same check against tracked files and rejects prohibited capture/report paths, formats and unexpected binaries. New legitimate JSON configuration or artwork requires an explicit policy review.

## Release builds

Vendor relationship notes, invitations and email archives are local-only. Keep relationship history and outreach tracking in ignored `invitations/`. New Markdown is ignored by default; public documentation must be explicitly listed in `.gitignore` and `PUBLIC_MARKDOWN` in `scripts/check-source-data.py`. The legacy root `mptapes.md` path and `private/`, `vendor-relationships/`, and `vendor-correspondence/` directories are also excluded. Public reader documentation covers hardware/API behavior and public sources, not private vendor discussions or commercial terms.

Enable the repository's local protection after cloning with `git config --local core.hooksPath .githooks`. The pre-commit hook checks staged blobs. The pre-push hook checks every commit reachable from each outgoing branch/tag, so deleting a private file in a later commit does not hide it from the check. CI also runs the data-policy tests and validates the checked-out source. Do not bypass these hooks or force-add private documents. The tests use synthetic content and an isolated temporary Git repository.

Version 1.0.1 freezes the current feature set. Keep the project version in `CMakeLists.txt`, `vcpkg.json`, `src/app.rc`, `packaging/AppxManifest.xml`, the package filename in `scripts/package.ps1`, launch messages, and HTTP user agent aligned when releasing. JSON schema version and callback ABI version are independent; do not change them just to match a product release. Record changes and known hardware limits in `CHANGELOG.md`.

`.github/workflows/build.yml` builds and tests Release x64 with VS2022 on `windows-2022`, installs only production binaries/license notices into a portable ZIP, and creates an unsigned MSIX. It checks out vcpkg at `builtin-baseline`; all tool checkout/build files stay under ignored `.tools`/`build`/`dist`. Pushes, PRs, `v*` tags and manual dispatch trigger the workflow. Release tags must match the source version. There is no automatic signing or GitHub Release publication. Verify a successful hosted run before claiming the workflow has passed on GitHub.

## Dialog identity and titles

Every application-authored dialog must have a stable three-digit Dialog ID, displayed as a compact white-on-black rounded badge in the title bar immediately before the Windows caption buttons. Number dialogs sequentially from 100. Do not append the ID to the title, reuse an ID for another dialog, or derive it from a scan or window instance. Repeated instances of one dialog share its ID. The badge follows its owner when moved or resized, hides with it, does not take keyboard focus, and is destroyed with it.

| ID / resource | Dialog | Title |
| --- | --- | --- |
| 100 / `IDD_CONNECTION` | Connection settings | Localized Connection settings title |
| 101 / `IDD_JSON_REPORT` | CM details | `LTO Squiz` (tab host), `LTO Squiz [<CMID>]` (detached) |
| 102 / `IDD_ABOUT` | About | Localized About title |

These IDs identify LTO Squiz dialogs, independently of other products' numbering. Windows-owned message boxes are not application dialog templates. The tab host title is `LTO Squiz` (`IDS_SCAN_TITLE`). A detached dialog uses the localized `LTO Squiz [%s]` format (`IDS_CM_TITLE`) without `.json`. `initialize_dialog_style()` in `src/dialog_style.cpp` supplies the ID badge, app icons and standard button captions. Call it from each dialog's initialization. Allocate and document new IDs here.

## Icons, typography and window controls

Every dialog loads an embedded icon at both small and large system sizes. The tab host, About and Connection settings use the LTO Squiz icon; torn-off CM windows use the tape manufacturer icon as described below. Use Segoe UI 9-point dialog resources, system DPI scaling, and native Windows controls. Data dialogs have a system Close button and no maximize or minimize controls. CM details is resizable; About and Connection settings are fixed-size. Keep dialog templates editable through the Visual Studio 2022 Resource Editor.

## Property grids

Display structured data in the shared MFC property grid rather than a collection of edit boxes. Use the Visual Studio light appearance through `style_property_grid()` in `src/property_grid_style.h`: no column headers, no visible gridlines, three description rows, and no modified-value emphasis. Select the first property initially so its help is visible. Keep report and About values read-only; only Connection settings permits editing. Mask passwords, including tooltips and in-place editing.

Use capitalized, readable labels loaded from resources. Group nested objects and retain array indices, except Usage entries: use each entry's recorded `stats.threadcount` for `Mount[n]`. The decoder sorts the physical history ring newest first. For older reports without per-entry counts, subtract the history index from `tape.usagecount` (5 gives `Mount[5]`, `Mount[4]`, `Mount[3]`). If the count is missing/invalid or subtraction would go below zero, use relative labels: `Mount[latest]` for index zero, then `Mount[-1]`, `Mount[-2]`, etc. Use localized mount label/description resources; this is display formatting only and must not reorder entries or change the JSON array. JSON keys and the wire format remain lowercase and language-independent. The CM window's default grid width is about 20 percent narrower than the previous 340-dialog-unit template: its template is now 275 dialog units wide. Use `size_grid_name_column()` for every property grid: the name column is 100 dialog units wide, capped at 40 percent of the grid for small windows. Connection, CM Details and About therefore share the same name/value boundary at their default sizes; do not leave Connection at the MFC half-width default. Long values remain available through the property grid's native tooltips. Show numeric values with comma thousands separators, including known decimal-string counters; preserve full integer precision and keep dates, chip IDs and serials unchanged. Formatting is display-only. Do not alter saved data to fit the UI.

## Buttons and spacing

Use native push buttons, never custom-painted buttons. Standard action buttons are 50 by 12 dialog units, with 7-dialog-unit outer margins and a separate bottom action area. Every grid starts 7 dialog units from the left client edge and ends 7 dialog units from the right client edge. The same margin applies to the footer and action buttons; use dialog-unit mapping rather than independent pixel offsets. Place Close at the bottom right, aligned with the grid's right edge, with a 7-dialog-unit gap above it. Use `IDCANCEL` for Close in read-only dialogs so Escape closes them. About and CM details use the same `layout_data_dialog()` helper, button size, margins, and gap. Connection settings uses a compact 280 by 152 dialog-unit template and the same button dimensions, right alignment and margins, with Save before Cancel and an explanatory footer above the buttons. Do not let the grid overlap the buttons or touch their top edge.

Keep one modeless CM window with an angled Visual Studio tab strip at the top, even for one tape. Label each tab with its CM chip ID. Add the embedded green LTFS badge only when the report has a Boolean true `ltfs.isltfs` and an LTO generation of at least 5; remove it on refresh if that evidence is absent. New tapes add/select a tab; rescanning an existing chip refreshes/selects its existing tab. Each tab owns a separate read-only grid so switching preserves its scroll and expansion state. The host title remains `LTO Squiz`; tab labels identify individual chips. Start individual Usage/Mount groups collapsed, with the Usage section open. Use Ctrl+Tab/Ctrl+Shift+Tab to switch tabs; overflow is handled by the MFC tab strip. The tab strip uses the MFC Visual Studio-style renderer and native layout/input handling. Dragging a tab outside its strip, or choosing View > Detach current tab, moves its existing grid to a standalone CM Details dialog without a tab strip. Detached dialogs retain ID 101 and follow the same icon, button and margin rules. Rebind the grid to its new dialog's resource font after reparenting: the original host owns its font and may be destroyed when the last tab is detached. This preserves Segoe UI 9-point rendering and font lifetime. A rescan refreshes the existing detached dialog. Detaching the final tab leaves the empty tab host open; later new tapes reuse it. A scan creates a host only if none is open; startup alone does not open one. Close all windows and application exit include every detached dialog. Close closes that window and its tabs without closing detached dialogs. Closing all windows clears the entire result collection; opening a later scan starts a fresh window. About and Connection settings are modal and owned by the invoking window.

## Manufacturer artwork

Embed the user-supplied manufacturer ICO files under `assets/manufacturers/` as Windows resources. `src/manufacturer_icons.inc` is the shared resource/catalog list; resource IDs are in `app_resources.h`. The source-data policy explicitly allows only these supplied binary paths. Keep the original files unchanged and do not load artwork from a user's Desktop at runtime.

Use the manufacturer icon immediately to the left of the value, within the value column, for `manufacturer`, `servowritermanufacturer` and `initializingmanufacturer`. Keep the key/label column free of icons. Preserve the native grid's values, localized labels, selection rendering, truncation/tooltips and name-column boundary. Scale icons to DPI and row height. Match padded/case-varied identifiers and explicit aliases; keep distinct supplied brands such as HP/HPE and the Tandberg variants separate. Use the supplied unknown icon for unrecognized names.

The tab host, About and Connection settings keep the application icon. Torn-off windows use `tape.manufacturer` for both small and large window icons, never the recorded drive manufacturer, and refresh those icons when report data changes. Use shared resource handles so reparented grids and torn windows do not retain icons owned by a destroyed host.

## Scan feedback

Create/select the cartridge tab at the start of a full read, before asynchronous reading begins. Use `SW_SHOWNOACTIVATE` so automatic work does not steal foreground focus. Do not create windows for unchanged presence polls. Keep previous successful data labelled during refresh and replace it only after a new report has been saved. Display the new report before callbacks finish. Window closure dismisses its progress UI without cancelling processing; late events must not recreate it.

Place the native progress control to the left of Close on the same row, and the stage/status text on the row above. Reserve footer space only in the tab host, retaining the standard grid margins and button sizes. The host identifies the chip currently being processed and keeps progress/status when its page is torn off. Detached windows contain only their grid and Close button, with the original compact grid layout. Keep details and callback replies available through a multiline tooltip when the compact label is truncated.

Use a compact 3-dialog-unit gap between the tab content and status row, and between status and the progress/Close row. Keep the standard 7-dialog-unit outer margins. When no tabs remain, shrink the host vertically to fit its tab strip and footer; restore the previous grid height when a new tab is added.

Align the status label and progress control to the tab content's left edge. Extend the status label across the full tab content width. Keep the progress control in the row below, leaving a 3-dialog-unit gap before Close; Close's right edge aligns with the tab content's right edge. Vertically centre the single-line status text in its row.

Use blue for reading, purple for decoding, teal for saving, orange for upload, darker orange for waiting for the server, indigo for the DLL callback, green for completion, amber for delivery warnings and red for failure. Always show text as well as colour. Respect Windows high-contrast highlight colours. The native themed progress renderer ignores custom colours, so only that control has visual theming disabled; the existing grid/dialog theme remains unchanged. Use indeterminate animation where the reader/callback ABI has no measured progress. HTTP upload percentages report transferred bytes and switch to an indeterminate waiting stage after transfer, rather than claiming server processing is complete.

Queue worker events with chip and scan sequence IDs and apply them on the UI thread. Ignore obsolete scan events and nonterminal events after completion. Do not put transient status/progress fields into saved or uploaded JSON.

## Language resources

Keep dialog layout in one resource template. Load titles, button labels, field labels, explanatory footers, validation messages and field descriptions from Windows string resources; do not embed translatable prose in C++ constructors. `src/app.rc` contains the English resources. Add corresponding STRINGTABLE resources with the appropriate LANGUAGE declaration and identical resource IDs for other languages, preserving format placeholders such as `%s`.

`src/grid_fields.inc` maps stable JSON keys to label and description resource IDs. Add both strings for each new displayed field; retain resource-based fallbacks for unknown keys and array items. Translate labels and descriptions, never JSON keys, identifiers, chip IDs, protocol constants, URLs, or manufacturer data. Names, repository URL and copyright-holder identity are product metadata rather than translated field values. Leave enough space for longer translations and verify keyboard focus and truncation in the target language.

## Verification

Build with `cmake --build --preset release --parallel`; run relevant checks using `ctest --preset release`. For dialog changes, inspect a real scan window, About and Connection settings in the signed-in Windows session. Check the badge location, icon, localized descriptions, button separation, keyboard Close/Escape, minimum size and resizing. Verify that display formatting did not change JSON content. Rebuild the package using `scripts/package.ps1` after the final build.
