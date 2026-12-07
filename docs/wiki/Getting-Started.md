# Getting started

## Download and install

LTO Squiz 1.0.1 runs on Windows 10 version 2004 or later, on an x64 PC.

1. Open the [1.0.1 release](https://github.com/gazillabyte/lto-squiz/releases/tag/v1.0.1).
2. Download `lto-squiz-1.0.1-x64.zip` and extract the **complete archive** into a folder you can access.
3. Keep `lto-squiz.exe` and `lto-squiz-reader-worker.exe` together. Keep reader modules in the `reader-dll` subdirectory.
4. Connect a [supported reader](Readers-and-Setup), then run `lto-squiz.exe`.

The ZIP is the ready-to-run portable distribution. The release also provides SHA-256 checksums. Its MSIX is unsigned and needs an appropriate trusted signature before installation; it is intended for packaging/signing workflows.

## Make your first scan

1. Find LTO Squiz in the Windows notification area. You may need to open the hidden-icons arrow.
2. Place one cartridge's CM chip over the reader antenna, keeping other cartridges and loose chips away.
3. Leave the cartridge still while it is read. The default polling interval is five seconds; a full read takes additional time.
4. A completion notification reports success or failure. With no upload endpoint or active callback configured, a successful scan opens the details window.
5. Right-click the tray icon and select **Open JSON folder** to find the saved report.

No server account or upload URL is required for local use. The app reads cartridge memory; it does not read the magnetic tape's files or modify the CM.

## Everyday controls

| Tray command | Use |
| --- | --- |
| Connection settings... | Set the optional upload URL, user ID and password. |
| Poll interval | Choose 5, 10, 20 or 30 seconds. |
| Check now | Force a full refresh of the current tape. |
| Open JSON folder | Open saved reports in Explorer. |
| Open discovery log | Inspect diagnostics. |
| Close all windows | Close result windows without exiting the tray app. |
| Help > About... | View application, build, copyright and source details. |
| Exit LTO Squiz | Stop scanning and close the application and result windows. |

Next: [Scanning and viewing results](Scanning-and-Viewing-Results).
