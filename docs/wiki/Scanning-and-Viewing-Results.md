# Scanning and viewing results

## Automatic scanning

LTO Squiz checks for a cartridge at the selected polling interval: 5 seconds by default, or 10, 20 or 30 seconds from the tray menu. The preference is saved.

A changed chip ID triggers a full read. An unchanged tape left on the reader does not repeatedly create reports or callbacks. The last attempted CMID is retained for the running session, including removal/repositioning, RF dropouts and failed reads. The same identity requires Check now to retry.

Use **Check now** to deliberately refresh the current cartridge. This performs a full read even when its identity has not changed. If work is already running, one refresh is queued and the menu indicates this.

## Completion notifications

A successful scan notification includes available details such as chip ID, LTO generation, LTFS recognition and usage count. A failure notification explains the problem; click a read-failure notification to open the log.

Windows controls notification visibility and may queue or suppress balloons. See [Troubleshooting](Troubleshooting) if no notification appears.

## The details window

Hover over the message above the progress bar in screen 101 to see the full status in a balloon. It preserves line breaks in server and callback messages. Move the pointer away to dismiss it.

A tabbed **LTO Squiz** window opens when a scan starts and no tabbed window is open. When neither HTTP nor an active callback processes the result, completed scans appear as cartridge tabs. A new chip gets a tab; rescanning the same chip refreshes its existing view.

![LTO Squiz results and notification](https://raw.githubusercontent.com/gazillabyte/lto-squiz/main/docs/images/lto-squiz.png)

- Select a tab to view that cartridge's property grid.
- Expand a group to see its fields. Select a field to read its description below the grid.
- Usage mount groups start collapsed. Available counts are shown with thousands separators for readability.
- An LTFS badge appears only when LTFS is positively recognized on an eligible cartridge.
- Drag a tab out to create a separate window, or use **View > Detach current tab**. Detached windows are titled `LTO Squiz [CMID]`.
- Use **Close all windows** from the tray menu to close all result windows. This does not delete reports.

HTTP/callback processing is shown in the scan window. Closing that window does not cancel delivery or reopen it when processing completes. Saved reports remain available through **Saved reports**.

## Understanding usage and LTFS

Usage count is a supported CM thread counter or supplied MAM load count, not the number of RFID scans. Mount labels use the available usage count and recorded snapshot information. Recorded drive IDs are not guaranteed to be physical drive serial numbers, and cumulative snapshots should not be added together.

LTFS recognition uses supported cartridge metadata. A badge does not verify the magnetic tape's LTFS index or files. An absent badge can mean the required data is unavailable; it does not prove the cartridge is not LTFS.

See [Reports and JSON](Reports-and-JSON) for field meanings and saved-file behavior.

See the [Desktop client guide](Desktop-Client) for the complete workflow.
