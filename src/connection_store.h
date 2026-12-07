// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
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
