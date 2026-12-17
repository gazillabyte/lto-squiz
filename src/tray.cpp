// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/tray.cpp
 * @brief Run the Windows tray scan, progress, delivery and consent workflow.
 * @details Coordinates asynchronous readers, tabbed results, callbacks and scan notifications. The CM update menu defaults off and persists to the registry; new records prompt on the UI thread, then libsquiz plans a checked update and the DLL verifies raw programming. Uncertain writes disable further automatic CM updates, while normal read-only polling remains independent.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "discovery.h"
#include "reader_worker.h"
#include "logging.h"
#include "app_resources.h"
#include "menu_icons.h"
#include "app_service.h"
#include "settings_dialog.h"
#include "tray_commands.h"
#include "callback_dispatcher.h"
#include "json_dialog.h"
#include "report_files.h"
#include <squiz/squiz.hpp>
#include <windows.h>
#include <shellapi.h>
#include <appmodel.h>
#include <strsafe.h>
#include <string>
#include <future>
#include <vector>
#include <chrono>
#include <atomic>
#include <mutex>
#include <memory>
#include <fstream>
#include <algorithm>

namespace {
constexpr UINT callback = WM_APP + 1;
constexpr UINT discovery_ready = WM_APP + 2;
constexpr UINT exit_command = 1;
constexpr UINT open_log_command = 2;
constexpr UINT settings_command = 3;
constexpr UINT scan_command = 4;
constexpr UINT reports_command = 5;
constexpr UINT close_windows_command = 6;
constexpr UINT about_command = 7;
constexpr UINT inventory_command=9,refresh_inventory_command=10;
constexpr UINT cm_updates_command = 8;
constexpr UINT cm_update_warning_message = WM_APP + 16;
constexpr UINT cm_registration_message = WM_APP + 12;
constexpr UINT cm_update_verified_message = WM_APP + 13;
constexpr UINT start_reader_session_message = WM_APP + 14;
constexpr UINT open_reports_message = WM_APP + 15;
std::vector<std::filesystem::path> pending_report_paths;
bool reader_session_started=false;
bool file_viewer_mode=false;
std::unique_ptr<squiz::CallbackDispatcher> owned_callbacks;
std::atomic_bool cm_updates_enabled{false};
struct RegistrationPrompt {std::string barcode;std::optional<std::string> result;};
constexpr UINT poll_command_base = 100;
constexpr UINT_PTR notification_timer = 1;
constexpr UINT_PTR notification_watchdog = 2;
constexpr UINT_PTR poll_timer = 3;
constexpr UINT_PTR completion_timer = 4;
NOTIFYICONDATAW icon{};
std::wstring message;
std::wstring reader_message;
std::wstring cm_message;
std::wstring log_path;
UINT taskbar_created{};
bool notified = false;
bool balloon_shown = false;
bool pending_balloon_opens_log = false;
bool active_balloon_opens_log = false;
bool version_four = false;
squiz::Log* app_log{};
HINSTANCE app_instance{};
int poll_seconds = 5;
squiz::Discovery selected_reader;
squiz::ChipTracker chip_tracker;
std::future<squiz::Discovery> scan;
enum class ScanRequest { poll, refresh, rediscover };
ScanRequest active_request=ScanRequest::poll;
bool discovery_pending=false;
bool manual_scan_pending = false;
struct ScanCompletion { squiz::Delivery delivery; std::wstring summary; bool callback_failed{}; std::wstring detail; };
squiz::CallbackDispatcher* scan_callbacks{};
struct PendingDelivery { std::string chip_id; uint64_t sequence; std::future<ScanCompletion> work; };
std::vector<PendingDelivery> deliveries;
std::atomic_bool closing{false};
std::wstring delivery_message;
struct ScanUiEvent { std::string chip_id; squiz::ScanProgress progress; std::string json; };
std::mutex scan_events_mutex;
std::vector<ScanUiEvent> scan_events;
uint64_t scan_sequence{};
bool initial_scan = true;

std::wstring scan_text(UINT id) {
    const wchar_t* text{};
    const int length=LoadStringW(app_instance,id,reinterpret_cast<LPWSTR>(&text),0);
    return length>0?std::wstring(text,length):std::wstring{};
}
void post_scan_event(const std::string& id,uint64_t sequence,squiz::ScanStage stage,int percent=-1,std::wstring detail={},std::string json={}) {
    if (closing.load()) return;
    std::lock_guard<std::mutex> lock(scan_events_mutex);
    scan_events.push_back({id,{sequence,stage,percent,std::move(detail)},std::move(json)});
}
void collect_scan_events() {
    std::vector<ScanUiEvent> events;
    { std::lock_guard<std::mutex> lock(scan_events_mutex); events.swap(scan_events); }
    for (const auto& event:events) {
        if (!event.json.empty()) squiz::set_json_scan_report(event.chip_id,event.progress.sequence,event.json);
        squiz::update_json_scan(event.chip_id,event.progress);
    }
}

void trace(const std::wstring& line) { if (app_log) app_log->write(line); }
// Session-only inventory. A connection change invalidates any outstanding result.
using TapeList=std::vector<squiz::UnassignedTape>;
std::future<TapeList> inventory_job;
TapeList inventory;
bool inventory_configured=false,inventory_failed=false,inventory_pending=false;
std::atomic_bool cancel_inventory{false};
void request_inventory(){
    inventory.clear();
    inventory_failed=false;
    inventory_pending=true;
    cancel_inventory=true;
}
void collect_inventory(){
    using namespace std::chrono_literals;
    if(inventory_job.valid()){
        if(inventory_job.wait_for(0ms)!=std::future_status::ready)return;
        try{
            auto result=inventory_job.get();
            if(!inventory_pending){
                inventory=std::move(result);
                trace(L"Unassigned tapes: "+std::to_wstring(inventory.size()));
            }
        }catch(const std::exception& e){
            if(!inventory_pending){
                inventory_failed=true;
                trace(L"Unassigned tape lookup failed: "+squiz::wide(e.what()));
            }
        }
    }
    if(!inventory_pending || closing.load())return;
    inventory_pending=false;
    cancel_inventory=false;
    try{
        inventory_configured=!squiz::load_settings(false).inventory_url.empty();
        if(!inventory_configured)return;
        inventory_job=std::async(std::launch::async,[]{
            auto settings=squiz::load_settings();
            struct Clear {squiz::Settings& settings; squiz::InventoryRequest request;
                ~Clear(){
                    SecureZeroMemory(settings.password.data(),settings.password.size()*sizeof(wchar_t));
                    SecureZeroMemory(request.password.data(),request.password.size());
                }
            } guard{settings,{}};
            auto& request=guard.request;
            request.url=squiz::utf8(settings.inventory_url);
            squiz::validate_inventory_url(request.url,squiz::utf8(settings.endpoint));
            request.user=squiz::utf8(settings.user_id);
            request.password=squiz::utf8(settings.password);
            return squiz::fetch_unassigned(request,[]{return closing.load() || cancel_inventory.load();},
                [](long status){trace(L"Unassigned tapes HTTP status "+std::to_wstring(status));});
        });
    }catch(const std::exception& e){
        inventory_failed=true;
        trace(L"Cannot start unassigned tape lookup: "+squiz::wide(e.what()));
    }
}
void set_cm_updates(HWND window,bool enabled) {
    try{squiz::save_cm_updates_enabled(enabled);cm_updates_enabled.store(enabled);
        trace(enabled?L"User explicitly enabled Squiz CM updates.":L"User disabled Squiz CM updates.");}
    catch(const std::exception& e){MessageBoxW(window,squiz::wide(e.what()).c_str(),scan_text(IDS_CM_UPDATED_TITLE).c_str(),MB_OK|MB_ICONERROR);}
}
bool open_saved_reports(HWND owner,const std::vector<std::filesystem::path>& paths,bool activate=true){
    bool opened=false;
    for(const auto& path:paths)try{
        const auto report=squiz::load_saved_report(path);
        const auto filename=report.path.filename().u8string();
        if(!squiz::show_json_window(owner,app_instance,filename,report.json))throw std::runtime_error("Cannot display this report");
        if(activate)squiz::activate_json_window(filename);
        opened=true;
        trace(L"Opened saved Squiz report: "+report.path.wstring());
    }catch(const std::exception& e){MessageBoxW(owner,squiz::wide(e.what()).c_str(),scan_text(IDS_REPORT_CAPTION).c_str(),MB_OK|MB_ICONERROR);}
    return opened;
}
void show_result();
void open_discovery_log(HWND window) {
    if (log_path.empty()) return;
    const auto opened=reinterpret_cast<INT_PTR>(ShellExecuteW(window,L"open",log_path.c_str(),nullptr,nullptr,SW_SHOWNORMAL));
    trace(opened>32 ? L"Opened discovery log." : L"Could not open discovery log; ShellExecute error "+std::to_wstring(opened));
}
void show_completion(HWND window, const std::wstring& text, bool failed = false) {
    KillTimer(window, notification_timer);
    message = text+(failed ? L"\nClick to open the log." : L"");
    pending_balloon_opens_log = failed;
    notified = false;
    balloon_shown = false;
    show_result();
}
void start_scan(ScanRequest request=ScanRequest::poll) {
    if (scan.valid() || !deliveries.empty() || closing.load()) return;
    active_request=request;
    // Release the previous worker off the UI thread before probing the same device again.
    auto reader=request==ScanRequest::rediscover?std::move(selected_reader):selected_reader;
    scan = std::async(std::launch::async, [reader=std::move(reader),request]() mutable {
        if(request==ScanRequest::rediscover){
            trace(L"Searching for scanners again using all reader DLLs.");
            reader={};
        }else trace(L"Polling for cartridge presence and chip identity.");
        if (reader.reader_worker)
            return squiz::poll_reader(reader, trace);
        const auto directory = squiz::reader_directory(squiz::executable_directory());
        trace(L"Detector directory: " + directory.wstring());
        squiz::ReaderWorkerOptions options; options.closing=&closing;
        return squiz::discover_isolated(directory, trace, options);
    });
}
void request_manual_scan() {
    if (closing.load()) return;
    manual_scan_pending = true;
    delivery_message = L"Manual scan queued; the current tape JSON will be refreshed.";
    trace(delivery_message);
}
void start_reader_session(HWND window,bool discover=true){
    if(reader_session_started)return;
    file_viewer_mode=false;
    owned_callbacks=std::make_unique<squiz::CallbackDispatcher>(squiz::executable_directory()/L"lto-squiz-callback.dll",&closing,trace);
    scan_callbacks=owned_callbacks.get();reader_session_started=true;
    SetTimer(window,poll_timer,poll_seconds*1000,nullptr);
    request_inventory();
    if(discover)start_scan();
}
void request_discovery(HWND window) {
    if(closing.load() || discovery_pending || active_request==ScanRequest::rediscover)return;
    start_reader_session(window,false);
    discovery_pending=true;
    delivery_message.clear();
    trace(L"Scanner search queued.");
}
void collect_work(HWND window) {
    using namespace std::chrono_literals;
    collect_scan_events();
    if (scan.valid() && scan.wait_for(0ms) == std::future_status::ready) {
        const bool forced=active_request==ScanRequest::refresh;
        const bool rediscover=active_request==ScanRequest::rediscover;
        active_request=ScanRequest::poll;
        try {
            auto result = scan.get();
            const bool changed = chip_tracker.changed(result,forced);
            const bool connected=selected_reader.reader.empty() && !result.reader.empty();
            const bool was_initial = initial_scan;
            initial_scan = false;
            selected_reader = std::move(result);
            reader_message = squiz::notification(selected_reader);
            cm_message = squiz::cm_notification(selected_reader);
            message = reader_message + (cm_message.empty() ? L"" : L"\n" + cm_message);
            if (changed) {
                const auto target = selected_reader;
                const auto& serial = target.cm_info->serial;
                wchar_t chip[9]{};
                swprintf_s(chip,L"%02X%02X%02X%02X",unsigned(serial[0]),unsigned(serial[1]),unsigned(serial[2]),unsigned(serial[3]));
                const auto id = squiz::utf8(chip);
                trace((forced ? L"Manual refresh of CM chip " : L"New CM chip ") + std::wstring(chip) + L"; reading raw memory into the executable.");
                delivery_message = L"Reading CM " + std::wstring(chip) + L"...";
                const auto sequence=++scan_sequence;
                if (!squiz::begin_json_scan(window,app_instance,id,sequence)) trace(L"Could not open scan progress window.");
                auto work = std::async(std::launch::async, [target,id,sequence,window] {
                    const auto memory = squiz::read_raw_memory(target, trace);
                    post_scan_event(id,sequence,squiz::ScanStage::decoding);
                    std::wstring cm_update_status;
                    bool confirm_update=false;
                    auto prepared=squiz::prepare_desktop_scan(target,memory,cm_updates_enabled.load() && !closing.load(),
                        [&](const squiz::Report& report,bool& started) -> std::vector<uint8_t> {
                            const auto existing=squiz::raw_squiz_payload(memory);
                            const bool empty=existing.empty() || std::all_of(existing.begin(),existing.end(),[](uint8_t b){return b==0;});
                            squiz::ApplicationUpdate update;
                            auto body=nlohmann::ordered_json::parse(report.json);
                            if(empty){
                                RegistrationPrompt prompt;
                                if(body.contains("barcode"))prompt.barcode=body["barcode"].value("value",std::string{});
                                if(prompt.barcode.size()>10)prompt.barcode.clear();
                                SendMessageW(window,cm_registration_message,0,reinterpret_cast<LPARAM>(&prompt));
                                if(prompt.result)update.barcode=*prompt.result;
                                else cm_update_status=L"CM update skipped.";
                            }
                            if((!empty || update.barcode) && cm_updates_enabled.load() && !closing.load()){
                                update.requested=true;update.last_scan=squiz::application_uuid(report.event_id);
                                const auto now=std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                                if(now<=0)throw std::runtime_error("A valid UTC time is required for CM updates");
                                update.last_scan_timestamp=static_cast<uint64_t>(now);
                                auto plan=squiz::plan_raw_application_update(memory,update);
                                // Preserve the before-image locally before the first programming command.
                                const auto backup=squiz::data_directory()/L"cm-backups"/squiz::wide(report.event_id);
                                std::filesystem::create_directories(backup);
                                std::ofstream out(backup/L"before.bin",std::ios::binary|std::ios::trunc);
                                out.write(reinterpret_cast<const char*>(memory.data()),static_cast<std::streamsize>(memory.size()));out.close();
                                if(!out)throw std::runtime_error("Cannot save the CM pre-write backup");
                                if(!cm_updates_enabled.load() || closing.load())return {};
                                started=true;
                                squiz::write_raw_memory(target,plan.before,plan.after,plan.blocks,true,trace);
                                confirm_update=empty;
                                return std::move(plan.after);
                            }
                            return {};
                        });
                    const auto& report=prepared.report;
                    if(!prepared.update_error.empty()){
                        if(prepared.write_uncertain){
                            // Do not retry programming after an uncertain write.
                            cm_updates_enabled.store(false);
                            try{squiz::save_cm_updates_enabled(false);}catch(...){trace(L"Could not persist disabled CM updates.");}
                        }
                        const UINT warning=prepared.write_uncertain?IDS_CM_UPDATE_UNCERTAIN:IDS_CM_UPDATE_SKIPPED;
                        cm_update_status=scan_text(warning);
                        trace(cm_update_status+L" "+squiz::wide(prepared.update_error));
                        if(!closing.load())PostMessageW(window,cm_update_warning_message,warning,0);
                    }else if(confirm_update && !closing.load()){
                        cm_update_status=L"Squiz CM update verified.";
                        PostMessageW(window,cm_update_verified_message,0,0);
                    }
                    squiz::Settings settings;
                    bool settings_failed = false;
                    try { settings = squiz::load_settings(); } catch (...) { settings_failed = true; }
                    bool saved = false;
                    squiz::Delivery delivered;
                    post_scan_event(id,sequence,squiz::ScanStage::saving);
                    try {
                        delivered = squiz::deliver_report(report, settings, squiz::data_directory(), &closing,[&](const squiz::HttpRequest& request,const std::atomic_bool* cancelled) {
                            post_scan_event(id,sequence,squiz::ScanStage::uploading,0);
                            int last_percent=-1;
                            return squiz::send_report_with_progress(request,cancelled,[&](uint64_t sent,uint64_t total) {
                                const int percent=static_cast<int>(std::min<uint64_t>(sent,total)*100/total);
                                if (percent==last_percent) return;
                                last_percent=percent;
                                post_scan_event(id,sequence,percent==100?squiz::ScanStage::waiting_for_server:squiz::ScanStage::uploading,percent==100?-1:percent);
                            },trace);
                        },[&] {
                            saved = true;
                            post_scan_event(id,sequence,squiz::ScanStage::saving,-1,{},report.json);
                        });
                    } catch (...) {
                        SecureZeroMemory(settings.password.data(), settings.password.size()*sizeof(wchar_t));
                        if (!saved) throw;
                        delivered = {false,false,L"JSON saved locally; upload failed. Check connection settings."};
                    }
                    SecureZeroMemory(settings.password.data(), settings.password.size()*sizeof(wchar_t));
                    if (settings_failed) { delivered.success = false; delivered.message = scan_text(IDS_SCAN_UPLOAD_SKIPPED); }
                    // HTTP failure does not suppress the independent DLL hook.
                    // A missing/DUMMY DLL does not count as a scan callback.
                    squiz::CallbackResult dll;
                    if (scan_callbacks) {
                        post_scan_event(id,sequence,squiz::ScanStage::callback,-1,delivered.message);
                        if (scan_callbacks->state()==squiz::CallbackState::active) dll=scan_callbacks->notify(report.json);
                    }
                    auto completion_message=delivered.server_message;
                    if(!dll.message.empty()){if(!completion_message.empty())completion_message+='\n';completion_message+=dll.message;}
                    const auto summary=squiz::scan_notification(report,completion_message)+L"\nJSON saved locally."+(cm_update_status.empty()?L"":L"\n"+cm_update_status);
                    if (dll.called && !dll.success) trace(L"DLL scan callback failed; saved JSON and HTTP result retained.");
                    std::wstring detail=delivered.message;
                    if(!prepared.update_error.empty())detail+=L"\n"+cm_update_status;
                    if (dll.called) {
                        const auto reply=scan_text(dll.success?IDS_SCAN_CALLBACK_OK:IDS_SCAN_CALLBACK_FAILED)+(dll.message.empty()?L"":L" "+squiz::wide(dll.message));
                        auto label=scan_text(IDS_SCAN_CALLBACK_STATUS);
                        const auto placeholder=label.find(L"%s");
                        if (placeholder!=std::wstring::npos) label.replace(placeholder,2,reply);
                        detail+=L"\n"+label;
                    }
                    return ScanCompletion{std::move(delivered),summary,dll.called && !dll.success,std::move(detail)};
                });
                deliveries.push_back({id,sequence,std::move(work)});
            } else if (selected_reader.cm_status == squiz::CmStatus::detected && selected_reader.cm_info) {
                trace(L"Same CMID as the last scan; skipping read, save, upload and notification.");
            }
            if (forced && !changed) {
                if (selected_reader.cm_status == squiz::CmStatus::not_detected)
                    delivery_message = L"Manual scan complete: no CM chip detected. Existing JSON retained.";
                else if (selected_reader.cm_status == squiz::CmStatus::detected)
                    delivery_message = L"Manual scan failed: the reader DLL did not return a usable CM identity. Existing JSON retained.";
                else delivery_message = L"Manual scan failed.\n" + (cm_message.empty() ? reader_message : cm_message) + L"\nExisting JSON retained.";
                trace(delivery_message);
                show_completion(window,delivery_message,selected_reader.cm_status!=squiz::CmStatus::not_detected);
            }
            // A detected chip gets a completion balloon after its full read,
            // rather than announcing success during the identity probe.
            if (rediscover) {
                trace(message);
                show_completion(window,message,selected_reader.reader.empty() || selected_reader.cm_status==squiz::CmStatus::error);
            } else if ((was_initial || connected) && !changed && !forced) {
                notified = false;
                balloon_shown = false;
                pending_balloon_opens_log = selected_reader.cm_status==squiz::CmStatus::error;
                if (pending_balloon_opens_log) message += L"\nClick to open the log.";
                trace(message);
                PostMessageW(window, discovery_ready, 0, 0);
            }
        } catch (const std::exception& error) {
            trace(L"Cartridge scan/report failed: " + squiz::wide(error.what()));
            selected_reader.cm_status = squiz::CmStatus::error;
            cm_message = L"CM detection failed. See discovery log.";
            if (rediscover) show_completion(window,cm_message,true);
            if (forced) show_completion(window,L"Manual scan failed. See discovery log.\nExisting JSON retained.",true);
        }
    }
    for (auto it = deliveries.begin(); it != deliveries.end();) {
        if (it->work.wait_for(0ms) != std::future_status::ready) { ++it; continue; }
        try {
            const auto completed = it->work.get();
            delivery_message = completed.delivery.message;
            trace(delivery_message.substr(0,delivery_message.find(L'\n')));
            if (!closing.load()) {
                // Drain saved-report events before the terminal state; a window
                // explicitly closed during processing must never be recreated.
                collect_scan_events();
                const bool failed=!completed.delivery.success || completed.callback_failed;
                squiz::update_json_scan(it->chip_id,{it->sequence,failed?squiz::ScanStage::complete_with_errors:squiz::ScanStage::complete,100,completed.detail});
                show_completion(window,completed.summary+(failed?L"\n"+scan_text(IDS_SCAN_DELIVERY_ERROR):L""),failed);
            }
        }
        catch (const std::exception& error) {
            delivery_message = L"CM read/JSON creation failed. See discovery log.";
            trace(delivery_message + L" " + squiz::wide(error.what()));
            collect_scan_events();
            squiz::update_json_scan(it->chip_id,{it->sequence,squiz::ScanStage::failed,100,squiz::wide(error.what())+L"\n"+scan_text(IDS_SCAN_RETAINED)});
            show_completion(window,L"Scan failed.\nChip: " + squiz::wide(it->chip_id) + L"\nCM read or JSON save failed. See discovery log.",true);
        }
        it = deliveries.erase(it);
    }
    if(discovery_pending && !scan.valid() && deliveries.empty() && !closing.load()){
        discovery_pending=false;
        start_scan(ScanRequest::rediscover);
    }else if (manual_scan_pending && !scan.valid() && deliveries.empty() && !closing.load()) {
        manual_scan_pending = false;
        trace(L"Starting forced manual scan; unchanged chip identity will not suppress this read.");
        start_scan(ScanRequest::refresh);
    }
}

const wchar_t* notification_state_name(QUERY_USER_NOTIFICATION_STATE state) {
    switch (state) {
    case QUNS_NOT_PRESENT: return L"user not present";
    case QUNS_BUSY: return L"busy";
    case QUNS_RUNNING_D3D_FULL_SCREEN: return L"full-screen Direct3D application";
    case QUNS_PRESENTATION_MODE: return L"presentation mode";
    case QUNS_ACCEPTS_NOTIFICATIONS: return L"accepts notifications";
    case QUNS_QUIET_TIME: return L"quiet time";
    case QUNS_APP: return L"Windows app active";
    default: return L"unknown";
    }
}

bool add_icon() {
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    if (!Shell_NotifyIconW(NIM_ADD, &icon)) { trace(L"Shell_NotifyIcon(NIM_ADD) failed."); return false; }
    trace(L"Shell_NotifyIcon(NIM_ADD) succeeded.");
    icon.uVersion = NOTIFYICON_VERSION_4;
    version_four = Shell_NotifyIconW(NIM_SETVERSION, &icon) != FALSE;
    trace(version_four ? L"Notification icon version 4 enabled." : L"NIM_SETVERSION failed; using legacy callbacks.");
    return true;
}
void show_result() {
    if (notified || message.empty()) return;
    QUERY_USER_NOTIFICATION_STATE state{};
    const auto queried = SHQueryUserNotificationState(&state);
    trace(SUCCEEDED(queried) ? std::wstring(L"Windows notification state: ") + notification_state_name(state) + L"."
        : L"SHQueryUserNotificationState failed: " + std::to_wstring(queried));
    icon.uFlags = NIF_INFO;
    StringCchCopyW(icon.szInfoTitle, ARRAYSIZE(icon.szInfoTitle), L"LTO Squiz");
    // Windows limits a balloon body to 255 characters.
    StringCchCopyNW(icon.szInfo, ARRAYSIZE(icon.szInfo), message.c_str(), ARRAYSIZE(icon.szInfo) - 1);
    icon.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
    if (Shell_NotifyIconW(NIM_MODIFY, &icon)) {
        notified = true;
        active_balloon_opens_log = pending_balloon_opens_log;
        trace(L"Shell_NotifyIcon(NIM_MODIFY, NIF_INFO) accepted notification balloon: " + message);
        SetTimer(icon.hWnd, notification_watchdog, 10000, nullptr);
    } else trace(L"Shell_NotifyIcon(NIM_MODIFY, NIF_INFO) failed; discovery balloon was not submitted.");
}
LRESULT CALLBACK window_proc(HWND window, UINT event, WPARAM wparam, LPARAM lparam) {
    if (event == taskbar_created) { add_icon(); return 0; }
    switch (event) {
    case open_reports_message:{
        std::vector<std::filesystem::path> paths;paths.swap(pending_report_paths);
        open_saved_reports(window,paths);
        if(file_viewer_mode && !squiz::json_window_count() && pending_report_paths.empty())DestroyWindow(window);
        return 0;
    }
    case start_reader_session_message:
        try{start_reader_session(window);return TRUE;}
        catch(const std::exception& e){trace(squiz::wide(e.what()));return FALSE;}
    case WM_COPYDATA:{
        const auto* packet=reinterpret_cast<const COPYDATASTRUCT*>(lparam);
        if(!packet || packet->dwData!=squiz::report_copydata_tag)return FALSE;
        try{auto paths=squiz::decode_report_paths(packet->lpData,packet->cbData);
            if(pending_report_paths.size()+paths.size()>128)return FALSE;
            pending_report_paths.insert(pending_report_paths.end(),paths.begin(),paths.end());
            if(!PostMessageW(window,open_reports_message,0,0)){pending_report_paths.clear();return FALSE;}
            return TRUE;}
        catch(const std::exception& e){trace(L"Rejected file-open request: "+squiz::wide(e.what()));return FALSE;}
    }
    case squiz::query_cm_updates_message:
        return cm_updates_enabled.load()?1:0;
    case cm_update_warning_message:
        if(!closing.load())MessageBoxW(window,scan_text(static_cast<UINT>(wparam)).c_str(),scan_text(IDS_CM_UPDATED_TITLE).c_str(),MB_OK|MB_ICONWARNING);
        return 0;
    case cm_update_verified_message:
        if(!closing.load())MessageBoxW(window,scan_text(IDS_CM_UPDATED_MESSAGE).c_str(),scan_text(IDS_CM_UPDATED_TITLE).c_str(),MB_OK|MB_ICONINFORMATION);
        return 0;
    case squiz::set_cm_updates_message:
        set_cm_updates(window,wparam==1);
        return cm_updates_enabled.load()?1:0;
    case cm_registration_message: {
        auto* prompt=reinterpret_cast<RegistrationPrompt*>(lparam);
        if(prompt && cm_updates_enabled.load() && !closing.load())prompt->result=squiz::show_cm_registration(window,app_instance,prompt->barcode);
        return 0;
    }
    case squiz::json_windows_changed_message:
        squiz::collect_closed_json_windows();
        if(file_viewer_mode && !squiz::json_window_count() && pending_report_paths.empty())DestroyWindow(window);
        return 0;
    case squiz::close_all_windows_message:
        squiz::close_all_json_windows();
        trace(L"Closed all JSON windows.");
        return 0;
    case squiz::find_scanner_message:
        request_discovery(window);
        return 0;
    case squiz::check_now_message:
        start_reader_session(window,false);
        request_manual_scan();
        return 0;
    case discovery_ready:
        // Let the shell and the window's message pump settle after icon registration.
        if (!SetTimer(window, notification_timer, 1000, nullptr)) show_result();
        return 0;
    case WM_TIMER:
        if (wparam == poll_timer) { if (!manual_scan_pending && !discovery_pending) start_scan(); return 0; }
        if (wparam == completion_timer) { collect_inventory(); collect_work(window); return 0; }
        KillTimer(window, wparam);
        if (wparam == notification_timer) show_result();
        if (wparam == notification_watchdog && !balloon_shown)
            trace(L"No NIN_BALLOONSHOW received within 10 seconds; Windows may have suppressed or queued the balloon.");
        return 0;
    case callback:
        switch (version_four ? LOWORD(lparam) : static_cast<UINT>(lparam)) {
        case NIN_BALLOONSHOW:
            balloon_shown = true;
            trace(L"NIN_BALLOONSHOW: Windows reports discovery balloon displayed.");
            return 0;
        case NIN_BALLOONHIDE:
            trace(L"NIN_BALLOONHIDE: Windows hid the discovery balloon.");
            return 0;
        case NIN_BALLOONTIMEOUT:
            trace(L"NIN_BALLOONTIMEOUT: discovery balloon timed out or was dismissed.");
            return 0;
        case NIN_BALLOONUSERCLICK:
            trace(L"NIN_BALLOONUSERCLICK: discovery balloon clicked.");
            if (active_balloon_opens_log) {
                active_balloon_opens_log = false;
                open_discovery_log(window);
            }
            return 0;
        }
        if (LOWORD(lparam) == WM_CONTEXTMENU || LOWORD(lparam) == NIN_SELECT || LOWORD(lparam) == NIN_KEYSELECT || (!version_four && lparam == WM_RBUTTONUP)) {
            POINT point{};
            GetCursorPos(&point);
            using squiz::MenuGlyph;
            squiz::MenuIcons icons;
            icons.initialize(window);
            HMENU menu = CreatePopupMenu();
            icons.append(menu, MF_STRING | MF_DISABLED, 0, reader_message.empty() ? L"Discovering readers..." : reader_message.c_str(),MenuGlyph::scanner);
            if (!cm_message.empty()) icons.append(menu, MF_STRING | MF_DISABLED, 0, cm_message.c_str(),MenuGlyph::chip);
            if (!delivery_message.empty()) icons.append(menu, MF_STRING | MF_DISABLED, 0, delivery_message.substr(0,delivery_message.find(L'\n')).c_str(),MenuGlyph::delivery);
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            const bool finding=discovery_pending || active_request==ScanRequest::rediscover;
            icons.append(menu,MF_STRING|(finding?MF_GRAYED:0),ID_OPTIONS_FIND_SCANNER,
                scan_text(finding?IDS_FINDING_SCANNER:IDS_FIND_SCANNER).c_str(),MenuGlyph::find);
            icons.append(menu,MF_STRING|(manual_scan_pending?MF_GRAYED:0),scan_command,
                scan_text(manual_scan_pending?IDS_TRAY_QUEUED:IDS_TRAY_CHECK).c_str(),MenuGlyph::scan);

            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            if(inventory_configured){
                const bool busy=inventory_job.valid() || inventory_pending;
                HMENU tapes=CreatePopupMenu();
                auto title=scan_text(IDS_INVENTORY_TITLE);
                if(!busy && !inventory_failed)title+=L" ("+std::to_wstring(inventory.size())+L")";
                const auto view=scan_text(busy?IDS_INVENTORY_LOADING:inventory_failed?IDS_INVENTORY_ERROR:IDS_INVENTORY_VIEW);
                icons.append(tapes,MF_STRING|(inventory.empty()?MF_GRAYED:0),inventory_command,view.c_str(),MenuGlyph::list);
                icons.append(tapes,MF_STRING|(busy?MF_GRAYED:0),refresh_inventory_command,scan_text(IDS_INVENTORY_REFRESH).c_str(),MenuGlyph::refresh);
                if(!icons.append(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(tapes),title.c_str(),MenuGlyph::inventory))DestroyMenu(tapes);
            }
            icons.append(menu,MF_STRING,reports_command,scan_text(IDS_TRAY_REPORTS).c_str(),MenuGlyph::reports);
            icons.append(menu,MF_STRING|(squiz::json_window_count()?0:MF_GRAYED),close_windows_command,scan_text(IDS_TRAY_CLOSE).c_str(),MenuGlyph::close_windows);

            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            HMENU options=CreatePopupMenu();
            icons.append(options,MF_STRING,settings_command,scan_text(IDS_TRAY_SETTINGS).c_str(),MenuGlyph::connection);
            HMENU intervals=CreatePopupMenu();
            for(auto seconds:{5,10,20,30}){
                const auto label=std::to_wstring(seconds)+L" "+scan_text(IDS_TRAY_SECONDS);
                icons.append(intervals,MF_STRING,poll_command_base+seconds,label.c_str(),MenuGlyph::interval);
            }
            CheckMenuRadioItem(intervals,poll_command_base+5,poll_command_base+30,poll_command_base+poll_seconds,MF_BYCOMMAND);
            icons.append(options,MF_POPUP,reinterpret_cast<UINT_PTR>(intervals),scan_text(IDS_TRAY_INTERVAL).c_str(),MenuGlyph::interval);
            AppendMenuW(options,MF_SEPARATOR,0,nullptr);
            const bool offer_enable=!cm_updates_enabled.load();
            icons.append(options,MF_STRING,cm_updates_command,scan_text(offer_enable?IDS_CM_ENABLE:IDS_CM_DISABLE).c_str(),MenuGlyph::update);
            icons.append(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(options),scan_text(IDS_OPTIONS_MENU).c_str(),MenuGlyph::options);
            icons.append(menu,MF_STRING,open_log_command,scan_text(IDS_TRAY_LOG).c_str(),MenuGlyph::log);
            HMENU help=CreatePopupMenu();
            icons.append(help,MF_STRING,about_command,scan_text(IDS_TRAY_ABOUT).c_str(),MenuGlyph::about);
            icons.append(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(help),scan_text(IDS_TRAY_HELP).c_str(),MenuGlyph::help);
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            icons.append(menu,MF_STRING,exit_command,scan_text(IDS_TRAY_EXIT).c_str(),MenuGlyph::exit_app);
            SetForegroundWindow(window);
            const auto selected = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                point.x, point.y, 0, window, nullptr);
            DestroyMenu(menu);
            PostMessageW(window, WM_NULL, 0, 0);
            if (selected == exit_command) DestroyWindow(window);
            if (selected == open_log_command) open_discovery_log(window);
            if (selected == about_command) squiz::show_about_dialog(window, app_instance);
            if(selected==settings_command && squiz::show_connection_settings(window,app_instance) && reader_session_started)
                request_inventory();
            if(selected==refresh_inventory_command)request_inventory();
            if(selected==inventory_command && !inventory.empty()){
                const auto snapshot=inventory;
                squiz::show_inventory(window,app_instance,snapshot);
            }
            if(selected==cm_updates_command)set_cm_updates(window,offer_enable);
            if (selected == ID_OPTIONS_FIND_SCANNER) request_discovery(window);
            if (selected == scan_command) { start_reader_session(window,false);request_manual_scan(); }
            if (selected == close_windows_command) { squiz::close_all_json_windows(); trace(L"Closed all JSON windows."); }
            if (selected == reports_command) {
                try {
                    squiz::show_saved_reports(window,app_instance,squiz::data_directory(),[window](const auto& paths){
                        open_saved_reports(window,paths,false);
                    });
                } catch(const std::exception& e) {
                    trace(squiz::wide(e.what()));
                    MessageBoxW(window,scan_text(IDS_REPORT_ERROR).c_str(),scan_text(IDS_REPORT_CAPTION).c_str(),MB_OK|MB_ICONERROR);
                }
            }
            for (auto seconds : {5,10,20,30}) if (selected == static_cast<int>(poll_command_base)+seconds) {
                try {
                    squiz::save_poll_interval(seconds);
                    poll_seconds = seconds;
                    SetTimer(window, poll_timer, seconds*1000, nullptr);
                    trace(L"Polling interval set to " + std::to_wstring(seconds) + L" seconds.");
                } catch (const std::exception& error) {
                    MessageBoxW(window, squiz::wide(error.what()).c_str(), L"Poll interval", MB_OK | MB_ICONERROR);
                }
            }
        }
        return 0;
    case WM_DESTROY:
        closing = true;
        trace(L"Shutdown requested; cancelling reader worker operations.");
        squiz::close_all_json_windows();
        KillTimer(window, poll_timer);
        KillTimer(window, completion_timer);
        Shell_NotifyIconW(NIM_DELETE, &icon);
        PostQuitMessage(0);
        return 0;
    default: return DefWindowProcW(window, event, wparam, lparam);
    }
}
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR arguments, int) {
    app_instance = instance;
    if(wcscmp(arguments,L"--register-file-handler")==0){
        try{squiz::register_squiz_handler(squiz::executable_directory()/L"lto-squiz.exe");return 0;}
        catch(const std::exception& e){MessageBoxW(nullptr,squiz::wide(e.what()).c_str(),L"LTO Squiz - File association",MB_OK|MB_ICONERROR);return 1;}
    }
    if (wcscmp(arguments, L"--settings") == 0) { squiz::show_connection_settings(nullptr, instance); return 0; }
    std::vector<std::filesystem::path> paths;
    int argc{};auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv)return 1;
    for(int i=1;i<argc;++i)paths.emplace_back(argv[i]);LocalFree(argv);
    if(paths.size()>32){MessageBoxW(nullptr,L"Open up to 32 reports at a time.",L"LTO Squiz",MB_OK|MB_ICONERROR);return 1;}
    // One running tray process per interactive session.
    HANDLE singleton = CreateMutexW(nullptr, FALSE, L"Local\\GazillaByte.LTOSquiz.Tray.v1");
    if (!singleton) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        try{
            const auto text=paths.empty()?std::string{}:squiz::encode_report_paths(paths);
            HWND existing{};for(int attempt=0;attempt<40 && !existing;++attempt){existing=FindWindowW(L"GazillaByte.LTOSquiz.Tray",nullptr);if(!existing)Sleep(50);}
            if(!existing)throw std::runtime_error("The running LTO Squiz instance is not ready");
            DWORD process{};GetWindowThreadProcessId(existing,&process);AllowSetForegroundWindow(process);
            if(paths.empty()){DWORD_PTR accepted{};SendMessageTimeoutW(existing,start_reader_session_message,0,0,SMTO_ABORTIFHUNG,10000,&accepted);CloseHandle(singleton);return accepted?0:1;}
            COPYDATASTRUCT packet{squiz::report_copydata_tag,static_cast<DWORD>(text.size()),const_cast<char*>(text.data())};DWORD_PTR accepted{};
            if(!SendMessageTimeoutW(existing,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&packet),SMTO_ABORTIFHUNG,10000,&accepted) || !accepted)
                throw std::runtime_error("Could not open the report in the running LTO Squiz instance");
            CloseHandle(singleton);return 0;
        }catch(const std::exception& e){MessageBoxW(nullptr,squiz::wide(e.what()).c_str(),scan_text(IDS_REPORT_CAPTION).c_str(),MB_OK|MB_ICONERROR);CloseHandle(singleton);return 1;}
    }
    file_viewer_mode=!paths.empty();
    squiz::Log log;
    app_log = &log;
    log_path = log.path().wstring();
    log.write(paths.empty()?L"LTO Squiz 1.0.6 launch; starting discovery.":L"LTO Squiz 1.0.6 launch; opening saved reports without scanning or delivery.");
    try{
        UINT32 length{};
        if(GetCurrentPackageFullName(&length,nullptr)==APPMODEL_ERROR_NO_PACKAGE)
            squiz::register_squiz_handler(squiz::executable_directory()/L"lto-squiz.exe");
    }catch(const std::exception& e){log.write(L"File association registration failed: "+squiz::wide(e.what()));}
    cm_updates_enabled.store(squiz::load_cm_updates_enabled());
    try { poll_seconds = squiz::load_poll_interval(squiz::data_directory()); }
    catch (...) { log.write(L"Settings could not be loaded; using a 5-second polling interval."); }
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW cls{};
    cls.lpfnWndProc = window_proc;
    cls.hInstance = instance;
    cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_LTO_SQUIZ));
    cls.lpszClassName = L"GazillaByte.LTOSquiz.Tray";
    if (!RegisterClassW(&cls)) { CloseHandle(singleton); return 1; }
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"LTO Squiz", WS_POPUP,
        0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!window) { CloseHandle(singleton); return 1; }
    icon.cbSize = sizeof(icon);
    icon.hWnd = window;
    icon.uID = 1;
    icon.uCallbackMessage = callback;
    icon.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_LTO_SQUIZ),
        IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    icon.hBalloonIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_LTO_SQUIZ),
        IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    if (!icon.hIcon || !icon.hBalloonIcon) {
        log.write(L"Failed to load the embedded LTO Squiz icon.");
        DestroyWindow(window);
        CloseHandle(singleton);
        return 1;
    }
    StringCchCopyW(icon.szTip, ARRAYSIZE(icon.szTip), L"LTO Squiz");
    if (!add_icon()) { log.write(L"Failed to add notification-area icon."); DestroyWindow(window); CloseHandle(singleton); return 1; }
    log.write(paths.empty()?L"Polling interval: "+std::to_wstring(poll_seconds)+L" seconds.":L"Saved report viewer: reader polling and delivery are disabled.");
    SetTimer(window,completion_timer,100,nullptr);
    if(paths.empty())start_reader_session(window);
    else if(!open_saved_reports(window,paths))DestroyWindow(window);
    MSG event{};
    BOOL status;
    while ((status = GetMessageW(&event, nullptr, 0, 0)) > 0) {
        if (squiz::translate_json_window_message(&event)) continue;
        TranslateMessage(&event);
        DispatchMessageW(&event);
    }
    closing = true;
    trace(L"Waiting for cancelled reader work and pending delivery cleanup.");
    if(inventory_job.valid())inventory_job.wait();
    if (scan.valid()) { try { scan.get(); } catch (...) {} }
    for (auto& pending : deliveries) { try { pending.work.get(); } catch (...) {} }
    selected_reader = {};
    if(owned_callbacks){owned_callbacks->close();owned_callbacks.reset();}
    scan_callbacks=nullptr;
    squiz::close_all_json_windows();
    CloseHandle(singleton);
    log.write(L"LTO Squiz exit.");
    return status == -1 ? 1 : 0;
}
