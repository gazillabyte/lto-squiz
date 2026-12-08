// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#include "app_service.h"
#include "cm_decode.h"
#include "connection_store.h"
#include <windows.h>
#include <shlobj.h>
#include <wincred.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <iomanip>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>

namespace squiz {
namespace {
using Json = nlohmann::ordered_json;
std::mutex settings_io;
void curl_ready() {
    static const int result = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (result != CURLE_OK) throw std::runtime_error("Cannot initialize HTTP library");
}
std::string hex_bytes(const uint8_t* bytes, size_t size) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setfill('0');
    for (size_t i = 0; i < size; ++i) out << std::setw(2) << unsigned(bytes[i]);
    return out.str();
}
const CredentialAccess& credential_access() {
    static const CredentialAccess access{
        [](const std::wstring& target) -> std::optional<CredentialBytes> {
            PCREDENTIALW raw{};
            if (!CredReadW(target.c_str(),CRED_TYPE_GENERIC,0,&raw)) {
                if (GetLastError() == ERROR_NOT_FOUND) return std::nullopt;
                throw std::runtime_error("Windows could not read the connection credential");
            }
            std::unique_ptr<CREDENTIALW,decltype(&CredFree)> credential(raw,CredFree);
            CredentialBytes bytes(raw->CredentialBlob,raw->CredentialBlob+raw->CredentialBlobSize);
            SecureZeroMemory(raw->CredentialBlob,raw->CredentialBlobSize);
            return bytes;
        },
        [](const std::wstring& target, const CredentialBytes& bytes) {
            CREDENTIALW credential{};
            credential.Type = CRED_TYPE_GENERIC;
            credential.TargetName = const_cast<wchar_t*>(target.c_str());
            credential.UserName = const_cast<wchar_t*>(L"LTO Squiz connection");
            credential.CredentialBlobSize = static_cast<DWORD>(bytes.size());
            credential.CredentialBlob = const_cast<LPBYTE>(bytes.data());
            credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
            if (!CredWriteW(&credential,0)) throw std::runtime_error("Windows could not save the connection in Credential Manager");
        },
        [](const std::wstring& target) {
            if (!CredDeleteW(target.c_str(),CRED_TYPE_GENERIC,0) && GetLastError() != ERROR_NOT_FOUND)
                throw std::runtime_error("Windows could not remove the connection credential");
        }
    };
    return access;
}
Json read_config() {
    const auto path = data_directory() / L"settings.json";
    if (!std::filesystem::exists(path)) return Json::object();
    if (std::filesystem::file_size(path) > 65536) throw std::runtime_error("Settings file is too large");
    std::ifstream input(path, std::ios::binary);
    auto value = Json::parse(input);
    if (!value.is_object()) throw std::runtime_error("Invalid settings file");
    return value;
}
void atomic_write(const std::filesystem::path& path, const std::string& body) {
    std::filesystem::create_directories(path.parent_path());
    GUID id{};
    if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Cannot create file identifier");
    wchar_t guid[40]{};
    StringFromGUID2(id, guid, 40);
    auto temporary = path;
    temporary += guid;
    temporary += L".tmp";
    try {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        output.write(body.data(), static_cast<std::streamsize>(body.size()));
        output.close();
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot replace saved JSON file");
    } catch (...) { std::error_code ignored; std::filesystem::remove(temporary, ignored); throw; }
}
std::string chip_id(const Discovery& result) {
    return result.cm_info ? hex_bytes(result.cm_info->serial, 4) : std::string{};
}
}
std::string utf8(const std::wstring& value) {
    if (value.empty()) return {};
    const auto size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (!size) throw std::runtime_error("Invalid Unicode text");
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
    return result;
}
std::wstring wide(const std::string& value) {
    if (value.empty()) return {};
    const auto size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (!size) throw std::runtime_error("Invalid UTF-8 text");
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), size);
    return result;
}
bool valid_poll_interval(int value) { return value == 5 || value == 10 || value == 20 || value == 30; }
std::filesystem::path data_directory() {
    PWSTR raw{};
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw))) throw std::runtime_error("Cannot locate application data");
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(raw, CoTaskMemFree);
    return std::filesystem::path(raw) / L"GazillaByte" / L"LTO Squiz";
}
void validate_endpoint(const std::wstring& endpoint) {
    if (endpoint.empty()) return;
    if (endpoint.size() > 2048 || endpoint.find_first_of(L"\r\n\t ") != std::wstring::npos) throw std::runtime_error("Enter a valid HTTPS endpoint URL");
    curl_ready();
    std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> url(curl_url(), curl_url_cleanup);
    if (!url || curl_url_set(url.get(), CURLUPART_URL, utf8(endpoint).c_str(), 0) != CURLUE_OK)
        throw std::runtime_error("Enter a valid HTTPS endpoint URL");
    for (auto part : {CURLUPART_SCHEME, CURLUPART_HOST, CURLUPART_USER, CURLUPART_PASSWORD, CURLUPART_FRAGMENT}) {
        char* raw{};
        const auto code = curl_url_get(url.get(), part, &raw, 0);
        std::unique_ptr<char, decltype(&curl_free)> value(raw, curl_free);
        if (part == CURLUPART_SCHEME && (code != CURLUE_OK || std::string(raw) != "https"))
            throw std::runtime_error("The endpoint must use HTTPS");
        if (part == CURLUPART_HOST && (code != CURLUE_OK || !*raw)) throw std::runtime_error("The endpoint must have a host name");
        if (part != CURLUPART_SCHEME && part != CURLUPART_HOST && code == CURLUE_OK)
            throw std::runtime_error("Keep credentials in their separate fields and omit URL fragments");
    }
}
Settings load_settings(bool include_password) {
    std::lock_guard<std::mutex> lock(settings_io);
    auto config = read_config();
    return load_connection_record(config,credential_access(),[](const Config& value) {
        atomic_write(data_directory()/L"settings.json",value.dump(2)+"\n");
    },include_password);
}
void save_connection(const Settings& settings) {
    std::lock_guard<std::mutex> lock(settings_io);
    validate_endpoint(settings.endpoint);
    if (!settings.endpoint.empty() && (settings.user_id.empty() || settings.password.empty() || settings.user_id.find(L':') != std::wstring::npos))
        throw std::runtime_error("Enter a user ID (without a colon) and password for the endpoint");
    if (settings.password.size() * sizeof(wchar_t) > CRED_MAX_CREDENTIAL_BLOB_SIZE || settings.user_id.size() > CRED_MAX_USERNAME_LENGTH)
        throw std::runtime_error("The user ID or password is too long");
    auto config = read_config();
    save_connection_record(settings,config,credential_access(),[](const Config& value) {
        atomic_write(data_directory()/L"settings.json",value.dump(2)+"\n");
    });
}
void save_poll_interval(int seconds) {
    if (!valid_poll_interval(seconds)) throw std::runtime_error("Unsupported poll interval");
    load_settings(false); // Migrate any legacy plaintext connection fields first.
    std::lock_guard<std::mutex> lock(settings_io);
    auto config = read_config();
    config["pollSeconds"] = seconds;
    atomic_write(data_directory()/L"settings.json", config.dump(2) + "\n");
}
Report create_report(const Discovery& result, const std::vector<uint8_t>& memory) {
    if (result.cm_status != CmStatus::detected || !result.cm_info) throw std::runtime_error("Structured CM identity is unavailable");
    Report report;
    report.chip_id = chip_id(result);
    report.filename = report.chip_id + ".json";
    GUID id{};
    if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Cannot create read event identifier");
    wchar_t guid[40]{};
    StringFromGUID2(id, guid, 40);
    report.event_id = utf8(std::wstring(guid+1, 36));
    SYSTEMTIME now{};
    GetSystemTime(&now);
    char captured[32]{};
    snprintf(captured, sizeof(captured), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    const CmDecoder decoder;
    report.json=decoder.create_json(memory,{utf8(result.reader),report.event_id,captured,report.chip_id,result.cm_info->type});
    return report;
}
std::wstring scan_notification(const Report& report,const std::string& callback_message) {
    const auto body = Json::parse(report.json);
    const auto& tape = body.at("tape");
    std::wstring message = L"Scan successful.\nChip: " + wide(report.chip_id);
    if (tape.contains("ltogeneration") && tape["ltogeneration"].is_number_integer())
        message += L" | LTO-" + std::to_wstring(tape["ltogeneration"].get<int>());
    if (body.contains("ltfs") && body["ltfs"].value("isltfs",false) &&
        tape.value("ltogeneration",0) >= 5) message += L" | LTFS";
    if (tape.contains("usagecount") && (tape["usagecount"].is_number_unsigned() || tape["usagecount"].is_number_integer()))
        message += L"\nUsage count: " + std::to_wstring(tape["usagecount"].get<uint64_t>());
    else if (tape.contains("usagecount") && tape["usagecount"].is_string())
        message += L"\nUsage count: " + wide(tape["usagecount"].get<std::string>());
    if (!callback_message.empty()) {
        auto reply=wide(callback_message);
        // Reserve room for the local-save footer added by the tray. Windows
        // permits 255 UTF-16 units in a balloon; keep the callback visible.
        const size_t reserve=message.size()+std::wstring(L"\nJSON saved locally.").size()+1;
        const size_t available=reserve<255 ? 255-reserve : 0;
        if (reply.size()>available) {
            reply.resize(available ? available-1 : 0);
            if (!reply.empty() && reply.back()>=0xD800 && reply.back()<=0xDBFF) reply.pop_back();
            if (available) reply+=L'\x2026';
        }
        if (!reply.empty()) message.insert(message.find(L'\n'),L"\n"+reply);
    }
    return message;
}
bool ChipTracker::changed(const Discovery& result, bool force_read) {
    if (result.cm_status == CmStatus::not_detected || result.reader.empty()) { present_.clear(); return false; }
    if (result.cm_status != CmStatus::detected || !result.cm_info) return false;
    auto id = chip_id(result);
    if (present_ == id && !force_read) return false;
    present_ = std::move(id);
    return true;
}
void ChipTracker::read_failed(const std::string& id) { if (present_ == id) present_.clear(); }
HttpResponse send_report(const HttpRequest& request, const std::atomic_bool* cancelled) {
    return send_report_with_progress(request,cancelled,{});
}
HttpResponse send_report_with_progress(const HttpRequest& request, const std::atomic_bool* cancelled,const UploadProgress& progress) {
    validate_endpoint(request.settings.endpoint);
    curl_ready();
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
    if (!curl) return {0, L"Cannot initialize upload"};
    curl_slist* list{};
    for (const auto& value : {std::string("Content-Type: application/json"), std::string("Accept: application/json"),
        "Idempotency-Key: " + request.report.event_id, "X-File-Name: " + request.report.filename}) {
        auto* updated = curl_slist_append(list, value.c_str());
        if (!updated) { curl_slist_free_all(list); return {0, L"Cannot prepare upload headers"}; }
        list = updated;
    }
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(list, curl_slist_free_all);
    auto endpoint = utf8(request.settings.endpoint), user = utf8(request.settings.user_id), password = utf8(request.settings.password);
    const auto option = [&](auto key, auto value) {
        if (curl_easy_setopt(curl.get(), key, value) != CURLE_OK) throw std::runtime_error("Cannot configure HTTP upload");
    };
    option(CURLOPT_URL, endpoint.c_str());
    option(CURLOPT_PROTOCOLS_STR, "https");
    option(CURLOPT_POST, 1L);
    option(CURLOPT_POSTFIELDS, request.report.json.c_str());
    option(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.report.json.size()));
    option(CURLOPT_HTTPHEADER, headers.get());
    option(CURLOPT_HTTPAUTH, static_cast<long>(CURLAUTH_BASIC));
    option(CURLOPT_USERNAME, user.c_str());
    option(CURLOPT_PASSWORD, password.c_str());
    option(CURLOPT_USERAGENT, "LTO-Squiz/1.0.1");
    option(CURLOPT_FOLLOWLOCATION, 0L);
    option(CURLOPT_CONNECTTIMEOUT, 10L);
    option(CURLOPT_TIMEOUT, 30L);
    option(CURLOPT_SSL_VERIFYPEER, 1L);
    option(CURLOPT_SSL_VERIFYHOST, 2L);
    option(CURLOPT_NOSIGNAL, 1L);
    option(CURLOPT_WRITEFUNCTION, +[](char*, size_t size, size_t count, void*) -> size_t { return size*count; });
    option(CURLOPT_NOPROGRESS, 0L);
    struct Transfer { const std::atomic_bool* cancelled; const UploadProgress& progress; } transfer{cancelled,progress};
    option(CURLOPT_XFERINFODATA, &transfer);
    option(CURLOPT_XFERINFOFUNCTION, +[](void* data, curl_off_t, curl_off_t, curl_off_t total, curl_off_t sent) -> int {
        const auto& state=*static_cast<Transfer*>(data);
        if (state.cancelled && state.cancelled->load()) return 1;
        // Never let a C++ exception escape through libcurl's C callback.
        try { if (state.progress && total>0 && sent>=0) state.progress(static_cast<uint64_t>(sent),static_cast<uint64_t>(total)); }
        catch (...) { return 1; }
        return 0;
    });
    const auto code = curl_easy_perform(curl.get());
    SecureZeroMemory(password.data(), password.size());
    if (code != CURLE_OK) return {0, wide(curl_easy_strerror(code))};
    long status{};
    curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &status);
    return {status, {}};
}
Delivery deliver_report(const Report& report, const Settings& settings, const std::filesystem::path& directory,
    const std::atomic_bool* cancelled, const HttpTransport& transport, const std::function<void()>& on_saved) {
    // A single fixed-format chip ID supplies the filename, never server/user text.
    if (report.chip_id.size() != 8 || report.chip_id.find_first_not_of("0123456789ABCDEF") != std::string::npos || report.filename != report.chip_id + ".json")
        throw std::runtime_error("Invalid chip-ID filename");
    atomic_write(directory/wide(report.filename), report.json);
    if (on_saved) on_saved();
    if (settings.endpoint.empty()) return {true, false, wide(report.filename) + L" saved locally; no endpoint configured, nothing sent."};
    if (cancelled && cancelled->load()) return {false, false, L"Upload cancelled; local JSON retained."};
    validate_endpoint(settings.endpoint);
    if (settings.user_id.empty() || settings.password.empty()) return {false, false, L"Upload credentials are missing; local JSON retained."};
    const auto response = transport({settings, report}, cancelled);
    if (!response.error.empty()) return {false, false, L"Upload failed: " + response.error + L". Local JSON retained."};
    if (response.status < 200 || response.status >= 300)
        return {false, false, L"Upload failed: HTTP " + std::to_wstring(response.status) + L". Local JSON retained."};
    return {true, true, wide(report.filename) + L" uploaded successfully (HTTP " + std::to_wstring(response.status) + L")."};
}
}
