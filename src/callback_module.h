// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/callback_module.h
 * @brief Own the callback DLL lifecycle inside its worker process.
 * @details Loads a callback using its documented C ABI, validates exports and marshals caller-owned JSON/message buffers. Initialization controls whether scan/shutdown callbacks are permitted; exceptions and failed callbacks become structured results instead of crossing a DLL boundary.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "lto_squiz_callback.h"
#include <windows.h>
#include <filesystem>
#include <string>
namespace squiz {
struct CallbackScanResult { int32_t result; std::string message; };
// Used only inside the isolated worker, never inside the tray process.
class CallbackModule final {
    HMODULE module_{};
    lto_squiz_callback_scan_fn scan_{};
    lto_squiz_callback_shutdown_fn shutdown_{};
    bool active_{};
public:
    ~CallbackModule();
    int32_t load(const std::filesystem::path&);
    CallbackScanResult scan(const std::string&);
    void close();
};
}
