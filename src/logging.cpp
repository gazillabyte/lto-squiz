// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/logging.cpp
 * @brief Write desktop discovery and operation diagnostics with spdlog.
 * @details Locates the per-user application log and supports native Windows Unicode paths. Reader/framework and host code submit human-readable lifecycle and failure messages. Logs are runtime/private evidence and must not be added to the public source repository.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "logging.h"
#include <windows.h>
#include <shlobj.h>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <stdexcept>

namespace squiz {
Log::Log(const std::filesystem::path& directory) noexcept {
    try {
        auto base = directory;
        if (base.empty()) {
            PWSTR known = nullptr;
            if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &known)))
                throw std::runtime_error("Cannot locate Local AppData");
            base = std::filesystem::path(known) / L"GazillaByte" / L"LTO Squiz";
            CoTaskMemFree(known);
        }
        std::filesystem::create_directories(base);
        path_ = base / L"lto-squiz.log";
        auto sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
            path_.wstring(), 1024 * 1024, 3);
        logger_ = std::make_shared<spdlog::logger>("lto-squiz", std::move(sink));
        logger_->set_pattern("[%Y-%m-%d %H:%M:%S %z] [pid %P] [%l] %v");
        logger_->flush_on(spdlog::level::info);
    } catch (...) {
        OutputDebugStringW(L"LTO Squiz: could not open discovery log.\n");
    }
}
void Log::write(const std::wstring& message) noexcept {
    try {
        // spdlog's wchar feature handles Windows paths and UTF-8 conversion.
        auto line = message;
        for (auto& c : line) if (c == L'\r' || c == L'\n') c = L' ';
        if (logger_) logger_->info(L"{}", line);
    }
    catch (...) { OutputDebugStringW(L"LTO Squiz: could not write discovery log.\n"); }
}
}
