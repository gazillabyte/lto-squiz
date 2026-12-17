# CM decoder

Copyright (c) 2026 GazillaByte. Native layout adaptation includes MIT-licensed LTO-CM-Analyzer work, Copyright (c) 2019 Kevin, and errolt's usage-layout changes. See [third_party/README.md](third_party/README.md) and the preserved licenses.

`CmDecoder` is a stateless C++ class in [libsquiz](libsquiz/README.md), declared in `libsquiz/include/squiz/decoder.hpp`. The portable library owns raw CM and SCSI MAM interpretation, LTFS detection and JSON report creation for both the tray application and CLI. Every client calls exactly `CmDecoder::create_json(const CmRead&, const ReportMetadata&)`; alternate report builders and host/library enrichment APIs have been removed. `CmDecoder::parse_json()` checks structural landmarks without exhaustive per-field validation. Reader DLLs return raw memory and identity; they do not interpret fields or create JSON.

All report creators supply complete raw CM bytes via CmRead. On IBM ULT3580 drives, the CLI reads the first 32 bytes from the live cartridge memory buffer, determines an initial transfer size with the shared header validator, then reads that many bytes from offset zero. The header must match. A larger final transfer must match the entire initial image prefix. The chip ID is the first four bytes in RF order, encoded as eight uppercase hexadecimal characters. The next byte is the XOR check byte. Logical MAM responses cannot supply a replacement chip ID.

The shared creator generates the event UUID and UTC epoch time and checks the same chip ID and serial on a verified update. The parser rejects missing or malformed tape.cm.chipid values. Format validation alone cannot authenticate an externally supplied scan.

`decode()` exposes decoded sections for inspection/tests. `parse_mam_attributes()` handles normalized SCSI attribute responses and `decode_ltfs()` interprets supplied attributes. These do not equate a SCSI attribute identifier with a physical NFC address.

## CM coverage through LTO-10

The [IBM TS4300 guide, p. 237](https://www.ibm.com/support/pages/system/files/inline-files/TS4300_user_guide_SC27-4629-08_0.pdf#page=237) gives the usable sizes through LTO-9. The [LTO Program LTO-10 specification overview](https://www.lto.org/lto-10/) gives the Generation 10 size.

| Generation | Usable bytes | 32-byte blocks | Evidence in this audit |
| --- | ---: | ---: | --- |
| 1–3 | 4,096 | 128 | Synthetic transfer and generation tests |
| 4–5 | 8,160 | 255 | Synthetic tests and two physical LTO-5 captures, including both MAM001 and MAM002 |
| 6–8 | 16,320 | 510 | Synthetic tests and a physical LTO-6 MAM002 capture |
| 9 | 32,640 | 1,020 | Synthetic transfer and generation tests |
| 10 | 32,736 | 1,023 | Synthetic transfer and generation tests |

The shared geometry code checks a nominal 32 KiB chip after the first 1,020 blocks. A valid protected manufacturer page with the known one-hot type encoding selects Generation 9 or 10. The latter requires three additional RFID blocks or a longer SCSI READ BUFFER from offset zero. An unrecognized manufacturer layout fails the size check. Never infer LTFS from capacity or generation.

These tests exercise the known encoding and transponder types 1–3. They cannot establish support for unobserved transponder IDs, manufacturer page revisions, application formats, usage snapshots, extended RFID commands on a specific reader, or a particular drive's raw buffer support. The [LTO Program licensing process](https://www.lto.org/licensing/licensing-process/) describes access to the detailed Ultrium Format Specification. Before declaring a new generation verified, compare a complete read-only capture against the drive's logical attributes and known tape contents, then add synthetic tests for any new layouts. Keep physical captures private. Read support does not extend RF writing beyond the reviewed 16 KiB profile.

## Supported layouts

| Page | Versions / bytes | Decoded fields |
| --- | --- | --- |
| Cartridge manufacturer `0x001` | 0, 1, 2 / 64 | Tape manufacturer string, cartridge serial, valid manufacture date, and generation from the internal cartridge-type bitmap. |
| Media manufacturer `0x002` | 0, 1 / 64 | Printable servowriter/manufacturer identity. |
| Initialisation `0x101` | 0 / 64 | Initializing drive manufacturer and ID. |
| Cartridge status `0x105` | 0, 2 / 32 | Thread/usage count, TapeAlert bits, unload status. Newer version-2 prefixes require agreement with the latest checked usage snapshot. |
| Cartridge status `0x105` | 3 / 64 and 4 / 96 | Thread count only, requiring agreement with the latest checked usage snapshot. Other modern status fields remain omitted pending layout verification. |
| Usage `0x108`â€“`0x10B` | 0 / 64 | Drive identity, thread count, data-set counters, retries, unrecovered errors, suspended-write counters. |
| Usage `0x108`â€“`0x10B` | 1, 2 / 96 | Updated 16-byte drive ID and shifted counters from the newer upstream layout. |

Usage entries are snapshots, not independent increments to sum together. Data-set counts are not byte counts. 64-bit counters are decimal strings so JSON consumers do not lose precision. Zero counts are retained. `tape.cm.usagecountsource` distinguishes a raw status thread count from a supplied normalized MAM load count.

Each `usage` item holds a `drive` object (`id`, `manufacturer`), its page version, and a `stats` object containing that snapshot's counters. Internal slot indices are not emitted. Checked snapshots are sorted by descending recorded thread count because their physical pages form a ring buffer. The newest checked count corroborates the current status page, regardless of physical slot. Zero-thread slots without a drive ID are omitted as unused. Display mount numbers use each snapshot's recorded count, with tape-count-minus-index only as a fallback for reports without per-snapshot counts.

Both the page table and individual pages must pass their four Reed-Solomon check bytes. The parser enforces ordered bounded pointers, unique page IDs, matching descriptor/header versions, and lengths. For the observed unprotected-table form, one leading zero-version PAD descriptor precedes the actual checked table. Unknown page versions, unsupported fields, and failed check bytes are omitted; they are not decoded with a guessed older layout.

The complete raw image remains in memory for decoding but `rawmemoryhex` is not serialized. JSON omits unknown/null/empty fields and sections, and does not expose a raw `mam` section. LTFS is included only for a known LTO-5+ generation with verified LTFS MAM evidence. For application page 0x0200, the page version and the MAM signature are separate. The 1,056-byte version 0 page supports both MAM001 and MAM002. Version 1 supports MAM002. If the page table identifies an application page but its checksum or records fail validation, the shared report marks an otherwise complete scan as partial. The CLI skips CM updates on partial reports. A cartridge with no application page can still produce a complete report. Its bounded big-endian ID/length records supply supported MAM attributes; a checked 0x0FFF/zero terminator is required. Unknown signatures/versions, bad checksums, duplicate common attributes and malformed lengths are rejected. Nonzero descriptor high flags are skipped rather than merged into common attributes, so additional partition-specific VCI records remain undecoded. Other physical MAM layouts remain unsupported. The NFC mapping is based on the complete local cartridge capture, not an assumption that SCSI attribute IDs are byte offsets. An ASCII medium label can be decoded without a localization attribute; non-ASCII labels still require the supported UTF-8 indicator.

## Verification

Synthetic golden blocks cover legacy/modern layouts, a counter above JavaScript's exact integer range, malformed tables, page corruption, unsupported versions with valid checksums, expected-chip validation, capture metadata, and full UTF-8 JSON construction. Check bytes were generated separately by polynomial division rather than by the production checksum function.

Hardware captures remain local and are never committed. Synthetic MAM002 pages cover positive LTFS, non-LTFS application names, flagged VCI duplicates, unsupported signatures, overrun lengths, missing terminators, duplicate attributes, checksum corruption and unused history slots.

Named MAM host, capacity, activity, health and drive-history fields are shared in libsquiz/src/mam_fields.cpp. Text supports ASCII, UTF-8 and UCS-2BE. Coherency output uses named fields and comparisons without opaque application hex dumps or repeated matching identifiers. See endpoint-license.md for paths, units and provenance.

`ReportBuilder::from_mam_partitions` accepts actual partition-number keyed attribute maps and keeps partition capacity/coherency separate under `tape.partitions`. CLI transport discovers and collects partitions while loaded; interpretation and JSON assembly remain in libsquiz.
