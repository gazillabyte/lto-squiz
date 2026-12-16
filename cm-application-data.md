# Squiz CM application data, version 1

Copyright (c) 2026 GazillaByte. MIT license.

The desktop and CLI share the encoding and update rules implemented by `libsquiz`. CM user-data writing is disabled by default. Reading CM and moving tapes do not enable writing Squiz data.

## Allocation and layout

Squiz uses **private host MAM attribute `0x1700`, binary format, exactly 128 bytes**. This is a project-selected vendor-specific identifier, not an allocation granted by a standards body. Drive firmware must accept this attribute; rejection is reported without falling back to an LTFS field. Existing non-Squiz content at the same identifier is never replaced.

| Offset | Bytes | Field |
| --- | --- | --- |
| `0x00` | 4 | ASCII `SQIZ` |
| `0x04` | 2 | Schema version, 1 |
| `0x06` | 2 | Presence flags |
| `0x08` | 16 | Owner UUID |
| `0x18` | 16 | Reseller UUID |
| `0x28` | 16 | Purchase order UUID |
| `0x38` | 8 | Dispatch timestamp |
| `0x40` | 10 | Barcode |
| `0x4A` | 16 | Last scan UUID |
| `0x5A` | 8 | Last scan timestamp |
| `0x62` | 4 | Update counter |
| `0x66` | 22 | Reserved, zero |
| `0x7C` | 4 | CRC32 over bytes 0–123 |

Integers and the stored CRC use big-endian byte order. Timestamps are unsigned UTC Unix seconds; zero means unassigned. UUIDs use RFC 9562/network byte order, never native Windows GUID structure order; all-zero means unassigned. Barcode contains up to ten printable ASCII bytes followed by null padding. Ten-character values need no terminator. Values are never truncated. Serialization uses explicit byte operations, not packed native-structure writes.

The checksum is CRC-32/ISO-HDLC: polynomial `0x04C11DB7` (reflected `0xEDB88320`), initial value and final XOR `0xFFFFFFFF`, reflected input/output. Its check value for `123456789` is `0xCBF43926`. This payload checksum is distinct from physical CM page checks and RF CRC-A.

## Flags

Flags are derived from the actual values rather than independently editable:

| Bit | Mask | Populated field |
| --- | --- | --- |
| 0 | `0x0001` | Owner UUID |
| 1 | `0x0002` | Reseller UUID |
| 2 | `0x0004` | Purchase order UUID |
| 3 | `0x0008` | Dispatch timestamp |
| 4 | `0x0010` | Barcode |
| 5 | `0x0020` | Last scan UUID |
| 6 | `0x0040` | Last scan timestamp |
| 7–15 | `0xFF80` | Reserved; zero in version 1 |

An assigned UUID is nonzero, an assigned timestamp is nonzero, and an assigned barcode is nonempty. A valid record must have flags matching its fields exactly. Unknown flags, nonzero reserved bytes, unsupported versions, malformed padding and invalid CRCs prevent replacement. Flags express presence, not authenticity, permissions or UUID ownership.

## Update rules

`ApplicationUpdate::requested` defaults to false. Both planning and callback-driven updating reject a request without explicit permission, before invoking any write callback. A new record may occupy an absent attribute or an existing exactly 128-byte all-zero allocation. Any other value must decode as a valid version-1 Squiz record.

New records begin at counter zero in memory; the first recorded scan stores counter **1**. Each subsequent update increments once, records the scan event UUID and timestamp, and recomputes flags and CRC. Counter exhaustion is an error, never wraparound. Optional patch fields omitted by the caller preserve existing registration; explicit empty/zero patches clear them. Normal scans preserve existing owner/reseller/order/dispatch/barcode values. The desktop leaves these UUIDs unassigned. The [unassigned tape list](endpoint-license.md#list-unassigned-tapes) uses a separate server-generated tape UUID for selection. Uploading or listing a tape does not write entity UUIDs to CM.

The MAM updater requires manufacturer and serial identity, compares a fresh full attribute snapshot with the scanned snapshot, writes only `0x1700`, then verifies the payload and all unrelated attributes. No program write is retried after an error or uncertain result. Verification failure does not trigger speculative rollback. An update counter is an observation in the current record, not an atomic distributed sequence number.

Some drive firmware returns private attribute `0x1700` with an ASCII descriptor even when binary was requested. Squiz accepts binary or ASCII-labelled containers only when the complete 128-byte binary payload passes the signature, version, CRC, flags, reserved-byte and field checks. It never converts the payload to text; localized TEXT descriptors and foreign ASCII contents remain refused. Readback must match the exact written payload and remain writable.

Creating a previously absent attribute consumes MAM space. Verification permits attribute `0x0004` to decrease only for a new allocation, with its eight-byte binary format and read-only metadata preserved. Existing-record updates still require its unchanged value. Every other attribute remains byte-exact. A physically observed allocation consumed 132 bytes for the 128-byte payload and its internal attribute overhead.

## CLI

Omitted `read_only` and the helper's default No both mean no CM update. Explicit `read_only: false` enables the update. The helper optionally asks for a Squiz barcode. YAML can specify `cm_update: {barcode: "SYNTH001"}` (synthetic example); omission preserves existing data or uses the physical/MAM barcode when its Squiz barcode is empty. An explicitly empty value clears it. Registration patch types are available to library clients, without inventing a commercial UUID mapping service.

The CLI obtains a SCSI reservation for update operations. During library traversal it prepares and verifies the update **before unloading**, then returns the cartridge before JSON saving/upload. An update failure enters the existing cartridge-return cleanup path. Windows/Linux adapters use a dedicated Data-Out operation restricted to a valid Squiz payload, a single `0x1700` descriptor and WRITE ATTRIBUTE `0x8D` with write-through-cache set. Tape-data write opcodes remain excluded.

## Desktop

The **Options > Update Squiz CM user data** toggle is available in both the report window and tray menu and defaults Off. Both menus use the same persisted setting and refresh their check mark from the current application state. Its persisted DWORD is `HKCU\Software\GazillaByte\LTO Squiz\CMUpdatesEnabled`; missing, malformed and values other than 1 mean Off. Connection credentials continue to use Credential Manager independently.

With the toggle on, a cartridge without Squiz data opens property-grid dialog **103**, containing only an editable Barcode row. **OK** explicitly initializes that cartridge; **Cancel** leaves it unchanged. After programming and readback verification succeed, an information message confirms that the Squiz CM data was updated and verified. Cancelled or failed writes do not show that success message. Commercial registration UUIDs are not requested in this dialog; existing values remain preserved. Existing valid Squiz records update scan metadata without asking for registration again. A programming error disables further desktop updates and attempts to persist Off; inspect the log/cartridge before explicitly enabling again.

The initial Kmoon RFID write profile supports checked **type-3, 16,320 readable bytes, MAM002 version-1 3,104-byte application pages**, with protection boundary block 7 and initialization flag zero. The allocator preserves unrelated records and partition selectors, uses only table-declared empty space, validates page/table checks and refuses unsupported layouts, noncanonical tails, insufficient space and extended-address writes. VeriTape programming is unsupported. A local pre-write image is saved below the application's `cm-backups/<event UUID>/` directory.

The reader DLL receives complete before/after images and ordered block changes. It compares the current image, rechecks selected chip/target blocks, writes only unprotected low-address blocks, checks each ACK and block readback, and compares the complete final image. New application pages precede their table activation; page checks precede publication. RF retries are disabled during programming; the bounded 102.4 ms programming receive timeout is restored to the documented 51.2 ms baseline afterward, alongside saved RF registers. Multi-block EEPROM updates are not power-fail atomic. A retained backup is evidence, not permission for an automatic raw restore.

## JSON and validation

Validated data appears under `tape.app.squiz`: version, updatecounter and populated owneruuid, reselleruuid, orderuuid, dispatchtimestamp, barcode, lastscanuuid and lastscantimestamp. Zero/unassigned optional values are omitted. Foreign/invalid data is omitted during read-only interpretation and refused during updating. The existing root barcode object and LTFS fields retain their current schema.

Tests use synthetic byte images and injected SCSI/RFID transports. They cover the independent CRC golden value, offsets, flags, stale snapshots, permission defaults, foreign/read-only records, counter overflow, ACK failures, mismatching readback, registry persistence and library return cleanup. A controlled IBM ULT3580-HH5/H977 test stored the 128-byte record in `0x1700`; readback after unload/reload verified its signature, fields and CRC. LTFS metadata and partition capacity fields remained unchanged. The test exposed the ASCII descriptor and free-space allocation behaviours described above. Corrected end-to-end write verification and updates of an existing record still need subsequent physical qualification; the corrected recognition/verification rules are covered by synthetic tests. Earlier RFID text-marker tests do not qualify this new record on other devices.

References: [IBM LTO SCSI reference](https://www.ibm.com/support/pages/system/files/inline-files/%5BAPPROVED%5D%20LTO%20SCSI%20Reference%20GA32-0928-06.pdf) for host attribute ranges and WRITE ATTRIBUTE; [PN532 user manual](https://www.nxp.com/docs/en/user-guide/141520.pdf) for RF framing/timing; [RFC 9562](https://www.rfc-editor.org/rfc/rfc9562) for UUID representation.

Library setup never asks for a single Squiz barcode. During an explicitly enabled update, each cartridge uses its own library barcode (or MAM barcode if no physical label is available) only when its existing Squiz barcode is empty. Existing nonempty Squiz barcodes are preserved. Legacy `cm_update.barcode` values are ignored for library configurations; explicit barcode patches remain a stand-alone option.
