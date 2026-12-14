# Troubleshooting

## No reader is found

1. Connect the reader and let Windows finish device setup.
2. Confirm the complete portable archive was extracted, including the worker EXE and `reader-dll` folder.
3. Check that the appropriate reader DLL is present, then restart LTO Squiz.
4. Select **Open discovery log** and inspect discovery, DLL loading and device/firmware messages.

Only one matching reader is selected at startup. For a specific-reader test, exit the portable app, temporarily move the other reader module out of `reader-dll`, then restart. Restore it afterward if needed.

See [Readers and setup](Readers-and-Setup) for verified hardware and firmware. Similar retail names do not guarantee compatibility.

## Reader found, but scan fails or chip ID changes unexpectedly

- Keep only the intended cartridge or chip near the antenna.
- Reposition its CM corner over the antenna and leave it still for the full read.
- Remove unnecessary gaps or nearby metal.
- Click the failure notification, or use **Open discovery log**, to see where reading failed.
- Check firmware compatibility, especially when a VeriTape device identifies a newer generation but cannot read it completely.

A failed read does not produce a partial JSON report. A previous successful file may still be present.

## Reader becomes unavailable

Reader access can fail because of another application, driver or device state, or an application defect. A log is needed to distinguish these causes. Close other applications using the reader through their normal controls, then retry. Do not disable authentication software or system services merely to follow this guide.

If necessary, exit LTO Squiz, disconnect and reconnect the USB reader, and restart the app. Record whether failure also occurs with LTO Squiz stopped. Reconnection is a recovery step, not evidence that a production reliability issue has been resolved.

## JSON did not change

An unchanged cartridge is deliberately not reread on every poll. Use **Check now** for a full refresh. Its successful report replaces the chip-ID file and has a new event ID and capture time. If reading fails, the old report remains intact. Wait for a queued or in-progress scan to finish.

## No details window opens

The viewer opens when no HTTP or active callback processing is attempted. If an endpoint or callback is configured, inspect its status and open the saved report via **Open reports folder**. A failed delivery does not automatically open the viewer.

## No notification appears

Check the Windows notification-area hidden icons and notification settings. Focus Assist / Do not disturb can suppress or delay notifications. Use the JSON folder and discovery log to check the scan independently of a balloon.

## No LTFS badge or some fields are missing

Fields appear only when supported data is available. LTFS is shown only for a known eligible generation with a verified marker. Missing metadata does not establish that a tape is not LTFS. RFID scanning does not mount the tape filesystem or verify its files.

## Upload fails

Check the exact HTTPS URL, credentials, server certificate and HTTP status in the log. Redirects are not followed. Correct the configuration and use **Check now** for a fresh delivery. Local reports remain available; there is no automatic historical retry queue.

## Get help

See [Bug reports and enhancement requests](Bug-Reports-and-Enhancements) for the submission process and a checklist of useful details.

The UTF-8 rotating log is `%LOCALAPPDATA%\GazillaByte\LTO Squiz\lto-squiz.log`. Use the tray command to open it. When reporting a non-sensitive bug through [GitHub Issues](https://github.com/gazillabyte/lto-squiz/issues), include app/build version, Windows version, reader model/firmware, steps and sanitized excerpts.

Do not post credentials, production scan archives or private correspondence. Report suspected security vulnerabilities using the [security policy](https://github.com/gazillabyte/lto-squiz/blob/main/SECURITY.md).


## CLI library and CM-only access

Use `--verbose` and verify changer/drive model and serial in the startup summary, particularly when physical and virtual devices coexist. Confirm drive-to-bay mapping before movement. A medium error can coexist with readable MAM; the scanner attempts read-only MAM access where supported. Exclude cleaning cartridges with `!(CLN*)*`.

If CM-only mode is unsupported, the default refuses full loading before moving a cartridge. Only set `allow_full_load: true` if threading/mount-history changes are acceptable. This does not enable Squiz user-data writes. Inspect the logged header-load status.

A failed cartridge is followed by another only when `continue_on_error` is enabled and safe return is verified. Busy devices, foreign reservations and uncertain media locations require operator attention rather than forced moves. See [CLI client](CLI-Client).
