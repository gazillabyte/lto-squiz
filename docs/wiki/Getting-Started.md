# Getting started

## Downloads for 1.0.4

Open the [1.0.4 release](https://github.com/gazillabyte/lto-squiz/releases/tag/v1.0.4). Packages are published after the Windows, Linux, Rocky/RHEL 9 and Fedora build/test jobs succeed.

| Download | Contents / installation |
| --- | --- |
| `lto-squiz-1.0.4-x64.zip` | Portable Windows desktop, CLI, reader worker, reader DLLs and callback template. Extract the complete archive. |
| [lto-squiz-1.0.4-x64-signed.msix](https://github.com/gazillabyte/lto-squiz/releases/download/v1.0.4/lto-squiz-1.0.4-x64-signed.msix) | Windows installer signed by GazillaByte Pty Ltd with a separate SHA-256 checksum. |
| `lto-squiz-1.0.4-winget.zip` | WinGet manifest bundle referencing the matching portable ZIP. Catalog submission is separate. |
| `lto-squiz-1.0.4-1.el9.x86_64.rpm` | CLI and man page for RHEL 9 / Rocky Linux 9. |
| Fedora `.fc44.x86_64.rpm` and `.src.rpm` | CLI binary and source RPMs for Fedora 44. |
| `lto-squiz-1.0.4-linux-x64.tar.gz` | Ubuntu 24.04 build with system-library dependencies; use the matching RPM on RHEL/Fedora. |
| `SHA256SUMS.txt` | Checksums for the release packages. |

## Download the Windows MSIX package

For Windows x64, download the [signed MSIX](https://github.com/gazillabyte/lto-squiz/releases/download/v1.0.4/lto-squiz-1.0.4-x64-signed.msix) and its [separate checksum](https://github.com/gazillabyte/lto-squiz/releases/download/v1.0.4/lto-squiz-1.0.4-x64-signed.msix.sha256). Verify both in PowerShell from the download folder.

```powershell
$file = 'lto-squiz-1.0.4-x64-signed.msix'
$expected = (Get-Content -LiteralPath "$file.sha256").Split(' ')[0]
if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $expected) { throw 'Checksum mismatch' }
Get-AuthenticodeSignature -LiteralPath $file | Format-List Status,SignerCertificate
```

Check for a valid signature from GazillaByte Pty Ltd before opening the package. The original unsigned build is available for packaging workflows and is covered by `SHA256SUMS.txt`. A [portable ZIP](https://github.com/gazillabyte/lto-squiz/releases/download/v1.0.4/lto-squiz-1.0.4-x64.zip) is also available.

### Signing and SmartScreen warnings

Windows package-signature trust and Microsoft Defender SmartScreen reputation are separate checks. An unsigned MSIX needs trusted signing before normal installation. Even a correctly signed direct download can show a SmartScreen warning while the app or publisher establishes reputation. The portable ZIP is not a guarantee of warning-free execution.

GitHub Actions can automate signing through a service such as [Azure Artifact Signing](https://learn.microsoft.com/en-us/windows/msix/package/signing-package-overview), but uploading a release to GitHub does not sign it. GitHub build attestations and SHA-256 checksums are not Windows code-signing certificates.

For an MSIX distributed through the Microsoft Store, Microsoft handles package signing after certification. See Microsoft's [SmartScreen reputation guidance](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation). The current GitHub release is not a Store distribution; no Store listing or signing service is announced by these download instructions.

## Windows

The desktop and CLI require Windows 10 version 2004 or later, x64. Keep `lto-squiz.exe`, `lto-squiz-cli.exe` and `lto-squiz-reader-worker.exe` in the extracted folder, with reader modules in `reader-dll`.

For RFID scanning, connect a supported reader and run `lto-squiz.exe`. For tape-drive or library scanning, run `lto-squiz-cli.exe` in a terminal. Device access may require an elevated terminal; editing configuration itself does not require elevation.

The WinGet ZIP contains manifests, not a second executable installer. After extracting it, a local installation can use `winget install --manifest PATH_TO_VERSION_DIRECTORY` when local manifests are enabled on the PC. The manifest directory is `manifests/g/GazillaByte/LTOSquiz/1.0.4`; the exact matching release ZIP must be publicly available. Use the portable ZIP directly if local manifests are unavailable.

## RHEL / Rocky Linux 9 and Fedora

Download the RPM matching your distribution, then install it with dependencies:

```bash
sudo dnf install ./lto-squiz-1.0.4-1.el9.x86_64.rpm
lto-squiz --version
man lto-squiz
```

For Fedora, substitute the downloaded `.fc44.x86_64.rpm`. Package installation does not scan or move cartridges. Arrange read/write device-node access to the selected generic SCSI devices; membership of the system's `tape` group is common. A new login may be needed after group changes.

Continue with the [Desktop client](Desktop-Client) or [CLI client](CLI-Client).
