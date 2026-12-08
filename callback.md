# Scan callbacks and JSON windows

Copyright (c) 2026 GazillaByte. Licensed under the repository's MIT license.

After a successful complete scan and local JSON save, LTO Squiz attempts the configured HTTP callback, then invokes the optional DLL callback. An HTTP error does not prevent the DLL callback. DLL errors do not change the saved JSON or HTTP result. Failed/partial reads and unchanged automatic polls invoke neither callback. **Check now** is an explicit new scan event and runs the same delivery behavior.

## Optional DLL

At startup the app looks only for `lto-squiz-callback.dll` beside its EXE. Missing, malformed, or failed DLLs are logged and disabled without preventing reader operation. The supplied [template](templates/callback/README.md) is built and packaged as a harmless dummy. The callback DLL runs in its own worker process, separate from both the tray and reader worker. The existing hidden helper EXE serves each role in a different process, using the shared process-containment and IPC framework.

The [C ABI](include/lto_squiz_callback.h) has exact `__cdecl` exports:

```cpp
uint32_t get_callback_api_version(void); // Returns 2
int32_t initialize(void);
int32_t on_cm_scanned(IStream* json_stream, char* message_utf8, uint32_t message_capacity);
void shutdown(void);
```

| Initializer result | Behavior |
| --- | --- |
| `RESULT_OK` (`0`) | Activate the DLL; require API version 2 plus the scan and shutdown exports. |
| `RESULT_DUMMY` (`1`) | Unload immediately; call neither scan nor shutdown. The other two exports are not required in this case. |
| `RESULT_ERROR` (`-1`) or other value | Disable and unload; call neither scan nor shutdown. |

Initialization, scans, and normal shutdown run on the same worker thread. Initialization is attempted once per application launch, with a 10-second limit. Scan calls have a 30-second limit; explicit shutdown has a 2-second limit. Scan `RESULT_ERROR` is logged; subsequent new events can still call that DLL. A worker crash, timeout, or protocol failure disables DLL callbacks until app restart. App exit cancels an ongoing call and contains the worker with a kill-on-close job. Abnormal termination cannot guarantee DLL cleanup or a shutdown callback.

The scan input is a Windows `IStream*` over a private in-memory copy of the exact saved UTF-8 JSON, positioned at zero, with no additional NUL byte. Read sequentially to EOF, or use `Seek`/`Stat` as needed. The host creates it using [SHCreateMemStream](https://learn.microsoft.com/en-us/windows/win32/api/shlwapi/nf-shlwapi-shcreatememstream). The DLL borrows the stream for this call: do not release or retain it; copy any data that must outlive the call. The saved file remains unchanged by stream operations. No URL, account ID, password, or other credential is passed separately to the DLL.

The host also supplies a zero-initialized, caller-owned UTF-8 message buffer of `LTO_SQUIZ_CALLBACK_MESSAGE_CAPACITY` (4096 bytes, including the terminating NUL). Leave it empty for no reply, or write a NUL-terminated UTF-8 message without exceeding that capacity. No allocated string or C++ stream object crosses DLL heaps. A valid nonempty message is included in the scan-completion balloon with either `RESULT_OK` or `RESULT_ERROR`. Completion notification waits for the callbacks so the message appears in that event's popup. Long messages are shortened with an ellipsis to fit Windows' 255-UTF-16-unit balloon limit while retaining chip/scan details and the local-save footer. Invalid UTF-8 or an unterminated message disables the callback and is logged as a contract error.

This is callback ABI **v2**. Active v1 DLLs must be rebuilt for the new scan signature and export `get_callback_api_version()` returning `LTO_SQUIZ_CALLBACK_ABI_VERSION` (`2`). Older/incompatible active DLLs are cleaned up and rejected without a scan call. DUMMY DLLs still receive neither scan nor shutdown, and need no version export. Never throw exceptions across the ABI.

## Nonmodal JSON tabs

In the current development source, the app opens a read-only, nonmodal results tab when a full CM read starts, including scans with HTTP or DLL processing. This supersedes the 1.0.1 release's no-callback viewer fallback. Presence polls that find an unchanged cartridge do not open or reactivate windows. Saved JSON populates the grid before delivery finishes. A refresh keeps the previous successful report visible and labelled until a new report is saved. Failure leaves the previous successful report intact.

The footer shows reading, decoding, saving, uploading, waiting for the server, DLL processing and terminal outcomes. The native progress meter sits left of Close, with an operation-specific colour and a text label. Reads and DLL calls use indeterminate animation because their existing ABIs do not expose progress counters. Upload percentages reflect bytes transferred, not server-side processing. Scan success and delivery failure are separate outcomes; HTTP diagnostics and optional callback replies remain available in the status text/tooltip. Colours use a system highlight in high-contrast mode.

Closing a results window or using Close all windows does not cancel processing, and subsequent progress/completion events do not reopen it. A full scan creates a tab host only if none is open; application startup alone does not open it. Tearing off the last tab leaves the host open with no tabs. Progress and status remain in the host and identify the current chip, even while its grid is detached; torn windows contain only their grid and Close button. Sequence IDs reject delayed events from earlier scans. All UI updates occur on the main thread.

The main results window holds one tab per chip ID, with optional detached single-tape dialogs. New tapes add and select a tab; a later scan of the same chip refreshes its existing tab. The tab host title is `LTO Squiz`; detached dialogs use `LTO Squiz [<CMID>]`. Tabs use the angled Visual Studio appearance, with an LTFS badge only for positively identified LTO-5+ LTFS reports. Drag a tab outside its strip, or use View > Detach current tab, to move its grid into a standalone dialog. Rescans refresh detached dialogs instead of adding duplicates, creating an empty progress host if the previous host was closed. Ctrl+Tab and Ctrl+Shift+Tab switch tabs, and the strip handles overflow. Each tab owns its grid and retains scroll/expansion state when switching.

Raw MAM bytes remain internal and the `mam` section is omitted. Objects and arrays become expandable groups. Labels and field descriptions come from localized resources, while stored JSON keys remain lowercase. Usage mount groups start collapsed and use the recorded per-mount thread count (with a tape usage-count fallback); numbers display comma separators without altering report values. Grids preserve Unicode and integer precision and use the light Visual Studio appearance: no headers, no gridlines, and a three-row description area. Closing the window does not edit or delete saved reports.

The tray menu's **Close all windows** closes the results window, its tabs and all detached dialogs. Closing the window has the same effect. Exiting the app destroys all tabs before process exit. The tray continues polling while these windows are open.
