// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/connection_store.h
 * @brief Migrate and persist upload connection records in Windows Credential Manager.
 * @details Stores endpoint, user ID and password together in a versioned credential blob and scrubs temporary secret buffers. Legacy settings are migrated through injectable credential access so tests can avoid the real vault. Polling preferences and CM-write consent do not share this secret-storage record.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "app_service.h"
#include <nlohmann/json.hpp>
#include <optional>
namespace squiz {
using Config = nlohmann::ordered_json;
using CredentialBytes = std::vector<uint8_t>;
struct CredentialAccess {
    std::function<std::optional<CredentialBytes>(const std::wstring&)> read;
    std::function<void(const std::wstring&, const CredentialBytes&)> write;
    std::function<void(const std::wstring&)> erase;
};
inline constexpr wchar_t connection_target[] = L"GazillaByte.LTOSquiz.Upload.Connection";
using SaveConfig = std::function<void(const Config&)>;
Settings load_connection_record(Config& config, const CredentialAccess& vault, const SaveConfig& save, bool include_password);
void save_connection_record(const Settings& settings, Config& config, const CredentialAccess& vault, const SaveConfig& save);
}
