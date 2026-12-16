# Reports and JSON

## Find your reports

Right-click the tray icon and choose **Saved reports**. Screen 105 groups files by manufacturer. Click a heading to group by that column, or click it again to reverse the group order. Double-click a report to add it to the tab window. To open several, use Ctrl or Shift to select rows, then right-click the selection and choose **Add to tabs**. The **Add to tabs** button does the same thing. The browser stays open until you close it. The browser includes legacy JSON reports and counts unreadable files as skipped.

The reports directory is

```text
%LOCALAPPDATA%\GazillaByte\LTO Squiz
```

Each desktop RFID read creates `<CMChipID>.squiz`, such as the synthetic filename `01020304.squiz`. The chip ID is eight uppercase hexadecimal characters. It is distinct from the manufacturer's cartridge serial number.

A later successful read of the same chip replaces that file. This folder is a current report per chip, not an append-only scan archive. A failed or incomplete read leaves the previous successful report intact. Copy reports elsewhere if you need historical snapshots.

Every report requires `tape.cm.chipid` in RF byte order, formatted as eight uppercase hexadecimal characters. Each scan replaces the local `<CMID>.squiz` file for that chip and receives a distinct event UUID.

## Format and fields

Files contain Unicode text encoded as **UTF-8**. JSON keys remain lowercase; the window uses friendly display labels. Unknown values and empty sections are omitted. Valid zero and false values are retained. Some large counters are decimal strings to preserve precision.

| Field or section | Meaning |
| --- | --- |
| metadata.creator | `LTO Squiz`. |
| metadata.schemaversion | Report schema version. |
| metadata.eventid, metadata.scantimestamp | Unique read-event ID and capture time as integer UTC Unix epoch seconds. |
| metadata.scanner | Selected scanner or tape-drive model. |
| tape.manufacturer, tape.serial | Cartridge manufacturer and cartridge serial, when decoded. |
| tape.ltogeneration, tape.manufacturedate | Verified generation and manufacture date. |
| tape.usagecount | Supported thread/load count, not RFID scan count. |
| tape.cm | Chip ID, numeric transponder type, byte counts and available count source. |
| usage | Available recorded drive identities and usage statistics. |
| health | Supported cartridge health information. |
| barcode | Barcode and source, if available; not invented from the chip ID. |
| tape.app.squiz | Valid Squiz application data, including available barcode, scan time/UUID and update counter. |
| tape.app.ltfs | Recognized LTFS metadata for an eligible LTO-5-or-newer cartridge. |

CM type values `1`, `2` and `3` describe the transponder type; they are not LTO generation numbers. The full raw CM image and a raw MAM section are not exported. Unknown application payloads are retained individually as hex under `tape.app.unknown`. Optional decoded fields depend on the CM layout and data actually available.

For exact keys, authentication headers, counter semantics and a synthetic example, see the [endpoint and JSON specification](https://github.com/gazillabyte/lto-squiz/blob/main/endpoint-license.md).

Reports contain operational identifiers and usage information. Review them before sharing; see [Privacy and security](Privacy-and-Security).


## Opening saved reports

Windows associates `.squiz` reports with LTO Squiz. Double-click a report to display its data in the property-grid dialog; additional files use the existing instance. Opening a saved file does not scan a reader, update a CM chip, call vendor callbacks or upload data. A viewer started this way exits when its last report window closes. Existing `.json` reports can also be opened explicitly with LTO Squiz; `.json` is not registered as an application-owned extension. The content remains UTF-8 JSON.

Application data is grouped under `tape.app`: `ltfs` and `squiz` contain recognized decoded fields. `unknown` is an array of nonempty unrecognized host application attributes, each with `attributeid`, numeric `format`, `readonly`, `bytecount` and lossless lowercase `rawhex`. Hex preserves all padding, binary bytes and invalid text. Unknown data is retained without claiming a vendor identity. Absent sections are omitted. Partition-specific unknown records use `tape.partitions[].app.unknown`; shared records appear once under `tape.app.unknown`. This changes the former root `ltfs` and `tape.squiz` paths.

Desktop and CLI reports share a first `metadata` object generated in libsquiz, including `creator`, `scanner`, `schemaversion`, `softwareversion`, `eventid`, integer UTC epoch `scantimestamp`, `transport`, `readstatus`, `cmupdated` and `leaderloaded`. Event UUID and creation time are generated internally. Both operation observations accept true, false, `"unknown"` or `"inapplicable"`. A verified update sets `cmupdated` to true without replacing the scan event. SCSI leader state comes from observed drive status rather than load permission; RFID uses inapplicable. Legacy capture-based report builders have been removed.

Standard non-LTFS application fields, such as attribute 0x0803, are decoded by name directly under `tape.app.usermediumtextlabel` and are not repeated under unknown. For LTFS, these fields remain under `tape.app.ltfs`. Invalid or unsupported application payloads remain raw. The desktop displays `scantimestamp`, `lastscantimestamp` and `dispatchtimestamp` in the local timezone with an offset; saved JSON and HTTP requests retain UTC epoch seconds. LTFS MAM date text has no timezone and is not converted.

All clients call the same `CmDecoder::create_json(CmRead, ReportMetadata)` entry point. Host/library enrichment is removed. `parse_json()` performs a structural sanity check without depending on field order or validating every decoded value. The parser rejects missing or malformed CM IDs.

## Structural checks

`CmDecoder::parse_json()` checks key structural indicators: an object report with metadata identity/time, a nonempty tape object, and object/array shapes for optional CM, application and usage sections. Fields can appear in any order, and optional decoded values are not individually validated. This is a format sanity check, not proof that tape data is readable or that the report is authentic.

## Migration from 1.0.2

Use `metadata.creator`, `metadata.scanner`, `metadata.schemaversion`, `metadata.eventid` and `metadata.scantimestamp` instead of root envelope fields. `scantimestamp` is integer UTC epoch seconds. LTFS moves from root `ltfs` to `tape.app.ltfs`; Squiz moves from `tape.squiz` to `tape.app.squiz`. Non-LTFS standard labels live directly under `tape.app`. The removed `source` and drive-dependent `vendor` enrichment sections have no replacement. Only agreed acquisition metadata and cartridge-derived fields are emitted.
