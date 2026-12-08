# Changelog

## Unreleased

- Embed supplied manufacturer icons immediately before cartridge, drive and media manufacturer values. Torn-off cartridge windows use the tape manufacturer's icon, including refresh and unknown-manufacturer fallback.

- Open the modeless results window when a full cartridge read starts, including scans with HTTP or DLL processing.
- Show scan stages and a progress meter beside Close in the tab host, with distinct operation colours and text labels. Reads and DLL calls are animated; HTTP upload percentages use transferred bytes, followed by a waiting-for-server stage.
- Display saved details while delivery runs, retain and label the previous successful report during refresh, and distinguish scan failure from delivery failure.
- Keep callback replies and delivery diagnostics in the status tooltip. Closing a window does not cancel processing or reopen that window when processing finishes.
- Keep the empty tab host after its last tab is torn off. Progress/status stay in the host; torn windows show only their grid and Close button. A host opens when a full scan starts if none is open, including a refresh of a detached cartridge.

## 1.0.1 — 2026-12-07

Current feature set frozen for the first GitHub build:

- Windows tray app, configurable polling, JSON reports and optional HTTP/callback delivery.
- Common reader DLL framework with ACR122/Kmoon and VeriTape USB serial backends.
- Tabbed CM property grids, LTFS indicators, tear-off windows and localized resources.
- Windows Credential Manager for connection credentials.
- GitHub Actions builds and tests Release x64 EXEs/DLLs, then uploads a portable ZIP and unsigned MSIX.

Known limits: VeriTape CMR 7.04.0 is verified with LTO-4; full LTO-6 reads require the vendor's hardware upgrade. Newer VeriTape firmware remains unqualified. Earlier ACR122 driver/access failures are not claimed resolved. Hardware validation is separate from CI's synthetic reader tests.
