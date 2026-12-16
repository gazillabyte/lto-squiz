// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/app_service.h
 * @brief Coordinate capture metadata, saved reports and desktop delivery.
 * @details Creates validated reports from raw memory, manages local persistence and separates scan success from HTTP delivery. CM write consent is a current-user registry DWORD that defaults off; upload credentials remain in Credential Manager. Chip tracking suppresses unchanged-tape polling without suppressing explicit manual refreshes.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "discovery.h"
#include <atomic>
#include <functional>
#include <string>
namespace squiz {
struct Settings {
    std::wstring endpoint;
    std::wstring user_id;
    std::wstring password;
    int poll_seconds{5};
    std::wstring inventory_url;
};
bool valid_poll_interval(int value);
std::filesystem::path data_directory();
Settings load_settings(bool include_password = true);
void save_connection(const Settings& settings);
inline constexpr wchar_t preferences_key[]=L"Software\\GazillaByte\\LTO Squiz";
/// Import a legacy pollSeconds setting only when no valid registry value exists.
int load_poll_interval(const std::filesystem::path& directory,const wchar_t* key=preferences_key);
void save_poll_interval(int seconds,const wchar_t* key=preferences_key);
/** @brief Read explicit desktop CM-write consent from the current-user registry.
 * @param key Registry subkey; tests supply an isolated key instead of user state.
 * @return True only for a readable DWORD exactly equal to one; defaults false.
 */
bool load_cm_updates_enabled(const wchar_t* key=L"Software\\GazillaByte\\LTO Squiz");
/** @brief Persist only the desktop CM-write preference as a registry DWORD.
 * @param enabled Explicit UI selection; false disables future updates.
 * @param key Current-user subkey, replaceable for isolated persistence tests.
 * @throws std::runtime_error If opening/writing the preference fails.
 */
void save_cm_updates_enabled(bool enabled,const wchar_t* key=L"Software\\GazillaByte\\LTO Squiz");
void validate_endpoint(const std::wstring& endpoint);
std::string utf8(const std::wstring& value);
std::wstring wide(const std::string& value);
struct Report {
    std::string chip_id;
    std::string event_id;
    std::string filename;
    std::string json;
};
Report create_report(const Discovery& result, const std::vector<uint8_t>& raw_memory);
/** @brief Run an optional CM update without losing a successfully decoded scan.
 * The callback marks programming started immediately before device I/O and returns
 * verified memory, or an empty buffer for cancellation. Read failures stay fatal.
 */
struct DesktopScan {
    Report report;
    std::string update_error;
    bool write_uncertain{};
};
using DesktopUpdate = std::function<std::vector<uint8_t>(const Report&, bool& programming_started)>;
DesktopScan prepare_desktop_scan(const Discovery&, const std::vector<uint8_t>&, bool enabled, const DesktopUpdate&);
std::wstring scan_notification(const Report& report,const std::string& callback_message = {});
struct HttpRequest { Settings settings; Report report; };
struct HttpResponse { long status{}; std::wstring error,receipt; bool accepted{true}; };
using HttpTransport = std::function<HttpResponse(const HttpRequest&, const std::atomic_bool*)>;
HttpResponse send_report(const HttpRequest& request, const std::atomic_bool* cancelled);
using UploadProgress = std::function<void(uint64_t transferred,uint64_t total)>;
HttpResponse send_report_with_progress(const HttpRequest&,const std::atomic_bool*,const UploadProgress&,const DiagnosticSink& log={});
struct Delivery { bool success{}; bool sent{}; std::wstring message; std::string server_message; };
Delivery deliver_report(const Report& report, const Settings& settings, const std::filesystem::path& directory,
    const std::atomic_bool* cancelled = nullptr, const HttpTransport& transport = send_report,
    const std::function<void()>& on_saved = {});
class ChipTracker {
    std::string present_; // Last attempted CMID; RF absence/failure does not clear it.
public:
    bool changed(const Discovery& result, bool force_read = false);
};
}
