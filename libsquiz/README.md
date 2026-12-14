# libsquiz

Copyright (c) 2026 GazillaByte. MIT licensed, with preserved upstream MIT notices in `licenses/`.

`libsquiz` is LTO Squiz's portable C++17 interpretation and report library. The Windows tray application and Windows/Linux CLI share it. Its public dependency is nlohmann/json (3.11 or later). Building also requires header-only Boost CRC and UUID utilities; installed consumers do not require Boost headers.

It provides raw RFID CM page decoding and integrity checks, standard SCSI MAM response parsing, manufacturer/serial/generation/usage interpretation, supported mount-history decoding, LTFS detection and a common JSON report builder. Missing data is omitted. SCSI reports do not invent RF chip IDs or raw mount history. JSON keys remain lowercase and schema version remains `1.0`; the existing barcode object is preserved.

The library performs no direct device I/O, tape movement, HTTP calls, credential storage or file persistence. Its opt-in MAM updater invokes caller-supplied read/write callbacks and verifies the result. Applications provide capture metadata and acquire bytes using their own transports. Instances are stateless and can be used concurrently with separate caller-owned inputs.

## Build and install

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

## Create a report

All identifiers below are synthetic. `response` is the complete byte buffer returned by SCSI READ ATTRIBUTE, including its four-byte length header:

```cpp
#include <squiz/squiz.hpp>

squiz::CmCapture capture{
    "Synthetic tape drive", "caller-generated-event-id", "2020-01-01T00:00:00Z", {}, 0
};
squiz::ReportSource source;
source.device = "synthetic-device";
source.drive = {"TEST", "MODEL", "REV", "SYNTHETIC-SERIAL"};
auto document = squiz::ReportBuilder{}.from_mam_response(response, capture, source);
std::string utf8 = document.dump(2) + "\n";
```

Use `from_mam_attributes()` if attributes are already parsed. Optional `LibrarySource` records changer, source/drive/actual return elements and a physical barcode fallback. Existing MAM barcode values retain precedence.

For RFID memory, supply the detected chip ID and type in `CmCapture`, then call `from_raw_cm(memory, capture, optional_attributes)`. Header identity and page checks are validated before producing the report. `CmDecoder` also exposes field-only decoding, strict MAM parsing and the compatible `create_json()` / `create_mam_json()` UTF-8 string methods.

Invalid input or missing required capture metadata throws a standard exception. Applications decide how to report errors, save the document and deliver callbacks. Unsupported fields are omitted rather than guessed. These C++ interfaces require a compatible compiler, standard library and nlohmann/json version; they are not a stable C ABI for reader or callback DLLs.

## Squiz CM updates

`application_data.hpp` defines the version-1 128-byte payload and presence flags. Explicit `ApplicationUpdate::requested = true` is required for planning or callback-driven updates; the default is false. `plan_application_update` handles the logical record, `update_mam_application` performs ownership/staleness/readback checks around transport callbacks, and `plan_raw_application_update` builds a checked raw MAM002 before/after/block plan for an external reader. Neither planner performs hardware I/O. See the [full format and update contract](../cm-application-data.md).
