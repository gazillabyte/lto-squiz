// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/connection_store.cpp
 * @brief Migrate and persist upload connection records in Windows Credential Manager.
 * @details Stores endpoint, user ID and password together in a versioned credential blob and scrubs temporary secret buffers. Legacy settings are migrated through injectable credential access so tests can avoid the real vault. Polling preferences and CM-write consent do not share this secret-storage record.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "connection_store.h"
#include <windows.h>
#include <wincred.h>
#include <iomanip>
#include <sstream>
#include <stdexcept>
namespace squiz {
namespace {
std::wstring legacy_target(const Config& config) {
    auto identity = config.value("endpoint",std::string{});
    if (identity.empty()) return {};
    identity.push_back('\0');
    identity += config.value("userId",std::string{});
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setfill('0');
    for (unsigned char value : identity) out << std::setw(2) << unsigned(value);
    return L"GazillaByte.LTOSquiz.Upload/" + wide(out.str());
}
void scrub_config(Config& config) {
    config.erase("endpoint"); config.erase("userId"); config.erase("password");
}
void store(const Settings& settings, const CredentialAccess& vault) {
    if (settings.endpoint.empty() && settings.inventory_url.empty()) { vault.erase(connection_target); return; }
    auto value = Config{{"version",1},{"endpoint",utf8(settings.endpoint)},
        {"inventoryUrl",utf8(settings.inventory_url)},{"userId",utf8(settings.user_id)},{"password",utf8(settings.password)}}.dump();
    CredentialBytes bytes(value.begin(),value.end());
    SecureZeroMemory(value.data(),value.size());
    if (bytes.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) {
        SecureZeroMemory(bytes.data(),bytes.size());
        throw std::runtime_error("The combined connection settings exceed the Windows credential size limit");
    }
    try { vault.write(connection_target,bytes); }
    catch (...) { SecureZeroMemory(bytes.data(),bytes.size()); throw; }
    SecureZeroMemory(bytes.data(),bytes.size());
}
}
Settings load_connection_record(Config& config, const CredentialAccess& vault, const SaveConfig& save, bool include_password) {
    Settings settings;
    settings.poll_seconds = config.value("pollSeconds",5);
    if (!valid_poll_interval(settings.poll_seconds)) settings.poll_seconds = 5;
    const auto old_target = legacy_target(config);
    auto bytes = vault.read(connection_target);
    if (bytes) {
        Config record;
        try { record = Config::parse(bytes->begin(),bytes->end()); }
        catch (...) { SecureZeroMemory(bytes->data(),bytes->size()); throw std::runtime_error("Invalid Windows connection credential"); }
        SecureZeroMemory(bytes->data(),bytes->size());
        if (record.value("version",0) != 1) throw std::runtime_error("Unsupported Windows connection credential version");
        settings.endpoint = wide(record.at("endpoint").get<std::string>());
        settings.inventory_url = wide(record.value("inventoryUrl",std::string{}));
        settings.user_id = wide(record.at("userId").get<std::string>());
        if (include_password) settings.password = wide(record.at("password").get<std::string>());
    } else if (!old_target.empty()) {
        settings.endpoint = wide(config.value("endpoint",std::string{}));
        settings.user_id = wide(config.value("userId",std::string{}));
        auto legacy = vault.read(old_target);
        if (legacy) {
            if (legacy->size()%sizeof(wchar_t)) throw std::runtime_error("Invalid legacy Windows credential");
            settings.password.resize(legacy->size()/sizeof(wchar_t));
            memcpy(settings.password.data(),legacy->data(),legacy->size());
            SecureZeroMemory(legacy->data(),legacy->size());
        }
        // Write the complete protected record before removing plaintext or the
        // old password. A failed migration leaves the old record recoverable.
        store(settings,vault);
        if (!include_password) { SecureZeroMemory(settings.password.data(),settings.password.size()*sizeof(wchar_t)); settings.password.clear(); }
    }
    if (config.contains("endpoint") || config.contains("userId") || config.contains("password")) {
        scrub_config(config);
        save(config);
        if (!old_target.empty()) vault.erase(old_target);
    }
    return settings;
}
void save_connection_record(const Settings& settings, Config& config, const CredentialAccess& vault, const SaveConfig& save) {
    const auto old_target = legacy_target(config);
    store(settings,vault);
    scrub_config(config);
    config["pollSeconds"] = valid_poll_interval(settings.poll_seconds) ? settings.poll_seconds : 5;
    save(config);
    if (!old_target.empty()) vault.erase(old_target);
}
}
