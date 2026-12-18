# VeriTape reader

Copyright (c) 2026 GazillaByte. Licensed under the repository's MIT license.

`reader-dll/lto-squiz-veritape.dll` implements the common reader ABI. The DLL returns raw CM bytes; the executable's `CmDecoder` interprets them and creates JSON. It uses Windows SetupAPI/serial I/O and Boost.CRC from vcpkg.

## Discovery

The DLL enumerates present COM-port devices, filters USB VID/PID `04D8:000A` and a VeriTape bus description, and verifies the `CMR Version 7.x` banner. It does not probe unrelated COM ports. The COM number is discovered rather than fixed at COM19. Only the observed USB identity is currently supported; other VeriTape USB identities require verified hardware details.

The [vendor INF](https://www.veritape.mptapes.com/LTO_CM/driver/mchpcdcv.inf) identifies the USB controller family as Microchip PIC18F2450/2455/2550. This does not establish the RF front-end chipset. The DLL is named for VeriTape because it implements that reader's firmware interface.

## Read-only interface

Serial settings are 4800 baud, eight data bits, no parity, one stop bit and no flow control. An ESC requests the version banner. Binary packets carry CRC-A, low byte first. The implementation permits only identity (`81`), ordinary/extended block reads (`82`/`83`), read-session start (`92`) and session end (`90`). No write, erase or firmware-update commands are implemented.

Responses are checked for length, CRC, opcode and echoed block number. A full read checks the chip identity before reading and validates block zero again at completion. Failures return no partial memory. Read-session cleanup is attempted on every exit, and `close_reader` closes the retained COM handle outside the Windows loader lock. The existing worker process contains stalled or crashed drivers.

## Compatibility and verification

The attached reader reports CMR **7.04.0**. Hardware tests confirmed discovery, chip identification, and a complete **8,160-byte LTO-4** read. The executable decoded manufacturer, serial, generation and usage from that capture. An LTO-6 chip was identified, but its full memory cannot be read by this reader version. The DLL rejects that combination with an upgrade explanation before attempting unsupported block reads; it never fabricates missing memory or replaces a good JSON with a partial report.

The [vendor's LTO-6 compatibility page](https://www.veritape.mptapes.com/veritape_lto6.html) requires firmware 7.7.0 or later and says older units require a hardware upgrade. [LTO-9 support](https://www.veritape.mptapes.com/veritape_rel.html) requires 7.7.1 or later. Extended reads are implemented and unit tested, but newer firmware and complete LTO-6+ captures still require hardware qualification. Firmware version alone does not establish support for every cartridge generation.

Protocol tests cover framing, CRC failure, malformed/truncated/error responses, identity changes, partial failures, session cleanup and the old-firmware capacity guard. The serial interface was determined for interoperability by observing the reader's own communication and analysing the publicly downloadable vendor software; no vendor code is included or redistributed.
