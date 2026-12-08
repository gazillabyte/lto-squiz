// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#include "discovery.h"
#include "reader_worker.h"
#include "logging.h"
#include "app_resources.h"
#include "app_service.h"
#include "settings_dialog.h"
#include "tray_commands.h"
#include "callback_dispatcher.h"
#include "json_dialog.h"
#include <windows.h>
#include <shellapi.h>
#include <strsafe.h>
#include <string>
#include <future>
#include <vector>
#include <chrono>
#include <atomic>
#include <mutex>

namespace {
constexpr UINT callback = WM_APP + 1;
constexpr UINT discovery_ready = WM_APP + 2;
constexpr UINT exit_command = 1;
constexpr UINT open_log_command = 2;
constexpr UINT settings_command = 3;
constexpr UINT scan_command = 4;
constexpr UINT folder_command = 5;
constexpr UINT close_windows_command = 6;
constexpr UINT about_command = 7;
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
bool scan_forced = false;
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
void start_scan(bool force_read = false) {
    if (scan.valid() || !deliveries.empty() || closing.load()) return;
    scan_forced = force_read;
    const auto reader = selected_reader;
    scan = std::async(std::launch::async, [reader] {
        trace(L"Polling for cartridge presence and chip identity.");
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
void collect_work(HWND window) {
    using namespace std::chrono_literals;
    collect_scan_events();
    if (scan.valid() && scan.wait_for(0ms) == std::future_status::ready) {
        const bool forced = scan_forced;
        scan_forced = false;
        try {
            auto result = scan.get();
            const bool changed = chip_tracker.changed(result,forced);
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
                auto work = std::async(std::launch::async, [target,id,sequence] {
                    const auto memory = squiz::read_raw_memory(target, trace);
                    post_scan_event(id,sequence,squiz::ScanStage::decoding);
                    const auto report = squiz::create_report(target,memory);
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
                            });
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
                    const auto summary=squiz::scan_notification(report,dll.message)+L"\nJSON saved locally.";
                    if (dll.called && !dll.success) trace(L"DLL scan callback failed; saved JSON and HTTP result retained.");
                    std::wstring detail=delivered.message;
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
                trace(L"Same CM chip remains present; no new read event, JSON write, or upload.");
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
            if (was_initial && !changed && !forced) {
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
            if (forced) show_completion(window,L"Manual scan failed. See discovery log.\nExisting JSON retained.",true);
        }
    }
    for (auto it = deliveries.begin(); it != deliveries.end();) {
        if (it->work.wait_for(0ms) != std::future_status::ready) { ++it; continue; }
        try {
            const auto completed = it->work.get();
            delivery_message = completed.delivery.message;
            trace(delivery_message);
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
            chip_tracker.read_failed(it->chip_id);
            delivery_message = L"CM read/JSON creation failed. See discovery log.";
            trace(delivery_message + L" " + squiz::wide(error.what()));
            collect_scan_events();
            squiz::update_json_scan(it->chip_id,{it->sequence,squiz::ScanStage::failed,100,squiz::wide(error.what())+L"\n"+scan_text(IDS_SCAN_RETAINED)});
            show_completion(window,L"Scan failed.\nChip: " + squiz::wide(it->chip_id) + L"\nCM read or JSON save failed. See discovery log.",true);
        }
        it = deliveries.erase(it);
    }
    if (manual_scan_pending && !scan.valid() && deliveries.empty() && !closing.load()) {
        manual_scan_pending = false;
        trace(L"Starting forced manual scan; unchanged chip identity will not suppress this read.");
        start_scan(true);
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
    case squiz::json_windows_changed_message:
        squiz::collect_closed_json_windows();
        return 0;
    case squiz::close_all_windows_message:
        squiz::close_all_json_windows();
        trace(L"Closed all JSON windows.");
        return 0;
    case squiz::check_now_message:
        request_manual_scan();
        return 0;
    case discovery_ready:
        // Let the shell and the window's message pump settle after icon registration.
        if (!SetTimer(window, notification_timer, 1000, nullptr)) show_result();
        return 0;
    case WM_TIMER:
        if (wparam == poll_timer) { if (!manual_scan_pending) start_scan(); return 0; }
        if (wparam == completion_timer) { collect_work(window); return 0; }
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
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, reader_message.empty() ? L"Discovering readers..." : reader_message.c_str());
            if (!cm_message.empty()) AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, cm_message.c_str());
            if (!delivery_message.empty()) AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, delivery_message.c_str());
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, settings_command, L"Connection settings...");
            HMENU intervals = CreatePopupMenu();
            for (auto seconds : {5,10,20,30}) {
                const auto label = std::to_wstring(seconds) + L" seconds";
                AppendMenuW(intervals, MF_STRING, poll_command_base + seconds, label.c_str());
            }
            CheckMenuRadioItem(intervals, poll_command_base+5, poll_command_base+30, poll_command_base+poll_seconds, MF_BYCOMMAND);
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(intervals), L"Poll interval");
            AppendMenuW(menu, MF_STRING | (manual_scan_pending ? MF_GRAYED : 0), scan_command,
                manual_scan_pending ? L"Check now (queued)" : L"Check now");
            AppendMenuW(menu, MF_STRING, folder_command, L"Open JSON folder");
            AppendMenuW(menu, MF_STRING, open_log_command, L"Open discovery log");
            AppendMenuW(menu, MF_STRING | (squiz::json_window_count() ? 0 : MF_GRAYED), close_windows_command, L"Close all windows");
            HMENU help = CreatePopupMenu();
            AppendMenuW(help, MF_STRING, about_command, L"About...");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(help), L"Help");
            AppendMenuW(menu, MF_STRING, exit_command, L"Exit LTO Squiz");
            SetForegroundWindow(window);
            const auto selected = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                point.x, point.y, 0, window, nullptr);
            DestroyMenu(menu);
            PostMessageW(window, WM_NULL, 0, 0);
            if (selected == exit_command) DestroyWindow(window);
            if (selected == open_log_command) open_discovery_log(window);
            if (selected == about_command) squiz::show_about_dialog(window, app_instance);
            if (selected == settings_command) squiz::show_connection_settings(window, app_instance);
            if (selected == scan_command) request_manual_scan();
            if (selected == close_windows_command) { squiz::close_all_json_windows(); trace(L"Closed all JSON windows."); }
            if (selected == folder_command) {
                const auto directory = squiz::data_directory();
                std::filesystem::create_directories(directory);
                ShellExecuteW(window, L"open", directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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
    if (wcscmp(arguments, L"--settings") == 0) { squiz::show_connection_settings(nullptr, instance); return 0; }
    // One running tray process per interactive session.
    HANDLE singleton = CreateMutexW(nullptr, FALSE, L"Local\\GazillaByte.LTOSquiz.Tray.v1");
    if (!singleton) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(singleton); return 0; }
    squiz::Log log;
    app_log = &log;
    log_path = log.path().wstring();
    log.write(L"LTO Squiz 1.0.1 launch; starting discovery.");
    try { poll_seconds = squiz::load_settings(false).poll_seconds; }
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
    log.write(L"Polling interval: " + std::to_wstring(poll_seconds) + L" seconds.");
    squiz::CallbackDispatcher callbacks(squiz::executable_directory()/L"lto-squiz-callback.dll",&closing,trace);
    scan_callbacks=&callbacks;
    SetTimer(window, poll_timer, poll_seconds*1000, nullptr);
    SetTimer(window, completion_timer, 100, nullptr);
    start_scan();
    MSG event{};
    BOOL status;
    while ((status = GetMessageW(&event, nullptr, 0, 0)) > 0) {
        if (squiz::translate_json_window_message(&event)) continue;
        TranslateMessage(&event);
        DispatchMessageW(&event);
    }
    closing = true;
    trace(L"Waiting for cancelled reader work and pending delivery cleanup.");
    if (scan.valid()) { try { scan.get(); } catch (...) {} }
    for (auto& pending : deliveries) { try { pending.work.get(); } catch (...) {} }
    selected_reader = {};
    callbacks.close();
    scan_callbacks=nullptr;
    squiz::close_all_json_windows();
    CloseHandle(singleton);
    log.write(L"LTO Squiz exit.");
    return status == -1 ? 1 : 0;
}
