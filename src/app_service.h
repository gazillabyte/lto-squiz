// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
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
};
bool valid_poll_interval(int value);
std::filesystem::path data_directory();
Settings load_settings(bool include_password = true);
void save_connection(const Settings& settings);
void save_poll_interval(int seconds);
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
std::wstring scan_notification(const Report& report,const std::string& callback_message = {});
struct HttpRequest { Settings settings; Report report; };
struct HttpResponse { long status{}; std::wstring error; };
using HttpTransport = std::function<HttpResponse(const HttpRequest&, const std::atomic_bool*)>;
HttpResponse send_report(const HttpRequest& request, const std::atomic_bool* cancelled);
using UploadProgress = std::function<void(uint64_t transferred,uint64_t total)>;
HttpResponse send_report_with_progress(const HttpRequest&,const std::atomic_bool*,const UploadProgress&);
struct Delivery { bool success{}; bool sent{}; std::wstring message; };
Delivery deliver_report(const Report& report, const Settings& settings, const std::filesystem::path& directory,
    const std::atomic_bool* cancelled = nullptr, const HttpTransport& transport = send_report,
    const std::function<void()>& on_saved = {});
class ChipTracker {
    std::string present_;
public:
    bool changed(const Discovery& result, bool force_read = false);
    void read_failed(const std::string& chip_id);
};
}
