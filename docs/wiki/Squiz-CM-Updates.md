# Optional Squiz CM user-data updates

Squiz CM updates are **off by default**. Reading CM and moving/loading/unloading cartridges are independent of permission to write application user data. Full drive loading may still change drive-maintained mount counters/history.

## Desktop

1. Open **Options** in the tray or report window. The command shows what clicking it will do. **Enable Squiz CM updates** means updates are currently off.
2. Enable updates only for cartridges you are authorized to mark. The selection persists across restarts in your Windows registry. Choose **Disable Squiz CM updates** when finished.
3. Scan a cartridge or use **Check now**. If no Squiz record exists, the barcode-only dialog asks for its barcode (at most ten printable ASCII bytes). **Cancel** declines initialization.
4. After an accepted new record is written and verified, a message box confirms success. Errors are logged and are not reported as successful updates.

With updates off, the desktop skips all write checks. With updates on, a readable cartridge that does not support writing (such as a type-2 LTO-4 CM) produces a warning. The app still displays and saves the original scan and runs configured uploads and callbacks. The update preference stays enabled for the next compatible cartridge.

If programming starts and verification fails, the report uses the original data with `metadata.cmupdated` set to `"unknown"`. The desktop disables further updates. Inspect the log and cartridge before enabling writes again. Use **Check now** to rescan a cartridge that is still on the reader.

## CLI

The setup helper asks whether Squiz may update CM with user data; **No** is selected by default. Only `read_only: false` explicitly enables updates. `--verbose`, movement and `allow_full_load` do not enable them.

For a stand-alone drive, optional `cm_update: {barcode: 'EXAMPLE01'}` supplies the barcode. Library runs do not ask for one shared barcode: a missing Squiz barcode is filled per cartridge from its available physical/MAM barcode. Existing nonempty Squiz barcodes are preserved. An explicitly empty stand-alone barcode clears it.

## What is written

Squiz uses the agreed 128-byte `SQIZ` version-1 record in private MAM attribute `0x1700`, separate from LTFS fields. It records available barcode and scan UUID/time/counter, with reserved registration UUID fields and CRC-32 validation. The common library owns encoding, ownership checks and interpretation.

Existing foreign data, unsupported versions, invalid checksums and read-only attributes are refused. Updates check identity, preserve unrelated data and verify readback. Uncertain writes are not blindly retried. Support depends on reader/drive firmware and writable application space.

This does not write magnetic backup payloads or replace LTFS application fields. It does leave a persistent Squiz marker on the cartridge; do not enable it on other people's tapes without permission. Registration owner/reseller/order UUID assignment is not an end-user setup feature in this release.

See the [record format and verification rules](https://github.com/gazillabyte/lto-squiz/blob/main/cm-application-data.md).

Reports expose validated CM data under `tape.app.squiz`. After a successful readback, the common creator records `metadata.cmupdated: true` while preserving the same event UUID and creation time. An uncertain write is not reported as verified or silently retried.
