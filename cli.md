# Tape-drive and library CLI

Copyright (c) 2026 GazillaByte. MIT license.

The CLI reads cartridge MAM through Windows or Linux tape drives, creates UTF-8 JSON and optionally uploads it using HTTPS. Windows builds produce `lto-squiz-cli.exe`; Linux builds produce `lto-squiz`.

## Two ways to run

Run without arguments for interactive setup:

```powershell
.\lto-squiz-cli.exe
```

The helper discovers changers and tape drives, lets you select a library (or stand-alone operation), one or more drives and their library bays, then asks for a barcode filter, report directory, logging and HTTP settings. The curses wizard uses arrow keys for choices, Space to select drives, editable fields with visible defaults, and Enter to continue. Esc cancels without saving. A sole library or tape drive is selected automatically, with a screen showing the selection; a sole drive bay in a single-library/single-drive setup is also assigned automatically. Each setting screen shows its exact YAML key (nested keys use paths such as `http.url` and `drives[].device`). The CM-write question explains that Yes sets `read_only: false`. A scrollable review lists every option, its YAML path and actual value, including defaults such as `timeout`, schema version and disabled HTTP settings, and asks whether they are OK; pressing N cancels without saving. The final setup prompt asks where to save the YAML. Saving does not start scanning. Run the saved configuration with:

```powershell
.\lto-squiz-cli.exe -c .\lto-squiz.yaml
```

Linux uses the same interface:

```bash
lto-squiz
lto-squiz -c ./lto-squiz.yaml
```

`-h`/`--help` and `--version` provide standard help/version information. Add `-v` or `--verbose` to a live run (for example `lto-squiz -v -c ./lto-squiz.yaml`) to print whether each CM read detected LTFS and valid Squiz CM data. The summary describes data present when read, before any optional Squiz update; missing evidence is reported as "not detected". Verbosity does not enable CM writes. Device and scan settings belong in YAML; there are no operational subcommands or per-setting command-line switches.

## Read-only by default

`read_only` defaults to `true`, including when omitted from YAML. The helper asks whether it may update the CM with Squiz user data, explains the effect on existing user data and the trace this leaves, and defaults to No. This is saved as `read_only: true`, meaning LTO Squiz does not write our user data to the CM. Loading, unloading, moving cartridges and reading their CM are read-only operations and are permitted in this mode. A library scan cycles matching storage tapes through the selected drives and returns each to its original slot. Stand-alone operation reads the currently loaded cartridge.

`read_only: false` explicitly enables Squiz application-data updates in private binary MAM attribute `0x1700`. Omitted permission always means No. Each update checks the existing record, re-reads the cartridge identity and attributes, performs one WRITE ATTRIBUTE with write-through enabled and verifies readback. Foreign data, unsupported versions and bad checksums are refused. Tape-data write commands remain prohibited. See the [application-data format and update rules](cm-application-data.md). Drive-maintained load counters/history can change as part of normal tape handling; those are separate from writing our application/user data.

Media movement is independent: optional `move_media: false` limits collection to matching already-loaded tapes. It defaults to true and does not change `read_only`.

### CM-only loading and header-load reporting

`allow_full_load` defaults to `false`, including when omitted. Squiz attempts CM-only access first and refuses a normal full load unless this permission is explicitly true. The helper asks for this permission with No selected. This replaces the unreleased `cm_only` setting; configurations using that key must use `allow_full_load` instead.

Before library insertion, Squiz reads Control mode page 0Ah and DT Device Status log 11h. It requires an empty drive and verified MAM-only autoload mode. If supported, it temporarily selects AUTOLOAD MODE 1 without saving it, preserves unrelated fields and restores the original setting after completion or failure. With full loading disallowed, unsupported/unchangeable modes fail before inserting a new cartridge. With `allow_full_load: true`, unsupported CM-only capabilities permit normal loading with a clear diagnostic. This is independent of `read_only` and never grants CM application-data write permission.

Some libraries override autoload settings. Actual threading is checked too: if full loading was not permitted, the scan stops after safe cartridge return, regardless of `continue_on_error`. If permitted, the scanner may continue using normal loading and reports that threading was observed. Malformed status, hardware errors, cancellation and uncertain settings restoration never silently authorize fallback. Selected bays must be empty before CM-only insertion. Explicit `allow_startup_unload: true` permits returning an already-loaded cartridge first, without reading/updating it or enabling full loading of the next tape.

CM-only reads wait for seated, MAM-accessible, unthreaded status instead of TEST UNIT READY. HOLD seats an unseated cartridge when necessary. Stand-alone mode can read an already unthreaded cartridge, but cannot undo a previous automatic full load. Supported partition MAM reads and optional explicitly authorized Squiz updates occur while the cartridge remains seated. CM-only operation and the availability/freshness of individual MAM fields depend on drive firmware.

Console/file logs report `Header load` for each read: confirmed unthreaded CM-only access, observed full load/threading, or unknown/unavailable status. SCSI does not separately expose whether internal header blocks were read. These observations do not prove that no earlier application loaded the cartridge or that drive-maintained metadata is unchanged. Normal full loading can increment load counts and alter recent-drive history despite `read_only: true`.

The implementation follows IBM LTO SCSI Reference GA32-0928-05 sections 5.2.6, 6.4.10.1.1 and 6.6.7. Physical compatibility testing with an IBM ULT3580-HH5 at H977 firmware found AUTOLOAD MODE fixed at full access, with a zero changeable mask. CM-only mode correctly refused before moving media; an unthreaded read has not been qualified on that configuration. Library-side configuration or other firmware may provide different capabilities.

Windows SCSI control commonly requires an elevated terminal and appropriate tape/changer drivers. The helper reports device access failures rather than silently treating them as absent hardware. Linux requires permissions for the selected generic SCSI nodes; the `tape` group is a common configuration. Linux device locks coordinate cooperating processes using the same node, not all backup software or initiators. Coordinate library operations with other jobs.

## YAML settings

This synthetic example uses made-up devices and element addresses. Use the helper to create mappings for your actual hardware:

```yaml
version: 1
changer: '\\.\Changer0'
read_only: true
move_media: true
allow_full_load: false
allow_startup_unload: false
drives:
  - device: '\\.\Tape0'
    element: 256
    confirmed_mapping: true
barcode_filter: '*'
output_dir: cm-reports
log_file: ''
timeout: 300
transport_element: -1
continue_on_error: false
http:
  url: ''
  unassigned_url: ''
  user: ''
  password_env: LTO_SQUIZ_PASSWORD
  ca_bundle: ''
```

- Optional `cm_update: {barcode: "SYNTH001"}` sets the Squiz barcode during explicitly enabled updates. Omission preserves existing Squiz registration, or uses the physical/MAM barcode when its Squiz barcode is empty. An explicitly empty value clears the Squiz barcode. The limit is 10 printable ASCII bytes; oversized labels are refused, never truncated.
- Omit `changer` or set it to an empty string for stand-alone drives; drive element addresses are then unnecessary.
- Add drive list entries to use multiple drives. Each needs a distinct path and library element address. Selected drives take turns in this version; reads are sequential, with one controller owning all robot movement.
- The helper first tries identifier matching, then infers a unique single-library/single-drive bay mapping. Otherwise you select the corresponding bay; `confirmed_mapping: true` records that selection. Unverified mappings are rejected before any movement.
- `barcode_filter` defaults to `*`. Use `ABC*`, `TAPE??L[5-9]` or other fnmatch-style wildcards. Whole-pattern exclusions `!(CLN*)` and `!(CLN*)*` skip labels beginning with `CLN`. This is a deliberate whole-barcode exclusion shorthand, not a complete Bash extglob implementation. Matching is case-sensitive. A non-default filter may exclude tapes without readable barcodes.
- `timeout` is between 1 and 3600 seconds. `transport_element: -1` chooses the only empty robot; the helper records a selection when necessary.
- Relative report, log and CA paths resolve against the YAML file's directory, so scripts and scheduled jobs need not share its working directory.
- Unknown or duplicate settings, duplicate device mappings, unsupported schema versions, invalid endpoint URLs and invalid filters are rejected before device access.

Generated YAML may contain private paths, user IDs and endpoint addresses. All YAML outside repository CI workflows is excluded from commits by ignore rules and the source-data policy. Do not publish your configuration with bug reports.

## Full library scanning

Use the helper to select the changer and corresponding drive bay(s) and set a barcode filter. No manual inventory command or slot-number list is required. With the defaults `read_only: true` and `move_media: true`, the scanner reads current library inventory itself, selects matching occupied storage slots in address order, and assigns each tape to one selected drive. Import/export slots and tapes in other drives are not traversed. Selected drives must initially be empty and robot-accessible unless startup unloading has been explicitly permitted.

For each tape the scanner checks current source/destination occupancy, moves it to the drive, waits for readiness, captures MAM, optionally updates/verifies Squiz data while still loaded, unloads, waits for robot accessibility and returns it to its original slot. It verifies the return before saving/uploading and moving on. Cleaning cartridges and incompatible tape generations must be excluded; `barcode_filter: '!(CLN*)*'` excludes cleaning labels with that prefix.

Read failure or cancellation after a verified placement attempts to return the owned cartridge before stopping. `continue_on_error: true` permits another tape only after safe return. Movement failures, changed barcodes, unavailable return slots with no free alternative, or uncertain locations stop the run. MOVE MEDIUM is never blindly retried. A timed-out eject/return is reported explicitly; the software does not guess another destination.

## Already-loaded tapes and exclusive access

The helper asks **May Squiz unload an already-loaded tape?**, default No. Permission is saved as `allow_startup_unload: true`. This is independent of CM user-data update permission and takes effect only when library media movement is enabled.

When permitted, startup handling prefers the library-reported original slot if it is empty and accessible; otherwise it selects the lowest-address empty, accessible storage slot without an exception. It unloads the tape if necessary, waits for robot accessibility, places it in the selected slot and verifies the result. An already-ejected tape is returned without unloading it again. The next inventory includes that returned tape in the normal barcode-filtered scan. An unknown or unavailable original slot does not stop the scan when another usable storage slot exists. The chosen destination is rechecked before movement and recorded in the log.

Windows exclusive device handles exclude conflicting local opens. Before library movement, Squiz also obtains SCSI reservations on the changer and every selected drive. A foreign reservation or busy response stops the operation; Squiz never clears/preempts another reservation, forces removal, or resets the device. Its own reservations are released on success and exception cleanup, and release failures are logged. A valid drive/bay mapping is checked before any startup unload.

These checks do not replace coordination with backup software, particularly on Linux where an advisory lock cannot exclude processes using another device node or ignoring the lock. Stop conflicting jobs before enabling startup unloading. Readiness alone does not establish that a tape is unused.

## JSON and HTTP

The CLI reads live cartridge memory on IBM ULT3580 drives using SCSI `READ BUFFER` (05h or 20h). It checks the header and requires a complete raw image. Unsupported drives and failed reads produce no report or upload. The same raw bytes yield the same CM-ID, cartridge metadata and available mount statistics on RFID and SCSI. Logical MAM attributes remain available for verified Squiz updates.

Every report requires `tape.cm.chipid` in RF byte order, formatted as eight uppercase hexadecimal characters. Each scan replaces the local `<CMID>.squiz` file for that chip and receives a distinct event UUID.

An empty upload URL disables POST. Otherwise the report is saved locally first and posted using the existing [HTTPS endpoint contract](endpoint-license.md). Set `http.user`, `http.password_env` and optional `http.ca_bundle` in YAML. Password values are never stored in YAML or accepted as command-line options; provision the named environment variable through your service or secret manager. TLS verification is enabled, redirects/retries are disabled, and successful uploads require HTTP 2xx with a valid JSON acknowledgement containing `success: true`.

For a tar script, configure a stand-alone drive with `read_only: true`:

```bash
lto-squiz -c ./before.yaml
tar_status=0
tar -cvf /dev/nst0 /path/to/data || tar_status=$?
lto-squiz -c ./after.yaml
exit "$tar_status"
```

Prefer generic SCSI paths for metadata and non-rewinding `/dev/nstN` paths for tar. Avoid `/dev/stN` paths whose close behavior can rewind independently of the MAM read.

Linux can expose physical and emulated tape libraries together, including devices with similar IBM inquiry names. Check `lsscsi -gt` and the resolved `/sys/class/scsi_generic/sgN/device` path when selecting hardware. Pair the changer with its actual drive, and prefer `/dev/tape/by-id/` aliases that resolve to generic SCSI nodes so enumeration changes do not select a different device. A manual bay confirmation does not establish that an arbitrary drive belongs to that library. Use `!(CLN*)*` to exclude cleaning cartridges when scanning data tapes.

Exit codes: 0 success/setup/help, 1 configuration/device/fatal operation error, 2 invalid CLI arguments, 3 saved report with HTTP failure, 4 completed with continued per-tape failures, 130 observed interruption.

## Build and qualification

Use the existing Visual Studio 2022/vcpkg build on Windows. Standard libraries include CLI11, yaml-cpp, libcurl, nlohmann/json, spdlog, Boost UUID and Linux libsgutils2. Unix builds use POSIX fnmatch from libc; Windows uses the pinned MIT glob header and installs its license.

On Ubuntu:

```bash
sudo apt-get install cmake ninja-build g++ libcli11-dev libyaml-cpp-dev libncurses-dev \
  nlohmann-json3-dev libspdlog-dev libcurl4-openssl-dev libboost-dev libsgutils2-dev openssl python3 python3-pyte
cmake -S . -B build/linux -G Ninja -DLTO_SQUIZ_BUILD_DESKTOP=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux --parallel
ctest --test-dir build/linux --output-on-failure
```

Fedora additionally uses `ncurses-devel`, `yaml-cpp-devel` and test-only `python3-pyte` alongside the other development libraries. Linux archives require compatible system runtime libraries and libc; they are not universal static binaries.

Synthetic tests cover configuration safety, wildcard selection, MAM buffers, robot state transitions, delayed ejection, error/cancellation cleanup and HTTPS delivery. Physical qualification on an IBM 3572-TL library with an IBM ULT3580-HH5 drive completed a full scan of seven LTO-5 data cartridges: seven distinct JSON reports, zero failures and six LTFS detections. The test also returned an initially loaded tape to a verified free slot when its original slot was unknown, verified every subsequent read/return cycle, and released owned reservations. Cleaning cartridges were excluded and Squiz CM user-data writes were disabled. CI does not access real tape hardware.

## Linux packages and manual

RHEL 9 / Rocky Linux 9 builds produce an x86_64 RPM with the CLI, `man lto-squiz` and license notices. The workflow builds against Rocky 9 runtime libraries and records their RPM dependencies; EPEL/CRB may be needed for dependencies. Installing does not start scanning or grant CM update permission. Review YAML before running it.

For local packaging on a compatible RPM build host:

```sh
cmake -S . -B build/rpm -G Ninja -DLTO_SQUIZ_BUILD_DESKTOP=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build/rpm --parallel 2
ctest --test-dir build/rpm --output-on-failure
cpack --config build/rpm/CPackConfig.cmake -G RPM -B dist
```

An isolated builder is supplied in `packaging/rpm.Containerfile`; build with `podman build -f packaging/rpm.Containerfile -t lto-squiz-rpm .`. Under WSL installations lacking bridge/nftables support, add `--network=host`. No tape devices are exposed to this builder. Package generation never scans or writes physical media.

The Fedora and RHEL/Rocky RPMs are named `lto-squiz-cli`. Run `lto-squiz` after installation. Upgrading replaces the earlier `lto-squiz` RPM.

## Windows WinGet package

`scripts/package.ps1` creates a separate CLI ZIP containing `lto-squiz-cli.exe` and licenses. The `GazillaByte.LTOSquiz.CLI` manifests reference only this ZIP. The desktop app and RFID DLLs remain in the full portable ZIP and MSIX. `scripts/package-winget.ps1` regenerates manifests from the CLI ZIP. `scripts/validate-winget.py` checks the schemas, package identity, SHA-256, command name and allowed files.

The generated manifests reference the matching GitHub release ZIP URL. Upload the exact ZIP for the release before installing from these manifests; build artifacts alone are not public release URLs. Catalog submission to microsoft/winget-pkgs is a separate publishing step, and is not performed by the build. Generated YAML remains under ignored `dist/`, not in source control.

Library setup never asks for a single Squiz barcode. During an explicitly enabled update, each cartridge uses its own library barcode (or MAM barcode if no physical label is available) only when its existing Squiz barcode is empty. Existing nonempty Squiz barcodes are preserved. Legacy `cm_update.barcode` values are ignored for library configurations; explicit barcode patches remain a stand-alone option.

A medium error from TEST UNIT READY does not by itself prove that CM is unreadable. Squiz logs that error and attempts the separate READ BUFFER operation; busy, reservation and hardware errors still stop that attempt. If an already-loaded startup tape reports a medium error, explicit startup-return permission still allows an ordinary unload/verified return. No reset, reservation preemption or removal-protection override is used.

## Startup and detailed diagnostics

Live runs begin with `LTO-Squiz <version>`, then identify the configured mode, changer, selected drive/bay mappings, barcode filter, CM-write permission, startup-unload policy, JSON location and HTTP enablement. `--verbose` also shows resolved inquiry identities, occupied inventory elements, selected cartridges, read-buffer sizes and delivery stages. Authentication values and endpoint URLs are not printed. After the plain version banner, console and file messages include local date/time to whole seconds and the UTC offset, in normal and verbose mode.

Library insertion waits for the drive's normal autoload instead of sending an unconditional LOAD. Transient "medium not present" can be polled after a verified robot insertion; stand-alone missing-media checks still fail promptly. A single LOAD is sent only if the drive explicitly requests initialization. All waits are bounded and cancellable; mapping or hardware faults are not overridden.

## Fedora package preparation

`packaging/fedora/lto-squiz-cli.spec` builds the CLI with Fedora's CMake macros, system libraries, libc fnmatch, license notices and the man page. Its check phase runs synthetic device, PTY and localhost HTTPS tests. Native Fedora binary RPMs and source RPMs are separate from the Rocky/RHEL build; never install Fedora binaries as an EL9 substitute.

`scripts/create-source-archive.py` creates a local source preview containing policy-approved tracked/unignored files, including current edits. Generated configurations, scan data and private correspondence are excluded. Before formal Fedora review, publish a versioned upstream source release matching the spec's Source0; the current preview must not be represented as byte-identical to an older published tag. A spec/SRPM build is preparation, not acceptance into Fedora's repositories.


Reports saved by both Windows and Linux CLI builds use `.squiz` filenames. Their content and HTTP content type remain UTF-8 JSON (`application/json`). Copy the files to Windows and open them with the desktop application to view named fields in its property grid.


### Recovering a host removal lock

If an authorized unload returns `5/53/02` (medium removal prevented), Squiz logs the cause, sends PREVENT ALLOW MEDIUM REMOVAL with PREVENT=0 on the current connection and retries unload once. This works for both startup return and normal scan cleanup, including read-only CM mode. It does not clear other initiators’ locks or reservations. A failed unlock or still-blocked unload stops before any return robot move. Ordinary successful unloads do not change removal control.

CM write verification identifies differing attribute IDs and descriptor/length/content offsets without dumping private payloads. The write may already have completed; it is never retried or rolled back automatically. Errors from loaded-tape processing are labelled separately from the initial MAM read.

## Unassigned tapes after scanning

Enter the full HTTPS list URL in the setup helper or set `http.unassigned_url` in the existing `http` section. For example, use `https://example.org/api/v1/tapes/unassigned` without a query string. Leave it blank to skip the lookup. It works with uploads disabled. Both services share `http.user`, `http.password_env` and `http.ca_bundle`. If both URLs are configured they must have the same HTTPS host and port.

After all scans and uploads finish and the devices have been released, the CLI fetches the authenticated user's full unassigned inventory. This can include earlier uploads. The count and table go to standard output even without `--verbose`. Logs and diagnostics stay on standard error and in the optional log file. Each tape requires a CM-ID and server UUID. Missing optional values appear as `-`. An empty inventory prints only the zero count.

```text
Unassigned tapes: 2
CM-ID     Tape UUID                             Manufacturer  Manufactured  LTO Generation  Barcode
--------  ------------------------------------  ------------  ------------  --------------  -------
00ABC123  a500fbe9-57be-43ed-8662-9ed748d2e8bd  FUJIFILM      2024-03-15    LTO-9           EX0001L9
ABCD0012  cd041379-e88e-405e-8b53-f6a8a9206449  HP            2018-09-07    -               -
```

The lookup also runs after a scan or upload failure. Its result never replaces the scan exit code. If a page fails, the CLI warns and discards the incomplete list. Cancellation, setup mode and a blank list URL skip the query. Listing tapes does not assign them or modify cartridge memory.
