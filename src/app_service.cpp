// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/app_service.cpp
 * @brief Coordinate capture metadata, saved reports and desktop delivery.
 * @details Creates validated reports from raw memory, manages local persistence and separates scan success from HTTP delivery. CM write consent is a current-user registry DWORD that defaults off; upload credentials remain in Credential Manager. Chip tracking suppresses unchanged-tape polling without suppressing explicit manual refreshes.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "app_service.h"
#include "json_upload.h"
#include <squiz/report.hpp>
#include "connection_store.h"
#include <windows.h>
#include <shlobj.h>
#include <wincred.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <chrono>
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
Json read_config(const std::filesystem::path& directory=data_directory()) {
    const auto path = directory / L"settings.json";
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
bool load_cm_updates_enabled(const wchar_t* key) {
    DWORD value{},size=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,key,L"CMUpdatesEnabled",RRF_RT_REG_DWORD,nullptr,&value,&size)==ERROR_SUCCESS && value==1;
}
static void save_preference(const wchar_t* key,const wchar_t* name,DWORD value) {
    HKEY handle{};
    if(RegCreateKeyExW(HKEY_CURRENT_USER,key,0,nullptr,0,KEY_SET_VALUE,nullptr,&handle,nullptr)!=ERROR_SUCCESS)
        throw std::runtime_error("Cannot open desktop registry settings");
    const auto status=RegSetValueExW(handle,name,0,REG_DWORD,reinterpret_cast<const BYTE*>(&value),sizeof(value));
    RegCloseKey(handle);
    if(status!=ERROR_SUCCESS)throw std::runtime_error("Cannot save desktop registry setting");
}
void save_cm_updates_enabled(bool enabled,const wchar_t* key) {
    save_preference(key,L"CMUpdatesEnabled",enabled?1:0);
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
static void persist_legacy(const std::filesystem::path& directory,const Config& config){
    const auto path=directory/L"settings.json";
    if(config.empty())std::filesystem::remove(path);
    else atomic_write(path,config.dump(2)+"\n");
}
void save_poll_interval(int seconds,const wchar_t* key){
    if(!valid_poll_interval(seconds))throw std::runtime_error("Unsupported poll interval");
    std::lock_guard<std::mutex> lock(settings_io);
    save_preference(key,L"PollSeconds",seconds);
}
int load_poll_interval(const std::filesystem::path& directory,const wchar_t* key){
    std::lock_guard<std::mutex> lock(settings_io);
    DWORD value{},size=sizeof(value);
    const auto status=RegGetValueW(HKEY_CURRENT_USER,key,L"PollSeconds",RRF_RT_REG_DWORD,nullptr,&value,&size);
    const bool saved=status==ERROR_SUCCESS && valid_poll_interval(static_cast<int>(value));
    int seconds=saved?static_cast<int>(value):5;
    try{
        auto config=read_config(directory);
        auto old=config.find("pollSeconds");
        if(old==config.end())return seconds;
        if(!saved){
            for(int allowed:{5,10,20,30})if(*old==allowed)seconds=allowed;
            if(status!=ERROR_SUCCESS && status!=ERROR_FILE_NOT_FOUND)return seconds;
            save_preference(key,L"PollSeconds",seconds);
        }
        config.erase(old);
        persist_legacy(directory,config);
    }catch(const std::exception&){ /* Keep the working interval and retry migration on next startup. */ }
    return seconds;
}
Settings load_settings(bool include_password) {
    const int seconds=load_poll_interval(data_directory());
    std::lock_guard<std::mutex> lock(settings_io);
    auto config = read_config();
    auto settings=load_connection_record(config,credential_access(),[](const Config& value) {
        persist_legacy(data_directory(),value);
    },include_password);
    settings.poll_seconds=seconds;
    return settings;
}
void save_connection(const Settings& settings) {
    std::lock_guard<std::mutex> lock(settings_io);
    validate_endpoint(settings.endpoint);
    validate_endpoint(settings.inventory_url);
    validate_inventory_url(utf8(settings.inventory_url),utf8(settings.endpoint));
    if ((!settings.endpoint.empty() || !settings.inventory_url.empty()) && (settings.user_id.empty() || settings.password.empty() || settings.user_id.find(L':') != std::wstring::npos))
        throw std::runtime_error("Enter a user ID (without a colon) and password for the endpoint");
    if (settings.password.size() * sizeof(wchar_t) > CRED_MAX_CREDENTIAL_BLOB_SIZE || settings.user_id.size() > CRED_MAX_USERNAME_LENGTH)
        throw std::runtime_error("The user ID or password is too long");
    auto config = read_config();
    save_connection_record(settings,config,credential_access(),[](const Config& value) {
        persist_legacy(data_directory(),value);
    });
}
static ReportMetadata desktop_metadata(const Discovery& reader, TruthValue updated) {
    ReportMetadata metadata;
    metadata.scanner=utf8(reader.reader);
    metadata.schema_version="1.0";
    metadata.software_version=LTO_SQUIZ_VERSION;
    metadata.transport=ScanTransport::Rfid;
    metadata.read_status=ReadStatus::Complete;
    metadata.cm_updated=updated;
    metadata.leader_loaded=TruthValue::Inapplicable;
    return metadata;
}
Report create_report(const Discovery& result, const std::vector<uint8_t>& memory) {
    if (result.cm_status != CmStatus::detected || !result.cm_info) throw std::runtime_error("Structured CM identity is unavailable");
    Report report;
    report.chip_id = chip_id(result);
    report.filename = report.chip_id + report_file_extension;
    const auto fields=CmDecoder{}.decode(memory);
    if(fields.at("tape").at("cm").at("chipid")!=report.chip_id || fields.at("tape").at("cm").at("type")!=result.cm_info->type)
        throw std::runtime_error("Raw CM header does not match detected chip identity");
    const auto metadata=desktop_metadata(result,TruthValue::False);
    const auto document=CmDecoder{}.parse_json(CmDecoder{}.create_json(CmRead{memory,{}},metadata));
    report.event_id=document.at("metadata").at("eventid").get<std::string>();
    report.json=document.dump(2)+"\n";
    return report;
}
DesktopScan prepare_desktop_scan(const Discovery& reader, const std::vector<uint8_t>& memory,
                                 bool enabled, const DesktopUpdate& update) {
    DesktopScan scan{create_report(reader,memory),{},false};
    if (!enabled) return scan;
    bool started=false;
    const auto refresh=[&](const std::vector<uint8_t>& bytes, TruthValue state) {
        const auto metadata=desktop_metadata(reader,state);
        scan.report.json=CmDecoder{}.create_json(CmRead{bytes,scan.report.json},metadata);
    };
    try {
        const auto verified=update(scan.report,started);
        if (!verified.empty()) refresh(verified,TruthValue::True);
    } catch (const std::exception& e) {
        scan.update_error=*e.what()?e.what():"CM update failed";
    } catch (...) {
        scan.update_error="Unexpected CM update error";
    }
    if (!scan.update_error.empty() && started) {
        scan.write_uncertain=true;
        // Never publish planned bytes or claim that a failed verification ruled out a write.
        try { refresh(memory,TruthValue::Unknown); }
        catch (...) { scan.update_error+=" (could not refresh status; original report retained)"; }
    }
    return scan;
}
std::wstring scan_notification(const Report& report,const std::string& callback_message) {
    const auto body = Json::parse(report.json);
    const auto& tape = body.at("tape");
    std::wstring message = L"Scan successful.\nChip: " + wide(report.chip_id);
    if (tape.contains("ltogeneration") && tape["ltogeneration"].is_number_integer())
        message += L" | LTO-" + std::to_wstring(tape["ltogeneration"].get<int>());
    if (tape.value("app",nlohmann::ordered_json::object()).value("ltfs",nlohmann::ordered_json::object()).value("isltfs",false) &&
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
    // A missed RF poll or temporary removal does not mean this is a new tape.
    // Keep the last scanned identity until another identity or an explicit retry.
    if (result.cm_status == CmStatus::not_detected || result.reader.empty()) return false;
    if (result.cm_status != CmStatus::detected || !result.cm_info) return false;
    auto id = chip_id(result);
    if (present_ == id && !force_read) return false;
    present_ = std::move(id);
    return true;
}
HttpResponse send_report(const HttpRequest& request, const std::atomic_bool* cancelled) {
    return send_report_with_progress(request,cancelled,{});
}
HttpResponse send_report_with_progress(const HttpRequest& request, const std::atomic_bool* cancelled,const UploadProgress& progress,const DiagnosticSink& log) {
    validate_endpoint(request.settings.endpoint);
    JsonUpload upload{utf8(request.settings.endpoint),utf8(request.settings.user_id),utf8(request.settings.password),
        request.report.json,request.report.event_id,request.report.filename,{}};
    struct ClearPassword { std::string& value; ~ClearPassword(){SecureZeroMemory(value.data(),value.size());} } clear{upload.password};
    const auto response=upload_json(upload,[&]{return cancelled && cancelled->load();},progress);
    if(log)log(wide(upload_log_line(response,upload.event_id)));
    return {response.status,wide(response.error),wide(upload_receipt_text(response)),response.accepted};
}
Delivery deliver_report(const Report& report, const Settings& settings, const std::filesystem::path& directory,
    const std::atomic_bool* cancelled, const HttpTransport& transport, const std::function<void()>& on_saved) {
    // A single fixed-format chip ID supplies the filename, never server/user text.
    if (report.chip_id.size() != 8 || report.chip_id.find_first_not_of("0123456789ABCDEF") != std::string::npos || report.filename != report.chip_id + report_file_extension)
        throw std::runtime_error("Invalid chip-ID filename");
    atomic_write(directory/wide(report.filename), report.json);
    if (on_saved) on_saved();
    if (settings.endpoint.empty()) return {true, false, wide(report.filename) + L" saved locally; no endpoint configured, nothing sent."};
    if (cancelled && cancelled->load()) return {false, false, L"Upload cancelled; local JSON retained."};
    validate_endpoint(settings.endpoint);
    if (settings.user_id.empty() || settings.password.empty()) return {false, false, L"Upload credentials are missing; local JSON retained."};
    const auto response = transport({settings, report}, cancelled);
    const auto receipt=response.receipt.empty()?std::wstring{}:L"\n"+response.receipt;
    if (!response.error.empty()) return {false,false,L"Upload failed: HTTP "+std::to_wstring(response.status)+L". "+response.error+L". Local JSON retained."+receipt,utf8(response.receipt)};
    if (response.status<200 || response.status>=300 || !response.accepted)
        return {false,false,L"Upload failed: HTTP "+std::to_wstring(response.status)+(response.accepted?L"":L"; endpoint did not accept the report")+L". Local JSON retained."+receipt,utf8(response.receipt)};
    return {true,true,wide(report.filename)+L" uploaded successfully (HTTP "+std::to_wstring(response.status)+L")."+receipt,utf8(response.receipt)};
}
}
