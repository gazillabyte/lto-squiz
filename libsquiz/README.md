# libsquiz

Copyright (c) 2026 GazillaByte. MIT licensed, with preserved upstream MIT notices in `licenses/`.

`libsquiz` is LTO Squiz's portable C++17 interpretation and report library. The Windows tray application and Windows/Linux CLI share it. Its public dependency is nlohmann/json (3.11 or later). Building also requires header-only Boost CRC and UUID utilities; installed consumers do not require Boost headers.

It provides raw RFID CM page decoding and integrity checks, standard SCSI MAM response parsing, manufacturer/serial/generation/usage interpretation, supported mount-history decoding, LTFS detection and a common JSON report builder. Missing data is omitted. Every report requires `tape.cm.chipid` in RF byte order, formatted as eight uppercase hexadecimal characters. Each scan replaces the local `<CMID>.squiz` file for that chip and receives a distinct event UUID. JSON keys remain lowercase and schema version remains `1.0`; the existing barcode object is preserved.

The library performs no direct device I/O, tape movement, HTTP calls, credential storage or file persistence. Its opt-in MAM updater invokes caller-supplied read/write callbacks and verifies the result. Applications optionally provide capture metadata and acquire bytes using their own transports. Instances are stateless and can be used concurrently with separate caller-owned inputs.

## Build and install

### Rust library

The Cargo crate provides raw CM transfer sizing and JSON report validation. The shared functions accept raw CM from any reader and operate without CMake or a C++ toolchain. Full cartridge field decoding, report generation, and write planning still live in the C++ library.

```toml
[dependencies]
squiz_rust = { package = "libsquiz", path = "../lto-squiz/libsquiz" }
```

Use `squiz_rust::parse_report(&bytes)` for an existing JSON report and `squiz_rust::raw_image_size(&bytes)` for raw CM. Run `cargo test --locked --manifest-path libsquiz/Cargo.toml` to test the crate.

Configure CMake with `-DLIBSQUIZ_USE_RUST=ON` to use the crate from the desktop or CLI. With Cargo available, CMake builds the DLL (Windows MSVC x64) or shared object (native Linux), then links it through the versioned C ABI in `include/squiz/rust_ffi.h`. The existing C++ entry points remain available. The option defaults to off during the transition. Use separate build directories for configurations with and without Rust. With the installed Windows SDK, place the DLL beside the consuming application or on its search path.

### Native prerequisites for Cargo consumers

A Rust project that compiles the existing C++ validator during its Cargo build also needs CMake 3.24 or later, a C++17 compiler, Boost development headers, and the nlohmann/json CMake package at version 3.11 or later. Install these in the build container before running `cargo test`. On Fedora 44:

```sh
dnf install -y gcc-c++ cmake make ninja-build boost-devel json-devel
cargo test
```

Fedora calls the nlohmann/json development RPM `json-devel`. For dependencies installed outside the system paths, pass their installation prefix in `CMAKE_PREFIX_PATH` through the native build. CMake needs the package configuration for nlohmann/json as well as the headers.

### Standalone C++ SDK

Install Boost development headers and nlohmann/json using vcpkg or your Linux distribution, then:

```sh
cmake -S libsquiz -B build/libsquiz -DCMAKE_BUILD_TYPE=Release
cmake --build build/libsquiz --config Release
ctest --test-dir build/libsquiz -C Release --output-on-failure
cmake --install build/libsquiz --config Release --component libsquiz-sdk --prefix build/libsquiz-sdk
```

For vcpkg, supply `-DCMAKE_TOOLCHAIN_FILE=.../scripts/buildsystems/vcpkg.cmake`. Windows builds default to the static MSVC runtime; consumers must use a compatible runtime and dependency triplet. The artifacts are `libsquiz.lib` on Windows and `libsquiz.a` on Linux. The SDK is an explicit install component so it does not enlarge normal application packages.

Consume the installed SDK with its prefix in `CMAKE_PREFIX_PATH`:

```cmake
find_package(libsquiz CONFIG REQUIRED)
target_link_libraries(your_application PRIVATE squiz::squiz)
```

Within this repository, `add_subdirectory(libsquiz)` exposes the same target. The standalone directory includes its sources, public headers, package configuration, tests and license notices.

## Convert raw CM to JSON

```cpp
#include <squiz/squiz.hpp>

// raw_cm is a complete raw chip image, including its checked header.
std::string json = squiz::CmDecoder{}.create_json(raw_cm, "Kmoon ACR122", "1.0");
```

The caller supplies the scanner/model and schema version. A `metadata` object appears first; CM-derived fields follow unchanged. The creator generates a fresh v4 `eventid` and integer UTC epoch-seconds `scantimestamp` internally on each call; neither is an argument. These identify report creation, including when reprocessing saved raw data. Blank scanner/schema is rejected and UTF-8 scanner names are preserved.

Pass `ReportMetadata` to also supply software version, transport, read result and actual operation observations:

```cpp
squiz::ReportMetadata metadata;
metadata.scanner = "Kmoon ACR122";
metadata.schema_version = "1.0";
metadata.transport = squiz::ScanTransport::Rfid;
metadata.read_status = squiz::ReadStatus::Complete;
metadata.cm_updated = squiz::TruthValue::False;
metadata.leader_loaded = squiz::TruthValue::Inapplicable;
auto json = squiz::CmDecoder{}.create_json(raw_cm, metadata);
```

`TruthValue` has `True`, `False`, `Unknown` and `Inapplicable`. JSON `cmupdated` and `leaderloaded` contain native booleans or the strings `"unknown"` / `"inapplicable"`. Defaults are unknown. Only verified updates are true; an uncertain write remains unknown. Permissions alone do not establish an observation. RFID leader loading is inapplicable. `transport` and `readstatus` default to `"unknown"`. Optional software version is omitted when empty.

CM interpretation remains deterministic: it includes `tape.cm.chipid` in RF byte order and every supported raw usage statistic under `usage[].stats`. A SCSI READ ATTRIBUTE response is a different representation and must use the explicit MAM parser. No external barcode is added by this API.

For data without metadata, `create_json(raw_cm)` returns only the decoded CM fields; `decode(raw_cm)` returns those fields as an ordered JSON object. Both RFID backends pass raw images to this one decoder; neither reader DLL interprets the JSON.

## One complete-report creator

Desktop and CLI both call exactly `CmDecoder::create_json(const CmRead&, const ReportMetadata&)`. `CmRead.data` requires a complete raw CM image from RFID or SCSI. SDK consumers using partition maps must switch to raw bytes for report creation. Format-specific acquisition does not create a second report-generation path. Missing raw mount pages cannot be reconstructed from drive-identity attributes.

```cpp
squiz::CmRead input{raw_cm, {}};
auto json = squiz::CmDecoder{}.create_json(input, metadata);
auto report = squiz::CmDecoder{}.parse_json(json);
```

`parse_json()` checks the basic outline: a report object, metadata identity/time, a required tape.cm.chipid and the shapes of optional application and usage sections. Field order and additional decoded fields are accepted. It is not exhaustive schema validation or proof of authenticity. Removed source/vendor enrichment sections are rejected.

After a verified CM update, provide the updated acquisition data and the prior report in `CmRead.previous_report`, then call the same creator with the observed updated status. The library checks tape identity and retains that scan's generated event UUID/time. Clients do not patch JSON. Device paths, current-drive identities, library slots, changer barcodes and vendor-specific enrichment APIs are removed. Barcode data already recorded in CM remains supported.

Legacy capture-based report builders and their alternate envelopes have been removed; applications use only the common creator. The no-metadata overload is a diagnostic CM-fields serializer, not an application report generator. See the non-negotiable rule in [development.md](../development.md).

## Squiz CM updates

`application_data.hpp` defines the version-1 128-byte payload and presence flags. Explicit `ApplicationUpdate::requested = true` is required for planning or callback-driven updates; the default is false. `plan_application_update` handles the logical record, `update_mam_application` performs ownership/staleness/readback checks around transport callbacks, and `plan_raw_application_update` builds a checked raw MAM002 before/after/block plan for an external reader. Neither planner performs hardware I/O. See the [full format and update contract](../cm-application-data.md).

Application data is grouped under `tape.app`: `ltfs` and `squiz` contain recognized decoded fields. `unknown` is an array of nonempty unrecognized host application attributes, each with `attributeid`, numeric `format`, `readonly`, `bytecount` and lossless lowercase `rawhex`. Hex preserves all padding, binary bytes and invalid text. Unknown data is retained without claiming a vendor identity. Absent sections are omitted. Partition-specific unknown records use `tape.partitions[].app.unknown`; shared records appear once under `tape.app.unknown`. This changes the former root `ltfs` and `tape.squiz` paths.

Desktop and CLI reports share a first `metadata` object generated in libsquiz, including `creator`, `scanner`, `schemaversion`, `softwareversion`, `eventid`, integer UTC epoch `scantimestamp`, `transport`, `readstatus`, `cmupdated` and `leaderloaded`. Event UUID and creation time are generated internally. Both operation observations accept true, false, `"unknown"` or `"inapplicable"`. A verified update sets `cmupdated` to true without replacing the scan event. SCSI leader state comes from observed drive status rather than load permission; RFID uses inapplicable. Legacy capture-based report builders have been removed.

Standard non-LTFS application fields, such as attribute 0x0803, are decoded by name directly under `tape.app.usermediumtextlabel` and are not repeated under unknown. For LTFS, these fields remain under `tape.app.ltfs`. Invalid or unsupported application payloads remain raw. The desktop displays `scantimestamp`, `lastscantimestamp` and `dispatchtimestamp` in the local timezone with an offset; saved JSON and HTTP requests retain UTC epoch seconds. LTFS MAM date text has no timezone and is not converted.
