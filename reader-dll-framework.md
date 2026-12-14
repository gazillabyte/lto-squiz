# Reader DLL framework

Copyright (c) 2026 GazillaByte. Licensed under the repository's MIT license.

Reader DLLs handle hardware discovery, presence/identity checks, and read-only raw CM transport. The main executable owns memory interpretation, LTFS/MAM decoding, settings, JSON files, and HTTPS delivery. Reader DLLs do not depend on the JSON or HTTP libraries.

`include/lto_squiz_detector.h` is the C ABI. Build for the host architecture, export exact undecorated names using `src/detector.def`, use `__cdecl`, and never let exceptions cross the boundary. All buffers belong to the caller; capacities are element counts, including space for a terminating UTF-16 diagnostic/name. No allocated memory is transferred across the boundary.

| Export | Contract |
| --- | --- |
| `check` | Return 1 with a nonempty terminated reader name, 0 for no supported reader, or -1 for an error. |
| `detect_cm` | Return 1 for confirmed CM identity, 0 for absence, or -1 for transport/protocol failure. |
| `get_cm_info` | Copy the identity cached by the successful `detect_cm` on the same thread; check `struct_size`. This performs no additional RF exchange. |
| `read_cm` | Read raw memory for the expected four-byte chip ID into the caller's buffer. Return 1 only for a complete read, 0 for an absent/replaced chip, or -1 for an error. Set the written count; partial reads are not successful results. |

CM type and chip identity are transport metadata, not decoded cartridge generation. The host validates returned lengths and identity before interpreting memory. Each full read verifies the expected chip identity before accepting the data.

`src/reader_framework.cpp` implements the exports for every transport: buffer validation, exception boundaries, serialized I/O, identity caching and raw-byte copying. A DLL supplies the `ReaderBackend` interface in `src/reader_backend.h`. Its find/probe/read/close methods handle the transport; the public ABI is unchanged.

The ACR122/PN532 implementation is `src/pcsc_reader_backend.cpp`, using `ReaderConnection` for retained PC/SC lifetime. `src/reader_framework.h` keeps its `ReaderDriver` descriptor for identity matching and RF callbacks; `src/kmoon.cpp` supplies that descriptor. `src/cm_protocol.cpp` implements the read-only PN532/LTO commands.

The VeriTape implementation is `src/veritape_reader_backend.cpp` plus `src/veritape_protocol.cpp`, built as `reader-dll/lto-squiz-veritape.dll`. It enumerates present Windows COM-port devices, filters the observed USB ID `04D8:000A` and VeriTape bus description, and confirms the firmware banner before accepting a port. It does not send identification commands to unrelated serial devices. The current implementation supports CMR 7.x framing and was developed against COM19 reporting CMR 7.04.0. The vendor driver identifies the USB controller family as Microchip PIC18F2450/2455/2550; this does not identify the RF front-end or imply compatibility with all PIC-based devices.

VeriTape uses native Windows serial I/O at 4800 baud, 8-N-1, no flow control, with bounded reads/writes and an explicit read-only command allowlist. Boost.CRC checks the CRC-A framing. Presence probes read the chip identity and block-zero geometry; full reads validate echoed block IDs and CRCs and recheck block zero before accepting the result. The tested CMR 7.04.0 reader completes LTO-4 reads but cannot read the full LTO-6 memory. Extended block reads are unit tested but await hardware qualification on compatible firmware. See [compatibility and test evidence](veritape-reader.md). Read sessions are explicitly closed, and `close_reader()` releases the retained COM handle outside the loader lock. Both reader transports run inside the existing worker-process timeout containment.

The executable searches only `reader-dll/lto-squiz-*.dll`, logs every discovered candidate, and selects the first successful `check` in filename order. It retains that module until all background work has finished. Missing exports and malformed DLLs are logged and skipped during discovery; older check-only DLLs remain discoverable but cannot provide CM reads.

Users of an unpackaged installation may exit the app and remove reader DLLs they never intend to use, then restart. Keep the required reader DLLs and restore removed ones from the distribution when needed. Signed MSIX/Store package files are managed by Windows; select a smaller DLL set before packaging rather than deleting installed package files.

## Optional CM programming extension

`write_cm` is a separate explicit opt-in export. Calling `check`, `detect_cm` or `read_cm` never programs memory. The host supplies the detected chip ID, complete before/after images, ordered 32-byte block indices and a permission value of exactly 1. The DLL performs only transport-level programming: it rejects protected/extended/duplicate/unlisted changes, compares the complete current before-image, rechecks chip/target blocks and verifies every block plus the full final image. It never retries programming after a failed ACK or uncertain result. Page allocation, SQIZ encoding and ownership checks stay in libsquiz. The Kmoon backend implements the bounded type-3 profile; VeriTape returns unsupported. Old third-party DLLs without the export remain usable for reading.
