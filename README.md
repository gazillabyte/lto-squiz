# LTO Squiz

**Have a squiz inside your tapes.**

LTO Squiz is an open-source toolkit for reading LTO cartridge memory. Use the Windows desktop client with an RFID reader, or the Windows/Linux CLI with stand-alone tape drives and libraries. Explore cartridge identity, usage and LTFS metadata, save `.squiz` reports and share the results with your own applications.

Version **1.0.7** · Copyright (c) 2026 **GazillaByte** · [MIT license](LICENSE)

[User guide / Wiki](https://github.com/gazillabyte/lto-squiz/wiki) · [Security policy](SECURITY.md)

Version 1.0.7 adds a Rust crate for raw CM transfer sizing and JSON report validation. CMake can build it alongside the Windows desktop and Windows/Linux CLI. See the [release notes](CHANGELOG.md) and [libsquiz build instructions](libsquiz/README.md).

## Tape-drive and library CLI

Use `lto-squiz` on Linux or `lto-squiz-cli.exe` on Windows to read raw CM through a compatible IBM ULT3580 tape drive, save UTF-8 JSON and optionally POST it to an HTTPS endpoint. A library scan can inventory occupied storage slots, load each cartridge into a selected drive, read its CM and return it to its original slot before continuing.

```bash
# Interactive device selection; finish by saving a YAML configuration.
lto-squiz

# Run the saved configuration, for example before or after tar.
lto-squiz -c lto-squiz.yaml
```

The curses helper discovers libraries and tape drives and saves device selection, one or more drive mappings, barcode filtering, report paths and optional HTTP settings using yaml-cpp. Use arrow keys for choices, Space to select drives and Enter to continue. A sole library or drive is selected automatically and shown on a confirmation screen. Read-only is the default: cartridges can be loaded, moved, read and returned, while writing our user data to CM is disabled. A library scan cycles matching storage tapes through selected drives and returns them to a verified storage slot. Optional `move_media: false` independently limits reads to already-loaded tapes. Explicit opt-in can record a Squiz barcode and scan UUID/timestamp in CM, with ownership checks and readback verification. Tape-data writes remain disabled. See the [CLI guide](cli.md). The CLI reads live cartridge memory on IBM ULT3580 drives using SCSI `READ BUFFER` (05h or 20h). It checks the header and requires a complete raw image. Unsupported drives and failed reads produce no report or upload.

![LTO Squiz showing cartridge tabs, LTFS badges, mount history and a scan notification](docs/images/lto-squiz.png)

## What you can do

- **Identify cartridges:** view the manufacturer, tape serial number, LTO generation and manufacture date when available in the CM.
- **Explore usage:** inspect the lifetime thread count, recorded drive identities, mount history and supported usage statistics.
- **Recognize LTFS:** display an LTFS badge and supported volume metadata when a compatible LTO-5-or-newer cartridge contains verified LTFS information.
- **Scan automatically:** choose a polling interval of 5, 10, 20 or 30 seconds. A new tape triggers a full read; **Check now** refreshes the current tape on demand.
- **Compare tapes:** browse angled tabs, expand property groups and drag a tab into its own window. Rescanning a known tape refreshes its existing view.
- **Export useful data:** save a UTF-8 `<CMChipID>.squiz` report for each successfully read cartridge, with only the fields that have data.
- **Connect your systems:** send the report to an HTTPS endpoint, process it through a callback DLL, or use the local JSON directly.
- **Stay informed:** receive scan-completion notifications and open diagnostic logs directly from a failure notification.

## One report format across clients

The Windows desktop and Windows/Linux CLI call exactly the same `CmDecoder::create_json(CmRead, ReportMetadata)` method in `libsquiz`. Reader adapters acquire cartridge data; clients save, display or deliver the result without constructing their own JSON.

- `metadata` records the scanner/model, schema/software versions, generated event UUID, UTC epoch creation time and observed read/update/leader states. Update and leader observations use true, false, unknown or inapplicable.
- `tape.app.ltfs` and `tape.app.squiz` contain recognized application records. Standard host labels are decoded by name even without LTFS. Unknown application records retain attribute IDs, formats and exact payload bytes under `tape.app.unknown` for future support.
- Only available cartridge fields are emitted. RFID and SCSI use the same decoder for mount-statistics pages. A scan without a verified CM-ID fails before saving or uploading.
- Host device paths, current drive identifiers, changer/slot information, external barcode fallbacks and drive-dependent vendor enrichment are excluded from reports. Operational device information remains in logs.
- Desktop grids display epoch timestamps in the local timezone; saved JSON and HTTP payloads retain integer UTC epoch seconds. LTFS date text without a timezone stays unchanged.

The common `parse_json()` checks structural landmarks without depending on field order or validating every optional value. For schema details and migration from the previous root `ltfs` / `tape.squiz` paths, see the [report guide](docs/wiki/Reports-and-JSON.md) and [endpoint specification](endpoint-license.md). Receivers must support the updated metadata and application layout.

Every report requires `tape.cm.chipid` in RF byte order, formatted as eight uppercase hexadecimal characters. Each scan replaces the local `<CMID>.squiz` file for that chip and receives a distinct event UUID.

## Inexpensive reader hardware

ACR122U-style USB NFC readers provide an inexpensive way to access LTO cartridge memory with supported hardware. LTO Squiz includes an ACR122/Kmoon reader backend and a separate VeriTape USB serial backend.

![Example retail listing for an ACR122U-style USB NFC reader](docs/images/acr122u-reader-example.png)

*An example of the ACR122U-style hardware sold by several retailers. The listing illustrates the reader type; compatibility depends on the device electronics, USB identity and firmware rather than its retail name.*

| Reader family | Included module | Connection |
| --- | --- | --- |
| Supported ACR122/PN532 devices, including the tested Kmoon reader | `lto-squiz-kmoon.dll` | Windows PC/SC |
| Supported VeriTape cartridge readers | `lto-squiz-veritape.dll` | Automatically discovered USB COM port |

Readers are discovered through DLLs in the `reader-dll` folder. The first matching reader is selected at startup. For hardware details, see the [reader framework](reader-dll-framework.md) and [VeriTape compatibility guide](veritape-reader.md).

## Get started

1. Download the portable ZIP from the [latest release](https://github.com/gazillabyte/lto-squiz/releases/latest) and extract the complete archive.
2. Connect a supported reader and run `lto-squiz.exe`. Keep the worker EXE beside it and the reader DLLs in `reader-dll`.
3. Place the cartridge's CM chip over the reader antenna. LTO Squiz runs in the Windows notification area and checks for a tape automatically.
4. Use **Find scanner** to detect a newly connected reader or **Check now** to rescan a tape. The tray **Options** menu contains connection settings, the polling interval and CM updates.

The portable build requires Windows 10 version 2004 or later. The release also includes checksums and an **unsigned MSIX** for packaging/signing workflows; use the portable ZIP for the ready-to-run build.

Reports are saved under `%LOCALAPPDATA%\GazillaByte\LTO Squiz`. With no endpoint or active DLL callback configured, successful scans open in the tabbed details window. **Close all windows** closes the displayed results.

For the CLI, install the release RPM on RHEL/Rocky Linux 9 or Fedora, or use `lto-squiz-cli.exe` from the Windows ZIP. Run without arguments to create YAML, then run with `-c PATH`. See the [Desktop client guide](https://github.com/gazillabyte/lto-squiz/wiki/Desktop-Client) and [CLI guide](https://github.com/gazillabyte/lto-squiz/wiki/CLI-Client).

## Built to extend

LTO Squiz separates reader hardware, CM interpretation and application integration so each can evolve independently.

### Add another reader

Implement the public [reader DLL interface](include/lto_squiz_detector.h) using the [common framework](reader-dll-framework.md). A reader backend discovers hardware, checks for a chip and returns raw CM bytes. The executable's shared `CmDecoder` handles interpretation and JSON, so a new reader can reuse the existing reporting and UI.

Reader modules run in a separate worker process with bounded operations. In a portable installation, users can exit the app and remove modules for readers they never intend to use; restore the DLL later to add that reader back.

### Send reports to an API

Configure an HTTPS URL, user ID and password in Connection settings. Successful reads can POST the same JSON saved locally, using HTTP Basic authentication. Set **Unassigned tapes URL** to check the authenticated account at startup, independently of uploads. Both URLs and the shared login are stored in **Windows Credential Manager**. The CLI queries `http.unassigned_url` after scanning and prints a table of the account's unassigned tapes. Leave both URLs blank to stay offline.

The receiver returns JSON with `success`, optional `outcome`, `message` and `notes`; acceptance requires HTTP 2xx and `success: true`. The desktop displays endpoint feedback and the CLI prints it. See the [endpoint and JSON specification](endpoint-license.md) for both request and response contracts, field definitions and synthetic examples.

### Build a callback DLL

Use the [callback template](templates/callback/README.md) to integrate with an existing application or service. The callback receives the saved JSON as a Windows `IStream` and can return a UTF-8 message for the scan notification. Explicit initialization and shutdown functions provide a lifecycle for your integration.

The supplied template returns `RESULT_DUMMY`, making it easy to build and deploy before adding integration logic. See the [callback contract](callback.md) for the complete API.

### Extend decoding and presentation

The separate [`CmDecoder` class](decoder.md) validates raw CM layouts and creates the report. Shared decoding keeps results consistent across reader types. Display labels and descriptions come from resources, while stable lowercase JSON keys keep integrations independent of UI language.

## Build from source

Use Visual Studio 2022 with Desktop development with C++, MFC/ATL, the Windows SDK, CMake 3.24 or later and vcpkg. General-purpose dependencies include spdlog, Boost.CRC, nlohmann-json and libcurl, pinned through the vcpkg manifest.

```powershell
$env:VCPKG_ROOT = 'C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\vcpkg'
cmake --preset windows-x64
cmake --build --preset release
ctest --preset release
& .\build\vcpkg\Release\lto-squiz.exe
```

Run `scripts/generate-vs2022.ps1`, then open [LTO-Squiz.slnf](LTO-Squiz.slnf) to edit code and Windows resources. Use `scripts/package.ps1` to create the unsigned MSIX after a Release build.

The [GitHub Actions workflow](.github/workflows/build.yml) builds Release x64, runs the tests and produces portable ZIP/MSIX artifacts with SHA-256 checksums on pushes, pull requests, version-tag pushes and manual requests.

## Documentation

- [Reader DLL framework](reader-dll-framework.md)
- [CM decoding and supported layouts](decoder.md)
- [Endpoint and JSON specification](endpoint-license.md)
- [Proposed API for listing unassigned tapes](endpoint-license.md#list-unassigned-tapes)
- [Callback DLL contract and lifecycle](callback.md)
- [Development, UI and localization conventions](development.md)
- [Release notes and hardware qualification status](CHANGELOG.md)
- [Protocol reference documents](docs/references/README.md)

## License

Copyright (c) 2026 GazillaByte. LTO Squiz is open source under the [MIT license](LICENSE). Third-party code retains its own attribution and licenses; see [third-party notices](third_party/README.md). Packaged builds include the dependency license notices.

### Reuse the decoder

[libsquiz](libsquiz/README.md) is the portable C++17 library shared by the Windows tray app and tape-drive CLI. Integrations can decode raw CM memory or standard SCSI MAM attributes and create the same JSON reports, including LTFS identification and optional drive/library provenance. It uses nlohmann/json and builds independently of readers, SCSI transports and the user interface.

Optional [Squiz CM application data](cm-application-data.md) shares a 128-byte format between the desktop and CLI. Desktop users can enable it in the tray menu; the choice is saved in the current-user registry. New desktop registrations prompt for a barcode. Registration UUIDs remain unassigned until their mapping/sharing mechanism is defined.

Linux builds include a `lto-squiz(1)` man page, and release builds produce the `lto-squiz-cli` RPM for RHEL 9 / Rocky Linux 9. Fedora uses the same RPM name. The Linux command remains `lto-squiz`. The Windows WinGet package `GazillaByte.LTOSquiz.CLI` contains only `lto-squiz-cli.exe` and licenses. Use `-v` / `--verbose` with the CLI to see LTFS and valid Squiz-data detection for each CM read.
