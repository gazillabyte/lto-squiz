# Getting started

## Downloads for 1.0.2

Open the [1.0.2 release](https://github.com/gazillabyte/lto-squiz/releases/tag/v1.0.2). Packages are published after the Windows, Linux, Rocky/RHEL 9 and Fedora build/test jobs succeed.

| Download | Contents / installation |
| --- | --- |
| `lto-squiz-1.0.2-x64.zip` | Portable Windows desktop, CLI, reader worker, reader DLLs and callback template. Extract the complete archive. |
| `lto-squiz-1.0.2-x64.msix` | Windows package with `.squiz` file association. Unsigned; requires a trusted signature before installation. |
| `lto-squiz-1.0.2-winget.zip` | WinGet manifest bundle referencing the matching portable ZIP. Catalog submission is separate. |
| `lto-squiz-1.0.2-1.el9.x86_64.rpm` | CLI and man page for RHEL 9 / Rocky Linux 9. |
| Fedora `.fc44.x86_64.rpm` and `.src.rpm` | CLI binary and source RPMs for Fedora 44. |
| `lto-squiz-1.0.2-linux-x64.tar.gz` | Ubuntu 24.04 build with system-library dependencies; use the matching RPM on RHEL/Fedora. |
| `SHA256SUMS.txt` | Checksums for the release packages. |

## Windows

The desktop and CLI require Windows 10 version 2004 or later, x64. Keep `lto-squiz.exe`, `lto-squiz-cli.exe` and `lto-squiz-reader-worker.exe` in the extracted folder, with reader modules in `reader-dll`.

For RFID scanning, connect a supported reader and run `lto-squiz.exe`. For tape-drive or library scanning, run `lto-squiz-cli.exe` in a terminal. Device access may require an elevated terminal; editing configuration itself does not require elevation.

The WinGet ZIP contains manifests, not a second executable installer. After extracting it, a local installation can use `winget install --manifest PATH_TO_VERSION_DIRECTORY` when local manifests are enabled on the PC. The manifest directory is `manifests/g/GazillaByte/LTOSquiz/1.0.2`; the exact matching release ZIP must be publicly available. Use the portable ZIP directly if local manifests are unavailable.

## RHEL / Rocky Linux 9 and Fedora

Download the RPM matching your distribution, then install it with dependencies:

```bash
sudo dnf install ./lto-squiz-1.0.2-1.el9.x86_64.rpm
lto-squiz --version
man lto-squiz
```

For Fedora, substitute the downloaded `.fc44.x86_64.rpm`. Package installation does not scan or move cartridges. Arrange read/write device-node access to the selected generic SCSI devices; membership of the system's `tape` group is common. A new login may be needed after group changes.

Continue with the [Desktop client](Desktop-Client) or [CLI client](CLI-Client).
