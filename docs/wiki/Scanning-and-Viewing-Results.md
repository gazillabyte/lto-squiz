# Scanning and viewing results

## Automatic scanning

LTO Squiz checks for a cartridge at the selected polling interval: 5 seconds by default, or 10, 20 or 30 seconds from the tray menu. The preference is saved.

A changed chip ID triggers a full read. An unchanged tape left on the reader does not repeatedly create reports or callbacks. Removing and reinserting a cartridge creates a new read event. A transient reader error is not treated as removal.

Use **Check now** to deliberately refresh the current cartridge. This performs a full read even when its identity has not changed. If work is already running, one refresh is queued and the menu indicates this.

## Completion notifications

A successful scan notification includes available details such as chip ID, LTO generation, LTFS recognition and usage count. A failure notification explains the problem; click a read-failure notification to open the log.

Windows controls notification visibility and may queue or suppress balloons. See [Troubleshooting](Troubleshooting) if no notification appears.

## The details window

When neither an HTTP upload nor an active DLL callback is attempted, successful scans appear in a tabbed **LTO Squiz** window. A new chip gets a tab; rescanning the same chip refreshes its existing view.

![LTO Squiz results and notification](https://raw.githubusercontent.com/gazillabyte/lto-squiz/main/docs/images/lto-squiz.png)

- Select a tab to view that cartridge's property grid.
- Expand a group to see its fields. Select a field to read its description below the grid.
- Usage mount groups start collapsed. Available counts are shown with thousands separators for readability.
- An LTFS badge appears only when LTFS is positively recognized on an eligible cartridge.
- Drag a tab out to create a separate window, or use **View > Detach current tab**. Detached windows are titled `LTO Squiz [CMID]`.
- Use **Close all windows** from the tray menu to close all result windows. This does not delete reports.

If an upload or callback is attempted, its failure does not automatically open the local viewer. The saved JSON remains available through **Open JSON folder**.

## Understanding usage and LTFS

Usage count is a supported CM thread counter or supplied MAM load count, not the number of RFID scans. Mount labels use the available usage count and recorded snapshot information. Recorded drive IDs are not guaranteed to be physical drive serial numbers, and cumulative snapshots should not be added together.

LTFS recognition uses supported cartridge metadata. A badge does not verify the magnetic tape's LTFS index or files. An absent badge can mean the required data is unavailable; it does not prove the cartridge is not LTFS.

See [Reports and JSON](Reports-and-JSON) for field meanings and saved-file behavior.
