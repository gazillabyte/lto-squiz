# Changelog

## 1.0.1 — 2026-12-07

Current feature set frozen for the first GitHub build:

- Windows tray app, configurable polling, JSON reports and optional HTTP/callback delivery.
- Common reader DLL framework with ACR122/Kmoon and VeriTape USB serial backends.
- Tabbed CM property grids, LTFS indicators, tear-off windows and localized resources.
- Windows Credential Manager for connection credentials.
- GitHub Actions builds and tests Release x64 EXEs/DLLs, then uploads a portable ZIP and unsigned MSIX.

Known limits: VeriTape CMR 7.04.0 is verified with LTO-4; full LTO-6 reads require the vendor's hardware upgrade. Newer VeriTape firmware remains unqualified. Earlier ACR122 driver/access failures are not claimed resolved. Hardware validation is separate from CI's synthetic reader tests.
