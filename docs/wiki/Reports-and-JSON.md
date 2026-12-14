# Reports and JSON

## Find your reports

Right-click the tray icon and choose **Open reports folder**. The folder is:

```text
%LOCALAPPDATA%\GazillaByte\LTO Squiz
```

Each desktop RFID read creates `<CMChipID>.squiz`, such as the synthetic filename `01020304.squiz`. The chip ID is eight uppercase hexadecimal characters. It is distinct from the manufacturer's cartridge serial number.

A later successful read of the same chip replaces that file. This folder is a current report per chip, not an append-only scan archive. A failed or incomplete read leaves the previous successful report intact. Copy reports elsewhere if you need historical snapshots.

CLI filenames use a library barcode when available, otherwise a serial/identity or event ID. CLI reports live in the configured `output_dir`. Hardware-specific unavailable fields are omitted.

## Format and fields

Files contain Unicode text encoded as **UTF-8**. JSON keys remain lowercase; the window uses friendly display labels. Unknown values and empty sections are omitted. Valid zero and false values are retained. Some large counters are decimal strings to preserve precision.

| Field or section | Meaning |
| --- | --- |
| creator | `LTO Squiz`. |
| schemaversion | Report schema version. |
| eventid, capturedat | Unique read-event ID and UTC capture timestamp. |
| reader | Selected reader's name. |
| tape.manufacturer, tape.serial | Cartridge manufacturer and cartridge serial, when decoded. |
| tape.ltogeneration, tape.manufacturedat | Verified generation and manufacture date. |
| tape.usagecount | Supported thread/load count, not RFID scan count. |
| tape.cm | Chip ID, numeric transponder type, byte counts and available count source. |
| usage | Available recorded drive identities and usage statistics. |
| health | Supported cartridge health information. |
| barcode | Barcode and source, if available; not invented from the chip ID. |
| source | CLI transport, drive and available library slot/barcode information. |
| tape.squiz | Valid Squiz application data, including available barcode, scan time/UUID and update counter. |
| vendor | Named private MAM extensions and available decoded values/metadata. |
| ltfs | Recognized LTFS metadata for an eligible LTO-5-or-newer cartridge. |

CM type values `1`, `2` and `3` describe the transponder type; they are not LTO generation numbers. Raw CM memory and a raw MAM section are not exported in the JSON. Optional decoded fields depend on the CM layout and data actually available.

For exact keys, authentication headers, counter semantics and a synthetic example, see the [endpoint and JSON specification](https://github.com/gazillabyte/lto-squiz/blob/main/endpoint-license.md).

Reports contain operational identifiers and usage information. Review them before sharing; see [Privacy and security](Privacy-and-Security).


## Opening saved reports

Windows associates `.squiz` reports with LTO Squiz. Double-click a report to display its data in the property-grid dialog; additional files use the existing instance. Opening a saved file does not scan a reader, update a CM chip, call vendor callbacks or upload data. A viewer started this way exits when its last report window closes. Existing `.json` reports can also be opened explicitly with LTO Squiz; `.json` is not registered as an application-owned extension. The content remains UTF-8 JSON.
