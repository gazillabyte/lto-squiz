// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/logging.h
 * @brief Write desktop discovery and operation diagnostics with spdlog.
 * @details Locates the per-user application log and supports native Windows Unicode paths. Reader/framework and host code submit human-readable lifecycle and failure messages. Logs are runtime/private evidence and must not be added to the public source repository.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <filesystem>
#include <memory>
#include <string>
namespace spdlog { class logger; }
namespace squiz {
class Log {
    std::shared_ptr<spdlog::logger> logger_;
    std::filesystem::path path_;
public:
    // Empty directory chooses the current user's Local AppData directory.
    explicit Log(const std::filesystem::path& directory = {}) noexcept;
    void write(const std::wstring& message) noexcept;
    const std::filesystem::path& path() const { return path_; }
};
}
