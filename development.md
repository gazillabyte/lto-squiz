# Development conventions

Copyright (c) 2026 GazillaByte. Source code is licensed under MIT.

## Scan data and test fixtures

Commit test source and entirely synthetic fixtures only. Do not copy cartridge captures, chip IDs, cartridge/drive serial numbers, labels, UUIDs, usage history, logs or generated JSON reports into source, documentation or screenshots. Documentation examples must be explicitly synthetic. Inspect source fixture changes and images during review; a file-policy check cannot determine whether arbitrary text or an image contains real cartridge data.

Raw dump formats, generated JSON, local scan/report directories, scan screenshots and `handover.md` are Git-ignored. The user explicitly approved publication of `docs/images/lto-squiz.png` and supplied `docs/images/acr122u-reader-example.png` for the README. These are the only approved documentation images. JSON is restricted to the four explicitly listed build/upstream metadata files. Keep local diagnostic material under ignored `build/`, `tmp/` or capture directories. Do not force-add ignored files. Before committing, stage changes and run `python scripts/check-source-data.py`; CI runs the same check against tracked files and rejects prohibited capture/report paths, formats and unexpected binaries. New legitimate JSON configuration or artwork requires an explicit policy review.

## Release builds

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

Every dialog loads the current embedded LTO Squiz icon at both small and large system sizes. Use Segoe UI 9-point dialog resources, system DPI scaling, and native Windows controls. Data dialogs have a system Close button and no maximize or minimize controls. CM details is resizable; About and Connection settings are fixed-size. Keep dialog templates editable through the Visual Studio 2022 Resource Editor.

## Property grids

Display structured data in the shared MFC property grid rather than a collection of edit boxes. Use the Visual Studio light appearance through `style_property_grid()` in `src/property_grid_style.h`: no column headers, no visible gridlines, three description rows, and no modified-value emphasis. Select the first property initially so its help is visible. Keep report and About values read-only; only Connection settings permits editing. Mask passwords, including tooltips and in-place editing.

Use capitalized, readable labels loaded from resources. Group nested objects and retain array indices, except Usage entries: use each entry's recorded `stats.threadcount` for `Mount[n]`. The decoder sorts the physical history ring newest first. For older reports without per-entry counts, subtract the history index from `tape.usagecount` (5 gives `Mount[5]`, `Mount[4]`, `Mount[3]`). If the count is missing/invalid or subtraction would go below zero, use relative labels: `Mount[latest]` for index zero, then `Mount[-1]`, `Mount[-2]`, etc. Use localized mount label/description resources; this is display formatting only and must not reorder entries or change the JSON array. JSON keys and the wire format remain lowercase and language-independent. The CM window's default grid width is about 20 percent narrower than the previous 340-dialog-unit template: its template is now 275 dialog units wide. Use `size_grid_name_column()` for every property grid: the name column is 100 dialog units wide, capped at 40 percent of the grid for small windows. Connection, CM Details and About therefore share the same name/value boundary at their default sizes; do not leave Connection at the MFC half-width default. Long values remain available through the property grid's native tooltips. Show numeric values with comma thousands separators, including known decimal-string counters; preserve full integer precision and keep dates, chip IDs and serials unchanged. Formatting is display-only. Do not alter saved data to fit the UI.

## Buttons and spacing

Use native push buttons, never custom-painted buttons. Standard action buttons are 50 by 12 dialog units, with 7-dialog-unit outer margins and a separate bottom action area. Every grid starts 7 dialog units from the left client edge and ends 7 dialog units from the right client edge. The same margin applies to the footer and action buttons; use dialog-unit mapping rather than independent pixel offsets. Place Close at the bottom right, aligned with the grid's right edge, with a 7-dialog-unit gap above it. Use `IDCANCEL` for Close in read-only dialogs so Escape closes them. About and CM details use the same `layout_data_dialog()` helper, button size, margins, and gap. Connection settings uses a compact 280 by 152 dialog-unit template and the same button dimensions, right alignment and margins, with Save before Cancel and an explanatory footer above the buttons. Do not let the grid overlap the buttons or touch their top edge.

Keep one modeless CM window with an angled Visual Studio tab strip at the top, even for one tape. Label each tab with its CM chip ID. Add the embedded green LTFS badge only when the report has a Boolean true `ltfs.isltfs` and an LTO generation of at least 5; remove it on refresh if that evidence is absent. New tapes add/select a tab; rescanning an existing chip refreshes/selects its existing tab. Each tab owns a separate read-only grid so switching preserves its scroll and expansion state. The host title remains `LTO Squiz`; tab labels identify individual chips. Start individual Usage/Mount groups collapsed, with the Usage section open. Use Ctrl+Tab/Ctrl+Shift+Tab to switch tabs; overflow is handled by the MFC tab strip. The tab strip uses the MFC Visual Studio-style renderer and native layout/input handling. Dragging a tab outside its strip, or choosing View > Detach current tab, moves its existing grid to a standalone CM Details dialog without a tab strip. Detached dialogs retain ID 101 and follow the same icon, button and margin rules. Rebind the grid to its new dialog's resource font after reparenting: the original host owns its font and may be destroyed when the last tab is detached. This preserves Segoe UI 9-point rendering and font lifetime. A rescan refreshes the existing detached dialog. Detaching the final tab closes the empty tab host; later new tapes create a new host. Close all windows and application exit include every detached dialog. Close closes that window and its tabs without closing detached dialogs. Closing all windows clears the entire result collection; opening a later scan starts a fresh window. About and Connection settings are modal and owned by the invoking window.

## Language resources

Keep dialog layout in one resource template. Load titles, button labels, field labels, explanatory footers, validation messages and field descriptions from Windows string resources; do not embed translatable prose in C++ constructors. `src/app.rc` contains the English resources. Add corresponding STRINGTABLE resources with the appropriate LANGUAGE declaration and identical resource IDs for other languages, preserving format placeholders such as `%s`.

`src/grid_fields.inc` maps stable JSON keys to label and description resource IDs. Add both strings for each new displayed field; retain resource-based fallbacks for unknown keys and array items. Translate labels and descriptions, never JSON keys, identifiers, chip IDs, protocol constants, URLs, or manufacturer data. Names, repository URL and copyright-holder identity are product metadata rather than translated field values. Leave enough space for longer translations and verify keyboard focus and truncation in the target language.

## Verification

Build with `cmake --build --preset release --parallel`; run relevant checks using `ctest --preset release`. For dialog changes, inspect a real scan window, About and Connection settings in the signed-in Windows session. Check the badge location, icon, localized descriptions, button separation, keyboard Close/Escape, minimum size and resizing. Verify that display formatting did not change JSON content. Rebuild the package using `scripts/package.ps1` after the final build.
