# LTO Squiz callback DLL template

Copyright (c) 2026 GazillaByte. Licensed under the repository's MIT license.

Build the `lto-squiz-callback` project in `LTO-Squiz.slnf` (Visual Studio 2022), or run `cmake --build --preset release --target lto-squiz-callback`. The output is `build/vcpkg/Release/lto-squiz-callback.dll`. Keep that DLL beside `lto-squiz.exe`, outside `reader-dll`.

The template deliberately returns `RESULT_DUMMY` from `initialize()`. LTO Squiz unloads it immediately and **does not call either `on_cm_scanned()` or `shutdown()`**. Windows may still call `DllMain` during load/unload. To implement a real integration, add setup in `initialize()`, return `RESULT_OK`, handle JSON in `on_cm_scanned()`, and release resources in `shutdown()`.

The public ABI v2 is [include/lto_squiz_callback.h](../../include/lto_squiz_callback.h); exact exported names are in [callback.def](callback.def). Do substantial work in those explicit functions, not in `DllMain`. Do not throw exceptions across the ABI. Build for the same architecture as the host (currently x64).

Calls are serialized on one worker thread in a separate process. `on_cm_scanned` receives a borrowed Windows `IStream*`, positioned at the start of the exact UTF-8 JSON saved locally and supplied to HTTP. The sample shows reading chunks through EOF. Do not release or retain the stream; copy the JSON if it must outlive the call. The DLL receives no upload credentials.

Optionally write a NUL-terminated UTF-8 string into the caller's `message_utf8` buffer, respecting `message_capacity` (currently 4096 bytes including the NUL). Empty means no extra popup text. A valid nonempty reply is shown in the completion balloon whether the scan callback returns `RESULT_OK` or `RESULT_ERROR`. Long replies are shortened to fit the balloon; no DLL-allocated string crosses the ABI. `get_callback_api_version()` returns 2; active older DLLs must be rebuilt.

Only successful initialization activates callbacks. A failed/DUMMY initializer must clean up its own temporary resources, since `shutdown()` will not follow. Normal app exit calls `shutdown()` once for an active DLL and unloads it. A process crash, timeout, or forced termination cannot guarantee shutdown notifications. See [callback contract](../../callback.md) for deadlines, failure behavior, and the JSON viewer fallback.
