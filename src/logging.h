// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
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
