# Changelog

## 1.0.7 - 2026-12-25

- Add a native Rust Cargo crate for raw CM transfer sizing and structural validation of JSON reports. The crate has no C++ build dependency.
- Add an opt-in CMake build that invokes Cargo and links the Windows desktop and Windows/Linux CLI through a versioned C ABI. It includes the shared library when installing or packaging the mixed build.
- Keep raw cartridge field decoding, JSON generation and write planning in the existing C++ implementation during the migration. The file format and endpoint still use the same JSON contract.

## 1.0.6 - 2026-12-17

### Cartridge memory

- Restore LTFS and Squiz fields for LTO-5 cartridges with a 1,056-byte version 0 MAM002 page. The shared decoder also accepts the existing MAM001 layout. Rescan affected tapes to recover missing fields in older reports.
- Mark a scan partial when a listed application page fails validation. Preserve readable cartridge and mount information. The CLI warns and skips CM updates on partial scans.
- Share transfer sizing across the IBM SCSI CLI, Kmoon and VeriTape readers. Use the checked manufacturer page to distinguish 32,640-byte LTO-9 images from 32,736-byte LTO-10 images. Reject uncertain 32 KiB layouts and truncated transfers.
- Add synthetic transfer tests for LTO-1 through LTO-10, extended RFID reads and matching RFID/SCSI application data. Physical LTO-9 and LTO-10 qualification remains outstanding. RF write support is unchanged.

### Packaging

- Provide a CLI-only Windows ZIP and WinGet manifests for GazillaByte.LTOSquiz.CLI with the command lto-squiz-cli. The full Windows desktop package remains available separately.
- Rename Fedora and Rocky/RHEL RPMs to lto-squiz-cli, with upgrade metadata for the former package. Keep the Linux command and man page named lto-squiz.

## 1.0.5 - 2026-12-17

### Cartridge memory and CLI

- Read live raw CM through compatible IBM ULT3580 drives on Windows and Linux, using the same libsquiz decoder as RFID scans. Name reports by CM-ID.
- Require a valid eight-digit hexadecimal `tape.cm.chipid` for new reports. Drives that supply only MAM attributes cannot produce or upload a report.
- Decode LTO-5 version-1 usage snapshots, version-3 cartridge status counts and MAM001 application data.

### Unassigned tapes

- Require `cmid` and `uuid` on every inventory row. Accept optional `ltogeneration`. The CLI table shows CM-ID, server UUID, manufacturer, manufacture date, LTO generation and barcode.
- Group desktop inventory by manufacturer or any column heading. Screen 104 shows RFID and manufacturer icons, separate date and barcode columns and LTO generation. Keep the UUID internal.
- Move inventory viewing and refresh commands into the Unassigned tapes submenu.

### Windows desktop

- Browse saved reports on screen 105. Double-click a report or right-click a selection and choose **Add to tabs**. The browser stays open for more selections.
- Group the tab dropdown by LTO generation. Select a CM-ID to move its tab to the front, or drag a detached window back to the tab strip.
- Add native menu icons and explicit **Enable Squiz CM updates** and **Disable Squiz CM updates** actions in both Options menus.
- Hover over the message on screen 101 to read the full scan and delivery details in a balloon.
- Align Close buttons, add resize grips and keep dialog number badges aligned during resizing.
- Migrate the polling interval from legacy settings to the current-user registry.

## 1.0.4 - 2026-12-16

### Desktop
- Keep the original report available for display, saving, HTTPS upload and callbacks when a CM update is unsupported or fails. Show a warning. Skip write checks entirely with updates off. If programming may have occurred, mark the result unknown and disable further automatic writes.
- Use **Find scanner** from the tray or report window to rediscover readers without restarting. Announce newly connected readers and preserve duplicate-scan suppression. **Check now** still forces a tape read.
- Group tray actions, put connection settings and polling under **Options**, and keep a single, visible connection editor with a taskbar entry.
- Add an optional **Unassigned tapes URL** to Windows Credential Manager. Check it in the background on startup, browse tape details in a read-only grid and refresh from the tray. Saved-file viewing stays offline.

### CLI and endpoint
- Add `http.unassigned_url` to YAML, the setup questionnaire and final review. After scanning, uploading and releasing devices, print a table of unassigned tape UUIDs, manufacturers, manufacture dates and barcodes on stdout at normal verbosity. Preserve scan exit codes and skip the lookup on cancellation.
- Document the authenticated, paginated GET endpoint and share its client between Windows desktop and Windows/Linux CLI. The list requires a compatible server and is disabled by default. Uploads and listing share a login and HTTPS origin. Neither the list nor the report format assigns ownership.
- Log structured HTTP feedback, including acceptance, notes, errors and redirect diagnostics. Keep raw response bodies out of the logs.
- Update the user guides, Linux man page and regression tests for scanner recovery, CM update failures, inventory, configuration and HTTPS handling.

## 1.0.3 - 2026-12-15

- Define and consume structured HTTP acknowledgements with required boolean `success` and optional `outcome`, `message` and `notes`. Require HTTP 2xx plus a valid accepted receipt, bound response sizes, sanitize displayed text, and surface server feedback in desktop notifications/details and CLI output. Rewrite the endpoint contract around the current request body and response semantics.

- Make Windows desktop, Windows CLI and Linux CLI call the exact same complete `CmDecoder::create_json(CmRead, ReportMetadata)` method in libsquiz, including verified-update refreshes. Remove alternate report-builder APIs and document this as a non-negotiable development rule. Never fabricate missing CMIDs or mount statistics.
- Add `CmDecoder::parse_json()` for structural landmarks and section shapes, independent of key order and optional decoded values. Add shared-creator parity, parser, installed-SDK and raw mount-statistics regression coverage.
- Put scanner/model, schema/software version, creator, generated event UUID and UTC epoch creation time in `metadata`. Record observed transport/read status and four-state CM-updated/leader-loaded values: true, false, unknown or inapplicable. Verified updates preserve the same scan event.
- Move recognized application data to `tape.app.ltfs` and `tape.app.squiz`. Decode standard non-LTFS labels and host fields by name. Preserve unknown application attribute IDs, formats, access flags, sizes and exact hex payloads, including partition-specific records without duplicating shared records.
- Remove host/library enrichment, external barcode fallbacks, current drive identifiers, device/changer/slot output and drive-dependent vendor naming from reports and the public API. Operational device information stays in logs. Use `<CMID>.squiz` when verified, otherwise `scan-<event UUID>.squiz` to avoid collisions.
- Standardize date/time keys: `scantimestamp` replaces `capturedat` and uses integer UTC epoch seconds; `manufacturedate` replaces `manufacturedat`; `mamwrittendatetime` replaces `mamwrittenat` and preserves its recorded timezone-free text. Desktop grids show scan/last-scan/dispatch epochs as local date/time with an offset; saved/uploaded JSON retains UTC epoch integers. Keep display aliases for historical files.
- Update desktop LTFS badges, scan notifications and CLI verbose summaries for the shared application paths. Preserve supported raw CM mount snapshots and counters; recognize coexisting LTFS and Squiz records.
- Show exact YAML keys throughout interactive configuration and the complete final review, including automatic selections, nested drive/HTTP fields, defaults and the inverse CM-write/read_only mapping. Put full-load consent beside startup-unload permission and explain firmware requirements. CM writes remain default off.
- Honor permitted startup unloading independently of full-load permission. Recover a host removal-lock unload failure (5/53/02) by allowing removal on the current connection and retrying unload once, then verify accessibility/return. Preserve other initiators' locks/reservations and stop on persistent or uncertain failures.
- Improve CM write readback diagnostics with differing attribute IDs, descriptor/length changes and first content offsets without exposing payloads, retrying uncertain writes or attempting rollback. Distinguish initial CM reads from loaded-tape processing/update failures.
- Update README, CLI/decoder/endpoint references and desktop/CLI wiki guides with format migration, timestamps, configuration and upload behavior. Set application, SDK, MSIX and Fedora package versions to 1.0.3.
- Require TLS 1.2 or later in the synthetic localhost HTTPS test fixture for supported older Python runtimes.

**Report migration:** receivers must accept nested `metadata`, integer epoch creation time and `tape.app`. The old root envelope, root `ltfs`, `tape.squiz`, host/library `source` and drive-dependent `vendor` output are no longer produced. Only agreed metadata and available cartridge-derived fields are emitted.

## 1.0.2 — 2026-12-14







- Refresh the feature/extensibility README with the approved affordable-reader image and publish a product wiki covering setup, scanning, saved reports, integrations, privacy, troubleshooting and bug/enhancement requests. Add SECURITY.md and private vulnerability reporting instructions.



- Configure weekly Dependabot updates for vcpkg and GitHub Actions, add structured bug/enhancement issue forms, and pin workflow actions to reviewed commits.



- Keep vendor invitations/correspondence, local configuration, captured scans and generated reports out of commits through ignore rules, source-data checks and pre-commit/pre-push hooks.







- Fix Fedora container checkout ownership checks before source-policy validation and RPM creation.



- Publish updated desktop and CLI wiki guides, versioned Windows ZIP/MSIX/WinGet bundles, and RHEL/Rocky 9 and Fedora CLI RPMs. Tagged releases are published only after all build and test jobs succeed.







- Save desktop and Windows/Linux CLI reports as `.squiz` documents (UTF-8 JSON). Add per-user Windows and MSIX associations, bounded read-only file loading, Unicode paths and forwarding to the existing desktop instance. Opening saved files never initiates reader scans, CM writes, callbacks or HTTP.



- Retain the last attempted CMID across RF dropouts, removal/repositioning and failed reads. Automatic polling skips full reads, file writes, uploads and notifications for the same CMID; Check now explicitly retries.







- Put the desktop CM-write toggle under Options in the report window and tray menu, sharing persisted consent state. Simplify new-record dialog 103 to Barcode with OK/Cancel and confirm successful verified initialization with a message box.







- Handle valid Squiz binary records returned in ASCII-labelled private MAM attributes, and allow the expected free-space decrease when first allocating the record. Preserve exact payload/CRC, read-only and unrelated-attribute checks; never retry uncertain writes.







- Add a shared vendor JSON section for private MAM extensions, readable text, verified IBM attribute names and metadata for undocumented binary fields. Keep partition differences separate and omit duplicate Squiz/LTFS fields.







- Add explicit CM-only SCSI scanning with pre-insertion autoload verification, HOLD seating, actual threading checks, default-off explicit full-load fallback permission and temporary-setting restoration. Report observed header-load/threading state in logs; expose the mode in YAML and the setup helper.







- Discover and read all available SCSI MAM partitions while each tape is loaded. Keep partition-specific capacity and LTFS coherency in the shared libsquiz report without duplicating singular fields.







- Expand libsquiz with named MAM/LTFS fields: dates, host/media-pool metadata, capacity/activity, drive history, medium properties and named TapeAlerts. Decode ASCII/UTF-8/UCS-2BE, deduplicate matching coherency identifiers, retain conflicts and remove opaque hex payloads. Correct M8/LTO-8 density mapping and add localized grid resources and regression tests.







- Timestamp CLI and desktop logs to whole seconds with the local UTC offset. Keep the CLI version banner plain, retain physical library barcodes in source metadata, and use them for report filenames so duplicate MAM serials do not overwrite different labelled tapes. Warn when a reported cartridge serial equals the drive serial.







- Add a version banner, preflight operation summary and expanded verbose device, inventory and delivery diagnostics. Await library autoload and tolerate bounded insertion delays; issue LOAD only when initialization is explicitly required.



- Add native Fedora spec, binary/SRPM CI artifacts and policy-checked source previews. Unix wildcard matching uses libc fnmatch instead of the Windows-only bundled matcher.







- Skip shared barcode entry for library setup; fill missing Squiz barcodes per cartridge from library/MAM labels during explicit updates, including existing Squiz records with empty barcodes. Preserve existing nonempty values.



- Attempt read-only MAM access when TEST UNIT READY reports a medium error: cartridge memory can remain readable independently of magnetic-media readiness. Preserve other error and cancellation handling.



- Allow an explicitly permitted startup return when the drive reports a medium error, so it cannot block traversal before per-tape error handling. Keep reservation, busy, hardware-fault, removal-protection and verified-return checks. Include autoload handling and expanded startup diagnostics.







- Add CLI `-v` / `--verbose` to report LTFS and valid Squiz CM data presence on each read, before any optional update.



- Install a Linux man page and add RHEL 9 / Rocky Linux 9 RPM generation and CI artifacts. Generate and validate a WinGet manifest bundle alongside the Windows portable ZIP and MSIX.







- Add explicitly enabled Squiz CM application-data updates using a shared 128-byte SQIZ version-1 format in private attribute 0x1700. Default to no updates in the CLI and desktop. Persist desktop permission in the registry, prompt for a new barcode, preserve registration UUIDs, verify ownership/CRC and readback, and keep library writes inside the loaded-tape interval. Test SCSI and RFID failure paths with synthetic devices.



- Document project-owned C++ source and public APIs with Doxygen file contracts and detailed CM update requirements.







- Extract portable C++17 `libsquiz`, shared by the tray application and CLI, for raw CM/MAM interpretation, LTFS detection and JSON report creation. Provide public headers, a CMake package and an explicit SDK install component using nlohmann/json as its public SDK dependency. Preserve the existing JSON schema and test the installed SDK from an independent consumer.







- Qualify a full physical IBM 3572-TL / ULT3580-HH5 library scan: seven LTO-5 data cartridges read and returned, seven distinct JSON reports, zero failures and six LTFS detections. Verify startup return to a free slot when the original slot is unknown; exclude cleaning cartridges and disable Squiz CM user-data writes for the test.







- Keep library scanning going when a tape's original slot is unknown or unavailable: prefer its original slot when usable, otherwise select and recheck a free accessible storage slot. Log relocation and include the actual return element in reports when it differs from the scan source.







- Add an explicit startup-unload question (default No). When permitted, return an already-loaded tape to its verified original slot or an available accessible storage slot. Acquire SCSI reservations before library movement, respect busy/reserved/removal-protected devices, verify completion and release owned reservations on shutdown/error.







- Simplify the tape-drive CLI to interactive setup with no arguments and `-c PATH` to run YAML. Discover/select changers and one or more drives, save barcode filters, report paths and HTTP settings, and ask for the YAML destination last. Parse/emit configuration with yaml-cpp; keep passwords in environment variables.



- Default CM user-data access to read-only. Moving/loading tapes and reading CM remain permitted read-only operations; optional `move_media: false` independently disables movement. CM updates require an explicit `read_only: false` configuration and verified Squiz-owned data.



- Use a curses configuration wizard (PDCurses on Windows, ncurses on Linux) with arrow-key choices, Space-based multi-drive selection, editable fields and a final review before choosing the YAML save path. Automatically select a sole library/drive and display the chosen device; infer the sole bay for a single-library/single-drive setup. Ask explicitly for permission to write Squiz user data to CM, default No; retain permission in YAML, with ownership and readback checks for explicitly enabled updates.







- Add a Windows/Linux SCSI command-line tool for stand-alone tape-drive MAM reads, local JSON and optional HTTPS delivery, plus planned/executed library scans that return cartridges to their original slots. Use CLI11, libcurl, nlohmann/json, spdlog, Boost UUID and Linux libsgutils2; share the decoder and HTTP implementation with the tray application.



- Add synthetic SCSI/library workflow and real localhost HTTPS integration tests, Linux CLI CI artifacts, and CLI build/operation documentation. Full traversal was subsequently qualified on a physical IBM library; CI uses synthetic devices.



- Block movement in the native transport by default, use an initial 8 KB MAM allocation for targets that return no attributes to header-only requests, and wait for asynchronous ejection/robot accessibility before returning cartridges. Log the original MAM failure before cleanup and report Windows tape-driver permission failures explicitly.







- Embed supplied manufacturer icons immediately before cartridge, drive and media manufacturer values. Torn-off cartridge windows use the tape manufacturer's icon, including refresh and unknown-manufacturer fallback.







- Open the modeless results window when a full cartridge read starts, including scans with HTTP or DLL processing.



- Show scan stages and a progress meter beside Close in the tab host, with distinct operation colours and text labels. Reads and DLL calls are animated; HTTP upload percentages use transferred bytes, followed by a waiting-for-server stage.



- Display saved details while delivery runs, retain and label the previous successful report during refresh, and distinguish scan failure from delivery failure.



- Keep callback replies and delivery diagnostics in the status tooltip. Closing a window does not cancel processing or reopen that window when processing finishes.



- Keep the empty tab host after its last tab is torn off. Progress/status stay in the host; torn windows show only their grid and Close button. A host opens when a full scan starts if none is open, including a refresh of a detached cartridge.







## 1.0.1 — 2026-12-07







Current feature set frozen for the first GitHub build:







- Windows tray app, configurable polling, JSON reports and optional HTTP/callback delivery.



- Common reader DLL framework with ACR122/Kmoon and VeriTape USB serial backends.



- Tabbed CM property grids, LTFS indicators, tear-off windows and localized resources.



- Windows Credential Manager for connection credentials.



- GitHub Actions builds and tests Release x64 EXEs/DLLs, then uploads a portable ZIP and unsigned MSIX.







Known limits: VeriTape CMR 7.04.0 is verified with LTO-4; full LTO-6 reads require the vendor's hardware upgrade. Newer VeriTape firmware remains unqualified. Earlier ACR122 driver/access failures are not claimed resolved. Hardware validation is separate from CI's synthetic reader tests.
