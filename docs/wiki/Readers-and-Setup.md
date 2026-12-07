# Readers and setup

LTO Squiz selects the first matching reader backend at startup. This version uses one selected reader at a time.

## ACR122 / Kmoon USB readers

The included `reader-dll/lto-squiz-kmoon.dll` supports the tested ACR122/PN532 device family through Windows PC/SC. The tested USB identity is VID `072F`, PID `2200`.

Connect the reader and allow Windows to finish setting it up before starting LTO Squiz. Similar-looking ACR122U products are sold under several retail names; appearance or a listing's name alone does not establish compatible electronics or firmware.

![Example ACR122U-style USB reader](https://raw.githubusercontent.com/gazillabyte/lto-squiz/main/docs/images/acr122u-reader-example.png)

## VeriTape USB serial readers

The included `reader-dll/lto-squiz-veritape.dll` searches suitable USB COM ports and checks for a compatible VeriTape CMR firmware response. You do not need to enter a COM number, and the port need not be COM19.

CMR firmware `7.04.0` has been verified with LTO-4 media. Identifying a newer chip does not guarantee a full read: LTO-6 support requires suitable vendor hardware and firmware. See the [VeriTape compatibility notes](https://github.com/gazillabyte/lto-squiz/blob/main/veritape-reader.md) before choosing hardware for newer generations.

## Position the cartridge

- Place the cartridge's CM corner over the reader antenna, rather than assuming the cartridge's center is the correct position.
- Keep only the intended tape or chip near the antenna. Nearby chips can cause changing identities or interrupted reads.
- Reduce gaps and keep metal away from the antenna.
- Keep the tape stationary until the scan finishes.

## Choose which modules are installed

In a portable installation, exit LTO Squiz before removing reader DLLs you will never use from `reader-dll`. Restore a module and restart the app to support that reader again. Keep the worker EXE beside the main executable. Do not manually alter files inside a Windows-managed installed package.

Reader DLLs are executable code. Install modules only from trusted sources. Developers can add hardware through the [common reader framework](https://github.com/gazillabyte/lto-squiz/blob/main/reader-dll-framework.md).

For access errors or failed discovery, see [Troubleshooting](Troubleshooting).
