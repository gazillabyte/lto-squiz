# LTO Squiz user guide

Have a squiz inside your tapes. LTO Squiz 1.0.3 reads LTO cartridge memory and turns it into searchable, shareable `.squiz` reports containing UTF-8 JSON.

## Choose your client

| Client | Hardware | Use |
| --- | --- | --- |
| [Windows desktop](Desktop-Client) | Supported USB RFID reader | Scan cartridges without putting them in a tape drive; browse and compare reports in tabs. |
| [Windows/Linux CLI](CLI-Client) | Stand-alone SCSI tape drive or library | Read drive-exposed MAM, scan selected library cartridges and integrate with scripts. |

Both clients use the same `libsquiz` decoder, recognize supported LTFS and Squiz data, save local reports and optionally upload over HTTPS. Available fields depend on the hardware and the data recorded on each cartridge.

## Start here

1. [Download and install](Getting-Started).
2. Follow the [desktop workflow](Desktop-Client) or [CLI workflow](CLI-Client).
3. Read [reports and saved-file viewing](Reports-and-JSON).
4. Review [optional CM updates](Squiz-CM-Updates) before enabling them.

Looking for the Windows package? Follow the [MSIX download and checksum instructions](Getting-Started#download-the-windows-msix-package). The published MSIX is unsigned; the guide explains signing requirements and the portable ZIP alternative.

## More help

- [Readers and setup](Readers-and-Setup)
- [Scanning and viewing results](Scanning-and-Viewing-Results)
- [Connection settings and uploads](Connection-Settings-and-Uploads)
- [Callback integrations](Callback-Integrations)
- [Troubleshooting](Troubleshooting)
- [Request a bug fix or enhancement](Bug-Reports-and-Enhancements)
- [Privacy and security](Privacy-and-Security)

See [what changed in 1.0.3](https://github.com/gazillabyte/lto-squiz/blob/main/CHANGELOG.md), [downloads](https://github.com/gazillabyte/lto-squiz/releases/tag/v1.0.3) and [source](https://github.com/gazillabyte/lto-squiz). Project website: [ltosquiz.app](https://ltosquiz.app).

Copyright (c) 2026 GazillaByte. MIT license.
