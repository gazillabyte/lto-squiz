# Windows desktop client

The desktop client reads cartridge memory using an RFID scanner. No tape drive is needed. See [Readers and setup](Readers-and-Setup) for the included ACR122/Kmoon and VeriTape modules.

## First scan

1. Extract the complete Windows ZIP and connect the reader.
2. Run `lto-squiz.exe`. It stays in the notification area when result windows are closed.
3. Put one cartridge's CM corner over the antenna. Keep other tapes/chips away and hold the cartridge still.
4. The tray notification reports reader discovery, then scan success or failure. A successful read saves `<CMChipID>.squiz` in `%LOCALAPPDATA%\GazillaByte\LTO Squiz`.
5. The tabbed window appears when a scan starts if it is not already open. With local processing, completed cartridge details remain available in tabs. If HTTP or an active callback handles the report, inspect the processing status and saved file.

![Desktop cartridge details](https://raw.githubusercontent.com/gazillabyte/lto-squiz/main/docs/images/lto-squiz.png)

## Automatic scanning and retries

Polling defaults to five seconds. **Poll interval** in the tray menu offers 5, 10, 20 or 30 seconds and remembers your selection. The quick identity check does not perform a full memory read on every poll.

The last attempted CMID is remembered for the running session. RF loss, moving/removing/replacing the same cartridge or a failed full read does not repeatedly scan, save, upload or notify. A different CMID starts a new scan. Choose **Check now** for a deliberate refresh or retry of the current cartridge; a busy scan queues one refresh.

## Tabs, grids and progress

- New cartridges appear as angled Visual Studio-style tabs; repeat scans refresh the corresponding view.
- LTFS tapes have a tab badge when LTFS metadata is positively recognized.
- Select a property to read its description below the grid. Friendly resource-based labels are independent of lowercase JSON keys.
- Manufacturer icons appear beside values; numeric values use thousands separators.
- Usage mount groups start collapsed. Available mount counts label the recorded history.
- Drag a tab out, or use **View > Detach current tab**, to open `LTO Squiz [CMID]`. The main tabbed window remains even if it has no tabs. The progress/control area belongs to that tabbed window.
- Operation-coloured progress and text show reading and report processing, including HTTP and DLL status.

## Tray and window controls

| Command | Purpose |
| --- | --- |
| Check now | Force a full read of the present cartridge. |
| Connection settings... | Configure optional HTTPS delivery. |
| Poll interval | Set 5, 10, 20 or 30 seconds. |
| Options > Update Squiz CM user data | Explicitly enable/disable verified Squiz updates; default off. |
| Open reports folder | Find saved `.squiz` files. |
| Open discovery log | Read timestamped diagnostics. A read-failure balloon also opens this log when clicked. |
| Close all windows | Close report windows while the background scanner continues. |
| Help > About... | Show name, copyright, build date and source URL in a property grid. |
| Exit LTO Squiz | Stop the background scanner and close its windows. |

Closing a report window does not exit a normally launched scanner. Use **Exit LTO Squiz** before replacing executables or reader DLLs.

## Open a saved report

Double-click a `.squiz` file in Explorer. Its grid opens without polling readers, writing CM, invoking callbacks or sending HTTP. Additional files use the existing instance. A viewer launched from a file exits when its last report window closes; an already-running scanner continues its normal session.

The portable executable registers a per-user file association; the MSIX declares the association. Windows may retain a previously chosen default application. Legacy `.json` reports can be opened explicitly with LTO Squiz; general `.json` ownership is unchanged.

See [optional CM updates](Squiz-CM-Updates), [uploads](Connection-Settings-and-Uploads) and [reports](Reports-and-JSON).
