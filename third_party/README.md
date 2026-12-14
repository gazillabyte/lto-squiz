# Decoder candidates

## Runtime libraries

The tape-drive CLI uses CLI11 (BSD-3-Clause), libcurl (curl license), nlohmann/json (MIT), spdlog (MIT), fmt (MIT) and Boost UUID (Boost Software License). Windows dependencies are resolved through the existing pinned vcpkg manifest. Linux also links the BSD-2-Clause `libsgutils2` pass-through library from sg3_utils; the linked library interface and implementations carry their own BSD notices even though the wider sg3_utils utility collection includes GPL programs. No sg3_utils utility program is copied or invoked. Linux packages supply the shared libraries and their license files.

Windows SCSI access uses Microsoft's native pass-through API. Standard-library facilities cover filesystem handling, timestamps and cancellation flags. JSON construction, argument parsing, UUID generation, HTTP/TLS and logging are not reimplemented. The common SCSI code defines the small command set and device-independent workflow required by LTO Squiz.

## Configuration and barcode matching

The interactive configuration wizard uses PDCurses on Windows (vcpkg `pdcurses`, with its upstream public-domain notices retained) and ncurses on Linux (the distribution's ncurses license). Runtime YAML execution does not initialize curses or require an interactive terminal. Linux PTY tests exercise the real wizard with entirely synthetic devices.

The CLI uses yaml-cpp (MIT) for configuration. On Windows, barcode wildcards use Pranav's MIT-licensed [glob](https://github.com/p-ranav/glob) `fnmatch` implementation, vendored unchanged from commit `e32490404eebf9d2612700d18083452ddce1150e` in `third_party/glob/glob.hpp`. Its license is retained in that directory and installed with Windows builds. Unix builds use the system POSIX `fnmatch` implementation; the Fedora spec removes the unused matcher before building. LTO Squiz adds whole-pattern exclusion syntax `!(pattern)` and `!(pattern)*` around that matcher; this shorthand is not a complete Bash extglob implementation.

## Decoder references

These pinned upstream shell scripts are retained for reference and are not executed or shipped as runtime dependencies. `CmDecoder` in `libsquiz/include/squiz/decoder.hpp`, `libsquiz/src/cm_decode.cpp`, and `libsquiz/src/cm_pages.cpp` contains our native C++ adaptation of the checked layouts. Each upstream directory retains its MIT license and records its repository/commit in `upstream.json`; GazillaByte's copyright does not replace those notices. Packaged builds include `licenses/lto-cm-analyzer.txt`.

| Directory | Project | Evaluation |
| --- | --- | --- |
| `lto-cm-analyzer` | [Kevin-Nakamoto/LTO-CM-Analyzer](https://github.com/Kevin-Nakamoto/LTO-CM-Analyzer) | Raw binary/EML CM decoder, Bash plus command-line utilities. Based on LTO-1; its author documents incorrect modern-generation decoding. |
| `lto-cm-analyzer-errolt` | [errolt/LTO-CM-Analyzer](https://github.com/errolt/LTO-CM-Analyzer) | Adds an updated 96-byte usage layout with a 16-byte drive ID and shifted counters. Potential reference for newer cartridges, not a version-aware native library. |

The original project's [LTO-6 issue](https://github.com/Kevin-Nakamoto/LTO-CM-Analyzer/issues/2) includes raw dumps and drive-reported counter values. Its after-eject download contains only 8,160 bytes while its header specifies a nominal 16 KiB chip; our complete-image decoder rejects that truncated sample. We do not pad it and call it a complete read. The C++ adaptation verifies table/page checks, versions, lengths, and bounds against synthetic golden blocks and our complete 8,160/16,320-byte hardware samples. It selects 64-byte version-0 and 96-byte version-2 usage layouts separately. The fork changes those offsets unconditionally, which would break older pages. Its application-specific handler does not decode LTFS MAM attributes. Bash/WSL is not introduced as a runtime dependency.

`philpem/nfc-ltocm` provides RF memory acquisition rather than the full metadata decoder. `speed47/lto-info` reads normalized MAM through a tape drive, rather than decoding a raw NFC CM image. Neither is a direct replacement for the missing physical-page mapping.

The standalone libsquiz SDK retains both upstream MIT notices in `libsquiz/licenses/`; install its `libsquiz-sdk` component to include these notices with the library and public headers.

The CLI installs notices for its header-only CLI11 (BSD-3-Clause) and spdlog (MIT) dependencies from `third_party/licenses/`; Fedora builds use the system development packages rather than vendoring those libraries.

Boost.Multiprecision supplies lossless decimal rendering of variable-width MAM change references. It is a private libsquiz build dependency from vcpkg on Windows and the system Boost development package on Linux; installed SDK consumers still require only nlohmann/json.
