# LTO Squiz

Version **1.0.1**. Copyright (c) 2026 GazillaByte; licensed under MIT.

![LTO Squiz with tape tabs, LTFS badges, mount history and a scan notification](docs/images/lto-squiz.png)

LTO Squiz is a Windows tray utility for discovering RFID readers compatible with LTO cartridge memory. It detects a supported reader, calls that reader DLL to check for a CM chip, and reports both results in one notification-area balloon.

## Startup and reader discovery

LTO Squiz starts in the Windows notification area. The Microsoft Store package uses a Windows startup task to launch the app at sign-in after the user opens it for the first time. Users can change this setting under **Settings → Apps → Startup**. [Windows startup task documentation](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/desktop-to-uwp-extensions#start-an-executable-file-when-users-log-into-windows)

1. At startup, the app finds the `lto-squiz-*.dll` files in the `reader-dll` subdirectory beside its executable. Each DLL handles one reader type. For example, `reader-dll\lto-squiz-kmoon.dll` handles supported Kmoon/ACR122 readers, and `reader-dll\lto-squiz-veritape.dll` handles verified VeriTape USB serial readers.
2. The app starts its hidden `lto-squiz-reader-worker.exe` helper, which loads the DLLs one at a time in filename order and calls the exported `check()` function. The function reports whether that DLL supports an attached reader and supplies the reader's display name on success.
3. The first successful check selects the reader DLL, which stays loaded in that worker for presence polling and raw CM reads. The worker calls its `detect_cm()` export with the detected reader name. If none succeeds, discovery ends after the last DLL has been checked and can be retried on the next poll.
4. The app displays one of these balloons on the notification-area icon.

   | Result | Balloon text |
   | --- | --- |
   | Supported reader found | `Discovered RFID reader <name>. Ready to scan.` |
   | No supported reader found | `No supported RFID reader discovered.` |

`<name>` is replaced with the display name reported by the successful detector.

See [VeriTape support and compatibility](veritape-reader.md). The tested CMR 7.04.0 reader reads LTO-4 CM successfully; VeriTape specifies a hardware upgrade for LTO-6 support on firmware below 7.7.0. Unsupported full reads fail without creating a partial JSON report.

Reader DLLs and PC/SC calls run outside the tray process. Discovery/presence checks time out after 15 seconds; a complete raw read has a 90-second limit. On timeout or worker crash, the operation fails without replacing the last good JSON; a later poll starts a fresh worker. Exit cancels an in-progress reader operation immediately. A Windows job object also ends the worker if the tray process crashes, preventing an orphan from retaining the reader. Normal idle shutdown asks the worker to exit cleanly; a blocked worker is terminated as a whole process. Keep the helper EXE beside the main EXE when installing or copying the app.

The ACR122 connection is retained across presence checks and full reads, reserving that reader for LTO Squiz while it is running. Firmware auto polling is suspended once for that connection; individual probes restore RF registers without reenabling firmware polling. Normal shutdown explicitly calls the DLL's `close_reader` export outside the Windows loader lock, restores the saved polling setting, disconnects the reader, and releases its PC/SC context. That cleanup is bounded to two seconds before process containment takes over. Failed transport handles are invalidated; further configuration commands are suppressed on that handle. A live worker is reused after a reported reader error so a replacement worker does not compete with a connection the old worker still owns.

Worker isolation bounds app shutdown and retries. It cannot guarantee recovery of a wedged Windows reader driver or override access held by another smart-card application. Such conditions remain visible in the log; the app does not restart Windows/authentication services or change their configuration.

When a reader is found, the same balloon includes a second line: `CM chip detected.`, `No CM chip detected.`, or `CM detection failed. See discovery log.` Older reader DLLs without `detect_cm` remain usable for reader discovery and report `Reader DLL does not support CM detection.` The tray menu also shows the CM result.

## First-release scope

Successful scans also support the optional [callback DLL](callback.md), with a buildable [dummy template](templates/callback/README.md). If neither HTTP nor a DLL scan callback is attempted, a nonmodal, read-only JSON property grid opens. One results window holds an angled Visual Studio-style tab for each tape. New tape scans add/select a tab; rescanning a known tape refreshes its tab. Drag a tab out to detach its grid into a separate dialog. **Close all windows** and app exit close the results window and all tabs.

The current version discovers readers, polls CM identity, reads raw memory when the tape changes, decodes supported fields in the executable, saves `<CMChipID>.json`, and optionally sends it to a configured HTTPS endpoint. Right-click the tray icon to select a polling interval of 5 (default), 10, 20, or 30 seconds, open Connection settings, or open the JSON folder. URL, user ID, and password are stored together in Windows Credential Manager at `GazillaByte.LTOSquiz.Upload.Connection`; `settings.json` contains preferences such as the poll interval. Legacy connection settings migrate automatically. A blank endpoint saves locally without sending anything. See [endpoint-license.md](endpoint-license.md) for the request and JSON contract.

Full scan completion produces a balloon using the app icon: success with available cartridge details, or failure with a pointer to the log. Generation is shown only when decoded, LTFS only when positively identified on LTO-5+, and usage count only when available from a verified source. Unchanged identity polls do not repeat full scans or completion balloons. Upload failure is reported separately from successful scanning and local JSON creation.

Clicking a failed scan/detection balloon opens the discovery log in the Windows default application for `.log` files. Failure balloons show **Click to open the log**. Successful scans and clean no-tape results do not open the log when clicked.

An unchanged chip does not trigger another full read, JSON write, or upload. Removal followed by reinsertion starts a new event. Failed raw reads are retried on a later poll; failed uploads retain the local JSON without automatic resubmission. Reader I/O runs in the background and is serialized: a full memory read can delay a scheduled presence check.

**Check now** is an explicit refresh: it performs a full read even if the same tape remains present, replaces that tape's JSON, and uses the configured delivery behavior. A request made during other work is queued once. Automatic polls continue to skip unchanged tapes. A manual absence/error displays its result and retains the existing JSON; a failed read never replaces the file with a partial report.

Manufacturer, cartridge serial, manufacture date, and generation are decoded only from a validated protected manufacturer page. CM capacity alone does not establish tape generation. JSON contains only fields with data; unknown values and empty sections are omitted. LTFS information is included only for a known LTO-5-or-newer cartridge with a valid LTFS application marker, and no negative/absent LTFS status is added to the icon notification. The LTFS decoder supports the documented MAM attributes, but mapping physical CM application-page storage to those attributes still requires verified LTO-5+ layout details and test media. Until available, unavailable LTFS and barcode fields are omitted.

The separate [`CmDecoder` class](decoder.md) creates the complete JSON through `create_json()`. Its native adaptation of the downloaded MIT decoder supports both legacy and newer manufacturer/usage layouts, with page/table checks and version checks. Supported reports also include usage snapshots and verified status fields. The executable remains Copyright GazillaByte; upstream attribution is retained and packaged.

All report keys are lowercase, for example `creator`, `cm`, `ltogeneration`, and `usagecount`. Values retain their case. Cartridge identity is grouped under `tape`: `tape.manufacturer`, `tape.serial`, and `tape.cm`. `tape.cm.type` is a number identifying the CM transponder type, while `tape.ltogeneration` identifies the tape generation. The raw cartridge-type code is kept internal.

The connection dialog uses Microsoft's MFC property-grid control in a Visual Studio light appearance: no headers or gridlines, three description rows, inline editing, and a masked password. The app icon appears in the dialog title bar.

## Build and run

Requires Windows 10 version 2004 or later, Visual Studio 2022 with Desktop development with C++, the MFC/ATL component for the installed x64/x86 build tools, the Windows SDK, CMake 3.24 or later, and vcpkg. Dependencies are declared in `vcpkg.json` with a pinned registry baseline. Prefer established vcpkg libraries for general-purpose functionality; use Microsoft SDK/MFC controls for Windows integration. Logging uses spdlog.

In PowerShell, set `VCPKG_ROOT` to your vcpkg installation. For the Visual Studio bundled installation:

```powershell
$env:VCPKG_ROOT = 'C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\vcpkg'
cmake --preset windows-x64
cmake --build --preset release
ctest --preset release
& .\build\vcpkg\Release\lto-squiz.exe
```

Keep `lto-squiz.exe` beside the `reader-dll` directory, with `lto-squiz-kmoon.dll` inside that directory. Discovery searches only `reader-dll`, independently of the current working directory; a missing or empty directory yields no supported reader. Release builds statically link their runtime and dependencies. A second instance exits while the first is running. Windows notification settings can suppress or delay the balloon.

For a console discovery report without a tray icon, run `build\vcpkg\Release\lto-squiz-probe.exe`. Its exit codes are 0 for a match, 1 for no match, and 2 for an unexpected host error.

If the reader is discovered but tape detection says **Reader busy or unavailable**, Windows is rejecting access before RF commands can run (`SCARD_E_SHARING_VIOLATION`). Close other smart-card tools or reconnect the reader's USB cable. The app retries on its polling interval. `lto-squiz-probe.exe --reader-status` reports Windows' reader-state flags and tests the supported connection modes without reading or writing CM memory. An unavailable state is distinct from an empty reader or a negative CM detection result; a process merely loading `winscard.dll` does not prove it owns the reader.

## GitHub builds

[Windows build](.github/workflows/build.yml) runs on every branch push, pull request, `v*` tag push and manual **Actions → Windows build → Run workflow** request. It uses Windows Server 2022 / Visual Studio 2022, bootstraps vcpkg at the manifest's pinned baseline, builds Release x64 and runs all tests. CI tests simulate reader hardware; they do not qualify physical readers.

Download `lto-squiz-1.0.1-windows-x64` from the successful run's **Artifacts** section. It contains a portable ZIP, an unsigned MSIX and SHA-256 checksums. The ZIP includes the main EXE, worker EXE, both reader DLLs under `reader-dll`, the dummy callback DLL and license notices. Extract the complete ZIP together. The MSIX requires signing before installation. No signing secrets are needed for the build.

The configured Git remote is `https://github.com/gazillabyte/lto-squiz.git`. Commit the source and workflow, then push the branch to trigger the build. For this release, tag the committed version `v1.0.1` and push that tag. The workflow rejects a release tag that does not match `vcpkg.json`. Artifacts are attached to Actions runs; the workflow does not automatically publish a GitHub Release.

## Visual Studio 2022 resource editing

Run `scripts/generate-vs2022.ps1`, then open [LTO-Squiz.slnf](LTO-Squiz.slnf) in Visual Studio 2022. The generated full solution is `build/vcpkg/lto_squiz.sln`. Select Release/x64. Under the `lto-squiz` project's **Resource Files**, open `src/app.rc` to edit `IDD_CONNECTION` in the resource editor, and open `assets/LTO-Squiz.ico` to edit the icon. The grid rectangle in the resource is a placeholder replaced by the property-grid control at runtime. Row definitions and descriptions are in `src/settings_dialog.cpp`. Edit these source files; CMake regenerates the project files.

## Removing unused reader DLLs

In an unpackaged installation in a writable folder, users may remove DLLs from `reader-dll` for readers they never plan to use. Exit LTO Squiz first, delete only the unwanted reader DLLs, then restart the app. Keep the DLL for every reader that should remain supported. The app discovers the remaining DLLs automatically; an empty directory means no supported reader can be discovered. Restore a removed DLL from the distribution to support that reader again.

MSIX and Microsoft Store installations are managed by Windows. Their signed package files should not be deleted manually. Removing readers from that distribution requires selecting them before packaging or an update to the package; this is separate from removing DLLs in an unpackaged installation.

## Discovery log

The tray executable, reader worker, and diagnostic probe append to `%LOCALAPPDATA%\GazillaByte\LTO Squiz\lto-squiz.log`. The UTF-8 log includes timestamps with time zone, process ID, the detector directory, every matching DLL discovered, load failures, whether the exact `check` export exists, the status returned by each call, and the final result. Worker requests also record their operation, PID, timeout, completion, or cancellation. Discovery records are flushed immediately. spdlog rotates the file at 1 MiB and retains three backups.

The tray app submits its balloon one second after discovery, allowing notification-area registration to settle. The log records icon registration, Windows notification availability, balloon submission, and display/dismissal callbacks. A successful submission alone does not establish that Windows displayed it; `NIN_BALLOONSHOW` records Windows' display acknowledgment. If no acknowledgment arrives within ten seconds, the log notes that Windows may have queued or suppressed it. The app does not resubmit automatically.

The balloon uses the embedded LTO Squiz artwork through `hBalloonIcon` and `NIIF_USER | NIIF_LARGE_ICON`, with a separate large icon loaded at Windows' requested dimensions. The notification-area icon retains its small version. See [Microsoft's notification icon documentation](https://learn.microsoft.com/en-us/windows/win32/api/shellapi/ns-shellapi-notifyicondataw).

DLLs without `check` are unloaded and skipped. DLL load failures and invalid results also cause discovery to continue without a modal Windows loader error. Later DLLs are listed as discovered but are not loaded or checked after the first match. Detectors remain trusted native code, but the tray app loads them only in its worker process. A crash or hang ends that operation and allows a fresh worker on the next poll. The separate diagnostic probe still calls detectors directly for low-level troubleshooting.

## Supported reader and detector interface

The initial `lto-squiz-kmoon.dll` supports the observed ACR122 USB identity `USB\VID_072F&PID_2200`. It enumerates PC/SC readers and checks their Windows device instance IDs rather than guessing from display names. On the development machine Windows reports `ACR122 Smart Card Reader`, and PC/SC reports `ACS ACR122 0`. This establishes the USB identity, not the product's retail branding. Other Kmoon models need their own verified hardware evidence before being added. A generic smart-card reader does not qualify.

[include/lto_squiz_detector.h](include/lto_squiz_detector.h) defines the C ABI. Export the exact name `check` using `__cdecl`, accepting a caller-owned UTF-16 name buffer and its capacity including the terminator. Return 1 with a nonempty terminated name for a match, 0 for a miss, or -1 for an error. Do not throw across the DLL boundary. Build detectors for the same architecture as the host. See `src/detector.def` for the undecorated export declaration. The host currently supplies a 512-code-unit name buffer; Windows balloons can display at most 255 body characters.

The optional `detect_cm(const wchar_t* reader_name, wchar_t* details, uint32_t details_capacity)` export uses the same calling convention and returns 1 for a confirmed CM chip, 0 when none is detected, or -1 for a reader/transport/protocol error. The caller provides a 1024-code-unit diagnostic buffer. The host logs export presence, return status, and diagnostics, including the CM type and serial number on success. CM failure does not trigger a search through later reader DLLs.

The ACR122 implementation sends the seven-bit LTO-CM REQUEST STANDARD command (`45`), with REQUEST ALL (`4A`) as a fallback, verifies supported type information (`00 01`, `00 02`, or `00 03`), then confirms the serial-number response (`93 20`) and its XOR check byte. An ordinary NFC tag or generic PC/SC card-present event is not sufficient. The probe temporarily suspends the reader's automatic polling, applies the documented PN532 106-kbit/s Type A configuration, and resets the RF field to initialize the CM. It restores the saved digital, analog, and polling configuration afterward. Full reads use SELECT, READ BLOCK, and CONTINUE with RF CRC validation; no CM writes or Windows driver changes are performed. The driver must already permit ACR122 PC/SC escape commands. The log includes detection command/response bytes and distinguishes errors from a clean no-chip timeout.

The common [reader DLL framework](reader-dll-framework.md) implements native reader plumbing and the C exports. Reader DLLs return raw CM bytes; interpretation, JSON, settings, and HTTP belong to the executable. General-purpose dependencies come from vcpkg: spdlog for logging, Boost.CRC for RF checks, nlohmann-json for JSON, and libcurl with Windows TLS for HTTPS.

Protocol references: [ECMA-319 Annex F](https://www.ecma-international.org/wp-content/uploads/ECMA-319_1st_edition_june_2001.pdf), [ACS ACR122U API v2.04](https://downloads.acs.com.hk/drivers/en/API-ACR122U-2.04.pdf), and [NXP PN532 User Manual](https://www.nxp.com/docs/en/user-guide/141520.pdf). The extended type values are also documented by the [nfc-ltocm project](https://github.com/philpem/nfc-ltocm). The implementation uses Windows PC/SC APIs; no libnfc or nfc-ltocm source is incorporated.

Local PDF/Markdown reference copies and their reuse terms are described in [docs/references/README.md](docs/references/README.md).

## MSIX packaging

After building Release:

```powershell
.\scripts\package.ps1
```

This creates `dist\lto-squiz-1.0.1-x64.msix`, including the app, detector, copyright/license notices, the supplied app artwork, and a per-user desktop startup task. `assets/LTO-Squiz.ico` is embedded in the executable and used for the tray icon; the supplied PNG provides the package logos. It uses the [documented packaged desktop startup extension](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/desktop-to-uwp-extensions#start-an-executable-file-when-users-log-into-windows) with `Enabled="true"`; Windows controls startup activation and respects the user's Startup settings.

The package is unsigned. For Store submission, supply the assigned identity and publisher using the script's `-IdentityName` and `-Publisher` parameters. Local installation requires signing with a certificate already trusted on the test machine. Packaging does not install the app, create certificates, or change startup settings. Store submission, package installation, and sign-out/sign-in acceptance checks remain separate release steps.

Dialog layout, identity badges and localization conventions are documented in [development.md](development.md).

## Copyright and license

Copyright (c) 2026 GazillaByte. LTO Squiz is open source under the [MIT license](LICENSE). Third-party libraries retain their respective copyrights; packaged builds include their license notices.
