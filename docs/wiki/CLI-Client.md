# Windows and Linux CLI

The CLI reads cartridge MAM through stand-alone tape drives or library changers and drives. Windows uses `lto-squiz-cli.exe`; Linux uses `lto-squiz`. RFID reader DLLs are for the desktop client, not the CLI.

## Create a configuration

Run without arguments in an interactive terminal:

```bash
lto-squiz
```

On Windows:

```powershell
.\lto-squiz-cli.exe
```

Use arrow keys for choices, Space to select drives, Enter to continue and Esc to cancel. A sole library/drive is automatically selected and shown. The helper asks about stand-alone or library operation, drive/bay mapping, barcode filter, report directory, logging, optional HTTP and independent permissions for CM updates, full loading and startup unloading. Review the complete answers, then choose where to save the YAML. Saving does not start scanning.

For multiple devices, check manufacturer/model/serial and physical cabling. Match each drive to its library bay. Element numbers are SCSI robot addresses, not drive names. Do not pair a physical changer with a similarly named virtual drive. Prefer stable `/dev/tape/by-id/...-sg` paths on Linux.

## Run the saved configuration

```bash
lto-squiz -c ./lto-squiz.yaml --verbose
```

```powershell
.\lto-squiz-cli.exe -c .\lto-squiz.yaml -v
```

`-h` / `--help` shows all command-line options; `--version` prints the version. Operational settings live in YAML. Verbose mode adds device/inventory/read/delivery diagnostics and reports whether LTFS and valid Squiz data were detected before any optional update. Console/file logs have whole-second timestamps and UTC offsets.

## Stand-alone drive

Select stand-alone operation in the helper and choose the drive. The live run reads the inserted cartridge, saves a report and optionally uploads it. `read_only: true` prevents Squiz user-data writes. A drive may already have loaded/threaded a tape; reading MAM cannot undo that operation.

## Scan a whole library

Select the changer and one or more correctly mapped drives. Keep `move_media: true`, and use `barcode_filter: '*'` for all storage cartridges or `'!(CLN*)*'` to exclude labels beginning `CLN`. Exclude cleaning and incompatible cartridges. Matching is case-sensitive; the exclusion syntax is a whole-pattern shorthand, not full Bash extglob.

The scanner inventories storage slots, selects matching occupied slots, cycles cartridges through the selected drives and returns each before report delivery. Drives take turns; this version does not read several simultaneously. If the original return slot is unusable, a verified free accessible storage slot can be used and is recorded. Import/export slots and cartridges in unselected drives are not scanned.

An already-loaded tape is unloaded only with explicit startup-unload permission. Coordinate operations with backup jobs: a ready drive is not proof that it is unused. Squiz respects busy devices, other reservations and removal protection. On failure/cancellation it attempts safe return of an owned cartridge. `continue_on_error: true` continues only after that return is verified; uncertain media locations stop the run.

## Three independent permissions

| YAML setting | Default | Meaning |
| --- | --- | --- |
| `read_only` | `true` | No Squiz CM user-data writes. Moving/loading/reading tapes is still allowed. |
| `allow_full_load` | `false` | Require CM-only unthreaded access; do not silently fall back to full loading. |
| `allow_startup_unload` | `false` | Do not unload a tape found in a selected drive at startup. |
| `move_media` | `true` | Library traversal is allowed; set false for already-loaded tapes only. |

With `allow_full_load: false`, unsupported CM-only access fails before cartridge insertion. With explicit `true`, normal loading can be used if needed; it can change drive-maintained mount counts/history even with `read_only: true`. Logs report confirmed unthreaded access, observed threading/full load or unknown status. They cannot establish whether the drive internally read particular header blocks. See [CM updates](Squiz-CM-Updates) for the separate write permission.

## YAML example

This is a synthetic stand-alone configuration. Generate actual device mappings with the helper:

```yaml
version: 1
changer: ''
read_only: true
move_media: true
allow_full_load: false
allow_startup_unload: false
barcode_filter: '*'
output_dir: cm-reports
log_file: squiz.log
timeout: 300
transport_element: -1
continue_on_error: false
drives:
  - device: /dev/tape/by-id/EXAMPLE-drive-sg
http:
  url: ''
  unassigned_url: ''
  user: ''
  password_env: LTO_SQUIZ_PASSWORD
  ca_bundle: ''
```

Library configurations add a changer path and `element` / `confirmed_mapping` for each drive; the helper fills these from actual discovery and your selection. Relative report/log/CA paths resolve against the YAML directory. Unknown/duplicate keys and invalid mappings are rejected before device access.

## Reports and HTTP

Every report requires `tape.cm.chipid` in RF byte order, formatted as eight uppercase hexadecimal characters. Each scan replaces the local `<CMID>.squiz` file for that chip and receives a distinct event UUID.

An empty `http.url` disables scan uploads. For HTTPS, set the endpoint, user, password environment-variable name and optional CA bundle. Provision the secret in your environment/service manager, never in YAML or command-line arguments. Reports save before HTTP POST; TLS checks are enabled, redirects and automatic retries are disabled. Reports contain agreed `metadata` and cartridge-derived fields only. Host paths, current drive serial/revision, changer/slot fields, external barcode fallbacks and drive-dependent vendor enrichment have been removed. Operational hardware information remains in logs.

## Use before or after tar

Configure a stand-alone drive and separate report directories for `before.yaml` and `after.yaml`:

```bash
lto-squiz -c ./before.yaml || exit $?
tar_status=0
tar -cvf /dev/nst0 /path/to/data || tar_status=$?
lto-squiz -c ./after.yaml
exit "$tar_status"
```

Use the generic SCSI device for metadata and the non-rewinding tape node for tar. Squiz does not read backup files or LTFS indexes to construct its MAM report.

For full settings and build details see the [CLI reference](https://github.com/gazillabyte/lto-squiz/blob/main/cli.md), or `man lto-squiz` on Linux. See [Troubleshooting](Troubleshooting) and [Reports and JSON](Reports-and-JSON).

## Changes in 1.0.3

Desktop and CLI call exactly the same `CmDecoder::create_json(CmRead, ReportMetadata)` method. `metadata` records scanner/model, schema/software version, an internally generated event UUID and UTC epoch creation time, transport and observed read/update/leader states. `cmupdated` and `leaderloaded` use true, false, unknown or inapplicable. The CLI reads live cartridge memory on IBM ULT3580 drives using SCSI `READ BUFFER` (05h or 20h). It checks the header and requires a complete raw image. Unsupported drives and failed reads produce no report or upload.

Application data uses `tape.app.ltfs`, `tape.app.squiz` and `tape.app.unknown`. Standard non-LTFS labels are decoded by name. Unknown application attributes retain their exact payload as hex for future decoder support. The shared parser checks basic report structure, independently of key order.

The helper displays each setting's YAML key and reviews all values before saving, including `allow_full_load`. CM updating (`read_only: false`), full loading and startup unloading are separate permissions. CM writes default off. When an unload fails specifically because of the current host's removal lock, Squiz allows removal and retries unload once; persistent locks, reservation conflicts or uncertain cartridge positions stop movement. CM write verification failures identify differing attributes without retrying or rolling back an uncertain write.

If an HTTPS receiver returns 422, check that its report validator supports the metadata/application layout in the [endpoint specification](https://github.com/gazillabyte/lto-squiz/blob/main/endpoint-license.md). A local `.squiz` report is retained even when delivery fails. `password_env` is the name of a variable containing the password, never the password itself.

Endpoint replies are JSON acknowledgements: HTTP 2xx and `success: true` are both required. The CLI prints optional server `outcome`, `message` and `notes`. Missing/malformed acknowledgements and application-level rejection retain the report and fail delivery; see [uploads](Connection-Settings-and-Uploads).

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
