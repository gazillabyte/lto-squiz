# Changelog



## Unreleased

- Explicitly require TLS 1.2 or later in the synthetic localhost HTTPS test server, including older supported Python runtimes. This is a test-fixture change after the 1.0.2 tag; application binaries are unchanged.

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

