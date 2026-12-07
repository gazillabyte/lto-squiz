# Decoder candidates

These pinned upstream shell scripts are retained for reference and are not executed or shipped as runtime dependencies. `CmDecoder` in `src/cm_decode.h`, `src/cm_decode.cpp`, and `src/cm_pages.cpp` contains our native C++ adaptation of the checked layouts. Each upstream directory retains its MIT license and records its repository/commit in `upstream.json`; GazillaByte's copyright does not replace those notices. Packaged builds include `licenses/lto-cm-analyzer.txt`.

| Directory | Project | Evaluation |
| --- | --- | --- |
| `lto-cm-analyzer` | [Kevin-Nakamoto/LTO-CM-Analyzer](https://github.com/Kevin-Nakamoto/LTO-CM-Analyzer) | Raw binary/EML CM decoder, Bash plus command-line utilities. Based on LTO-1; its author documents incorrect modern-generation decoding. |
| `lto-cm-analyzer-errolt` | [errolt/LTO-CM-Analyzer](https://github.com/errolt/LTO-CM-Analyzer) | Adds an updated 96-byte usage layout with a 16-byte drive ID and shifted counters. Potential reference for newer cartridges, not a version-aware native library. |

The original project's [LTO-6 issue](https://github.com/Kevin-Nakamoto/LTO-CM-Analyzer/issues/2) includes raw dumps and drive-reported counter values. Its after-eject download contains only 8,160 bytes while its header specifies a nominal 16 KiB chip; our complete-image decoder rejects that truncated sample. We do not pad it and call it a complete read. The C++ adaptation verifies table/page checks, versions, lengths, and bounds against synthetic golden blocks and our complete 8,160/16,320-byte hardware samples. It selects 64-byte version-0 and 96-byte version-2 usage layouts separately. The fork changes those offsets unconditionally, which would break older pages. Its application-specific handler does not decode LTFS MAM attributes. Bash/WSL is not introduced as a runtime dependency.

`philpem/nfc-ltocm` provides RF memory acquisition rather than the full metadata decoder. `speed47/lto-info` reads normalized MAM through a tape drive, rather than decoding a raw NFC CM image. Neither is a direct replacement for the missing physical-page mapping.
