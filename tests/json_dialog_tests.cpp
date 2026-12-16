// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/json_dialog_tests.cpp
 * @brief Validate json dialog tests with isolated fixtures.
 * @details Exercises Windows tab/tear-off/progress window lifetime and UI resources against synthetic report models, including fonts, icons and empty-host behavior. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <afxwin.h>
#include <afxpropertygridctrl.h>
#include <afxole.h>
#include <afxtabctrl.h>
#include "json_dialog.h"
#include "app_resources.h"
#include "tray_commands.h"
#include "settings_dialog.h"
#include <fstream>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <set>
namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
struct GridCheck { HWND dialog{}; bool valid=true; unsigned count=0; };
BOOL CALLBACK check_grid(HWND window,LPARAM parameter) {
    if (GetDlgCtrlID(window)!=IDC_JSON_GRID) return TRUE;
    auto& check=*reinterpret_cast<GridCheck*>(parameter); ++check.count;
    const auto font=reinterpret_cast<HFONT>(SendMessageW(window,WM_GETFONT,0,0)); LOGFONTW details{};
    check.valid=check.valid && font==reinterpret_cast<HFONT>(SendMessageW(check.dialog,WM_GETFONT,0,0)) && GetObjectW(font,sizeof(details),&details)>0;
    auto* grid=DYNAMIC_DOWNCAST(CMFCPropertyGridCtrl,CWnd::FromHandlePermanent(window));
    if (grid) for (int i=0;i<grid->GetPropertyCount();++i) if (CString(grid->GetProperty(i)->GetName())==L"Usage")
        for (int j=0;j<grid->GetProperty(i)->GetSubItemsCount();++j) check.valid=check.valid && !grid->GetProperty(i)->GetSubItem(j)->IsExpanded();
    return TRUE;
}
BOOL CALLBACK check_dialog(HWND window,LPARAM parameter) {
    wchar_t name[32]{}; GetClassNameW(window,name,32);
    if (wcscmp(name,L"#32770")!=0) return TRUE;
    auto& total=*reinterpret_cast<GridCheck*>(parameter); GridCheck check; check.dialog=window;
    EnumChildWindows(window,check_grid,reinterpret_cast<LPARAM>(&check)); total.count+=check.count; total.valid=total.valid && check.valid;
    return TRUE;
}
void verify_grids() {
    GridCheck check; EnumThreadWindows(GetCurrentThreadId(),check_dialog,reinterpret_cast<LPARAM>(&check));
    require(check.count>0 && check.valid,"Grid font ownership or default mount collapse failed");
}
void pump() { MSG message; while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
    if (!squiz::translate_json_window_message(&message)) { TranslateMessage(&message); DispatchMessageW(&message); }
} }
BOOL CALLBACK find_progress_dialog(HWND window,LPARAM value) {
    if (IsWindowVisible(GetDlgItem(window,IDC_SCAN_PROGRESS))) *reinterpret_cast<HWND*>(value)=window;
    return TRUE;
}
BOOL CALLBACK find_grid_dialog(HWND window,LPARAM value) {
    if (GetDlgItem(window,IDC_JSON_GRID)) *reinterpret_cast<HWND*>(value)=window;
    return TRUE;
}
HWND progress_dialog() { HWND result{}; EnumThreadWindows(GetCurrentThreadId(),find_progress_dialog,reinterpret_cast<LPARAM>(&result)); return result; }
std::wstring status_text() { wchar_t text[4096]{}; GetDlgItemTextW(progress_dialog(),IDC_SCAN_STATUS,text,4096); return text; }
std::wstring first_value() {
    auto* grid=DYNAMIC_DOWNCAST(CMFCPropertyGridCtrl,CWnd::FromHandlePermanent(GetDlgItem(progress_dialog(),IDC_JSON_GRID)));
    // Tabbed grids are children of the tab strip rather than the dialog.
    if (!grid) {
        auto* tabs=DYNAMIC_DOWNCAST(CMFCTabCtrl,CWnd::FromHandlePermanent(GetDlgItem(progress_dialog(),IDC_SCAN_TABS)));
        if (tabs && tabs->GetActiveTab()>=0) grid=DYNAMIC_DOWNCAST(CMFCPropertyGridCtrl,tabs->GetTabWnd(tabs->GetActiveTab()));
        if (!grid) {
            HWND floating{}; EnumThreadWindows(GetCurrentThreadId(),find_grid_dialog,reinterpret_cast<LPARAM>(&floating));
            if (floating) grid=DYNAMIC_DOWNCAST(CMFCPropertyGridCtrl,CWnd::FromHandlePermanent(GetDlgItem(floating,IDC_JSON_GRID)));
        }
    }
    if (!grid || !grid->GetPropertyCount()) return {};
    return static_cast<const wchar_t*>(grid->GetProperty(0)->FormatProperty());
}
void progress_checks(HINSTANCE instance) {
    using squiz::ScanStage;
    const std::string id="01020304";
    const HWND foreground=GetForegroundWindow();
    require(squiz::begin_json_scan(nullptr,instance,id,1),"Could not open window at read start"); pump();
    require(squiz::json_window_count()==1 && squiz::json_tab_count()==1,"Read start did not create a tab");
    require(first_value().empty(),"Pending scan displayed a dummy JSON row");
    require(GetForegroundWindow()==foreground,"Automatic progress stole foreground focus");
    require(status_text().find(L"Reading")!=std::wstring::npos,"Reading status missing");
    const HWND bar=GetDlgItem(progress_dialog(),IDC_SCAN_PROGRESS);
    require((GetWindowLongPtrW(bar,GWL_STYLE)&PBS_MARQUEE)!=0,"Unknown read progress must be animated");
    RECT bar_rect{},close_rect{}; GetWindowRect(bar,&bar_rect); GetWindowRect(GetDlgItem(progress_dialog(),IDCANCEL),&close_rect);
    require(bar_rect.right<close_rect.left && bar_rect.top==close_rect.top,"Progress must sit left of Close");
    std::set<COLORREF> colours;
    for (auto stage:{ScanStage::reading,ScanStage::decoding,ScanStage::saving,ScanStage::uploading,ScanStage::waiting_for_server,ScanStage::callback}) {
        require(squiz::update_json_scan(id,{1,stage,stage==ScanStage::uploading?25:-1,{}}),"Progress stage update failed");
        colours.insert(squiz::scan_stage_colour(stage));
        HIGHCONTRASTW contrast{sizeof(contrast)}; SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0);
        if (!(contrast.dwFlags&HCF_HIGHCONTRASTON)) {
            const auto actual=static_cast<COLORREF>(SendMessageW(bar,PBM_GETBARCOLOR,0,0));
            if (actual!=squiz::scan_stage_colour(stage)) std::cerr << "Progress colour: " << actual << ", expected " << squiz::scan_stage_colour(stage) << ", stage " << static_cast<int>(stage) << '\n';
            require(actual==squiz::scan_stage_colour(stage),"Native progress colour did not follow operation");
        }
        if (stage==ScanStage::uploading) require(SendMessageW(bar,PBM_GETPOS,0,0)==25 && status_text().find(L"25%")!=std::wstring::npos,"Measured upload progress missing");
    }
    require(colours.size()==6,"Operation colours must be distinct");
    require(squiz::set_json_scan_report(id,1,R"({"creator":"saved snapshot"})"),"Saved report not displayed during delivery");
    require(first_value()==L"saved snapshot","Saved grid data missing");
    require(squiz::update_json_scan(id,{1,ScanStage::complete_with_errors,100,L"HTTP: 401; callback reply"}),"Delivery warning failed");
    require(status_text().find(L"delivery needs attention")!=std::wstring::npos && status_text().find(L"401")!=std::wstring::npos,"Scan/delivery results not distinguished");
    require(!squiz::update_json_scan(id,{1,ScanStage::uploading,50,{}}),"Late event regressed terminal state");
    require(squiz::begin_json_scan(nullptr,instance,id,2),"Rescan failed");
    require(status_text().find(L"Previous successful scan")!=std::wstring::npos && first_value()==L"saved snapshot","Rescan discarded or mislabelled previous data");
    require(!squiz::set_json_scan_report(id,1,"{}") && !squiz::update_json_scan(id,{1,ScanStage::complete,100,{}}),"Stale scan modified newer session");
    require(squiz::detach_json_tab(id,POINT{100,100}),"Could not detach in-progress scan"); pump();
    require(squiz::json_window_count()==2 && squiz::json_tab_count()==1,"Tearing off the last page destroyed the empty tab host");
    HWND floating{}; EnumThreadWindows(GetCurrentThreadId(),find_grid_dialog,reinterpret_cast<LPARAM>(&floating));
    require(floating && !IsWindowVisible(GetDlgItem(floating,IDC_SCAN_PROGRESS)) && !IsWindowVisible(GetDlgItem(floating,IDC_SCAN_STATUS)),"Torn page must not carry the progress/footer controls");
    require(squiz::update_json_scan(id,{2,ScanStage::failed,100,L"Read failed"}),"Detached failure update lost");
    require(first_value()==L"saved snapshot" && status_text().find(L"Previous successful scan")!=std::wstring::npos,"Failed rescan destroyed previous data");
    SendMessageW(progress_dialog(),WM_CLOSE,0,0); pump();
    require(squiz::json_window_count()==1,"Closing host unexpectedly closed torn page");
    require(squiz::begin_json_scan(nullptr,instance,id,3),"Rescanning torn page did not recreate its missing progress host");
    require(squiz::json_window_count()==2 && squiz::json_tab_count()==1,"Rescanning torn page duplicated its grid");
    SendMessageW(floating,WM_CLOSE,0,0); pump();
    require(squiz::json_window_count()==1 && squiz::json_tab_count()==0,"Closing torn page removed its empty host");
    require(squiz::update_json_scan(id,{3,ScanStage::callback,-1,{}}),"Closing torn page stopped host progress updates");
    require(squiz::set_json_scan_report(id,3,"{}") && squiz::update_json_scan(id,{3,ScanStage::complete,100,{}}),"Empty progress host did not receive completion");
    require(squiz::json_tab_count()==0,"Completion recreated a closed torn page");
    squiz::close_all_json_windows(); pump();
    require(!squiz::update_json_scan(id,{2,ScanStage::complete,100,{}}) && !squiz::set_json_scan_report(id,2,"{}"),"Closed scan accepted completion");
    require(squiz::json_window_count()==0,"Completion reopened closed window");
    require(squiz::begin_json_scan(nullptr,instance,id,4),"Could not start fresh scan after Close all");
    require(!squiz::update_json_scan(id,{2,ScanStage::failed,100,{}}),"Closed session affected fresh scan");
    squiz::close_all_json_windows(); pump();
}
void manufacturer_checks(HINSTANCE instance) {
    // Ensure every supplied icon is embedded in both app/test resources.
#define MANUFACTURER_ICON(name,id,file) require(LoadImageW(instance,MAKEINTRESOURCEW(id),IMAGE_ICON,16,16,LR_SHARED)!=nullptr,"Manufacturer icon resource missing");
#include "manufacturer_icons.inc"
#undef MANUFACTURER_ICON
    require(squiz::show_json_window(nullptr,instance,"10203040.json",R"({"tape":{"manufacturer":"FUJIFILM"},"drive":{"initializingmanufacturer":"HP"}})"),"Manufacturer scan failed");
    require(squiz::detach_json_tab("10203040",POINT{100,100}),"Manufacturer tab tear-off failed"); pump();
    HWND floating{}; EnumThreadWindows(GetCurrentThreadId(),find_grid_dialog,reinterpret_cast<LPARAM>(&floating));
    require(floating!=nullptr,"Torn manufacturer window missing");
    const auto dpi=GetDpiForWindow(floating);
    const auto expected=[&](UINT id,bool large) { return LoadImageW(instance,MAKEINTRESOURCEW(id),IMAGE_ICON,
        GetSystemMetricsForDpi(large?SM_CXICON:SM_CXSMICON,dpi),GetSystemMetricsForDpi(large?SM_CYICON:SM_CYSMICON,dpi),LR_SHARED); };
    require(reinterpret_cast<HANDLE>(SendMessageW(floating,WM_GETICON,ICON_SMALL,0))==expected(IDI_MFR_FUJIFILM,false) &&
        reinterpret_cast<HANDLE>(SendMessageW(floating,WM_GETICON,ICON_BIG,0))==expected(IDI_MFR_FUJIFILM,true),"Torn window did not use tape manufacturer icon");
    auto* grid=DYNAMIC_DOWNCAST(CMFCPropertyGridCtrl,CWnd::FromHandlePermanent(GetDlgItem(floating,IDC_JSON_GRID)));
    require(grid && grid->GetProperty(0)->GetSubItem(0)->GetData()==IDI_MFR_FUJIFILM && grid->GetProperty(1)->GetSubItem(0)->GetData()==IDI_MFR_HP,"Tape/drive manufacturer property icons missing");
    require(squiz::show_json_window(nullptr,instance,"10203040.json",R"({"tape":{"manufacturer":"IBM"}})"),"Manufacturer refresh failed");
    require(reinterpret_cast<HANDLE>(SendMessageW(floating,WM_GETICON,ICON_SMALL,0))==expected(IDI_MFR_IBM,false),"Torn window kept stale manufacturer icon");
    require(squiz::show_json_window(nullptr,instance,"10203040.json",R"({"tape":{"manufacturer":"unrecognized"}})"),"Unknown manufacturer refresh failed");
    require(reinterpret_cast<HANDLE>(SendMessageW(floating,WM_GETICON,ICON_SMALL,0))==expected(IDI_MFR_UNKNOWN,false),"Unknown manufacturer icon fallback failed");
    squiz::close_all_json_windows(); pump();
}
bool fake_updates{};unsigned fake_toggles{};
int searches=0;
LRESULT CALLBACK cm_menu_owner(HWND window,UINT message,WPARAM wparam,LPARAM lparam){
    if(message==squiz::find_scanner_message){++searches;return 0;}
    if(message==squiz::query_cm_updates_message)return fake_updates?1:0;
    if(message==squiz::toggle_cm_updates_message){fake_updates=!fake_updates;++fake_toggles;return fake_updates?1:0;}
    return DefWindowProcW(window,message,wparam,lparam);
}
bool inventory_valid=false;
void CALLBACK inspect_inventory(HWND,UINT,UINT_PTR timer,DWORD){
    HWND dialog{};
    EnumThreadWindows(GetCurrentThreadId(),find_grid_dialog,reinterpret_cast<LPARAM>(&dialog));
    if(!dialog)return;
    KillTimer(nullptr,timer);
    auto* grid=DYNAMIC_DOWNCAST(CMFCPropertyGridCtrl,CWnd::FromHandlePermanent(GetDlgItem(dialog,IDC_JSON_GRID)));
    if(grid && grid->GetPropertyCount()==2){
        auto* first=grid->GetProperty(0);
        inventory_valid=CString(first->GetName())==L"0001" &&
            first->FormatProperty().Find(L"TESTCO")>=0 && first->FormatProperty().Find(L"2024-11-01")>=0 &&
            CString(first->GetDescription()).Find(L"12345678-1234-4000-8000-123456789abc")>=0 &&
            CString(grid->GetProperty(1)->GetName())==L"No barcode";
    }
    PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
}
void inventory_checks(HINSTANCE instance){
    auto timer=SetTimer(nullptr,0,100,inspect_inventory);
    require(timer!=0,"Inventory test timer unavailable");
    squiz::show_inventory(nullptr,instance,{{"12345678-1234-4000-8000-123456789abc","TESTCO","20241101","0001"},
                                           {"22345678-1234-4000-8000-123456789abc","","",""}});
    KillTimer(nullptr,timer);
    require(inventory_valid,"Inventory grid missing UUID, date, manufacturer or barcode");
}
void cm_menu_checks(HINSTANCE instance){
    WNDCLASSW cls{};cls.lpfnWndProc=cm_menu_owner;cls.hInstance=instance;cls.lpszClassName=L"SquizSyntheticMenuOwner";
    RegisterClassW(&cls);
    const auto owner=CreateWindowW(cls.lpszClassName,L"Synthetic owner",0,0,0,0,0,nullptr,nullptr,instance,nullptr);
    require(owner!=nullptr,"Cannot create isolated CM menu owner");
    require(squiz::begin_json_scan(owner,instance,"01010101",1),"Options test window failed");pump();
    const auto dialog=progress_dialog();const auto menu=GetMenu(dialog);const auto options=GetSubMenu(menu,1);
    require(options && GetMenuState(options,ID_OPTIONS_FIND_SCANNER,MF_BYCOMMAND)!=UINT(-1),"Missing scanner search");
    SendMessageW(dialog,WM_COMMAND,ID_OPTIONS_FIND_SCANNER,0);pump();
    require(searches==1 && !fake_toggles,"Find scanner must request discovery without changing write consent");
    require(options && GetMenuState(options,ID_OPTIONS_CM_UPDATES,MF_BYCOMMAND)!=UINT(-1),"Options does not contain CM update command");
    SendMessageW(dialog,WM_INITMENUPOPUP,reinterpret_cast<WPARAM>(options),MAKELPARAM(1,FALSE));
    require(!(GetMenuState(options,ID_OPTIONS_CM_UPDATES,MF_BYCOMMAND)&MF_CHECKED) && !fake_toggles,"Opening Options changed consent");
    SendMessageW(dialog,WM_COMMAND,ID_OPTIONS_CM_UPDATES,0);
    SendMessageW(dialog,WM_INITMENUPOPUP,reinterpret_cast<WPARAM>(options),MAKELPARAM(1,FALSE));
    require(fake_updates && fake_toggles==1 && (GetMenuState(options,ID_OPTIONS_CM_UPDATES,MF_BYCOMMAND)&MF_CHECKED),"Options did not use shared update command/state");
    fake_updates=false;
    SendMessageW(dialog,WM_INITMENUPOPUP,reinterpret_cast<WPARAM>(options),MAKELPARAM(1,FALSE));
    require(!(GetMenuState(options,ID_OPTIONS_CM_UPDATES,MF_BYCOMMAND)&MF_CHECKED),"Options retained stale state after external update");
    squiz::close_all_json_windows();pump();DestroyWindow(owner);UnregisterClassW(cls.lpszClassName,instance);
}

}
int wmain(int argc,wchar_t** argv) {
    const auto instance=GetModuleHandleW(nullptr);
    try {
        if (argc==2 && wcscmp(argv[1],L"--progress-preview")==0) {
            require(squiz::begin_json_scan(nullptr,instance,"01020304",1),"Progress preview failed");
            require(squiz::set_json_scan_report("01020304",1,R"({"creator":"LTO Squiz","reader":"Synthetic preview","tape":{"manufacturer":"FUJIFILM","serial":"TEST000001","ltogeneration":6,"usagecount":"1202","cm":{"chipid":"01020304","type":3}},"drive":{"initializingmanufacturer":"HP","initializingid":"TESTDRIVE"},"usage":[{"drive":{"manufacturer":"IBM","id":"TESTDRIVE2"},"stats":{"threadcount":1202,"datasetswritten":"123456"}}]})"),"Preview report failed");
            require(squiz::update_json_scan("01020304",{1,squiz::ScanStage::uploading,57,L"Synthetic preview; no reader or network access."}),"Preview status failed");
            while (squiz::json_window_count()) { pump(); MsgWaitForMultipleObjects(0,nullptr,FALSE,100,QS_ALLINPUT); }
            return 0;
        }
        if (argc>1) {
            // Manual UI preview uses existing reports, without any reader/HTTP/callback.
            for (int i=1;i<argc;++i) {
                std::ifstream input(std::filesystem::path(argv[i]),std::ios::binary);
                require(input.good(),"Could not open preview report");
                const std::string json((std::istreambuf_iterator<char>(input)),{});
                require(squiz::show_json_window(nullptr,instance,std::filesystem::path(argv[i]).filename().string(),json),"Preview failed");
            }
            while (squiz::json_window_count()) { pump(); MsgWaitForMultipleObjects(0,nullptr,FALSE,100,QS_ALLINPUT); }
            return 0;
        }
        cm_menu_checks(instance);
        inventory_checks(instance);
        progress_checks(instance);
        manufacturer_checks(instance);
        require(squiz::show_json_window(nullptr,instance,"A1B2C3D4.json",R"({"tape":{"serial":"first","usagecount":5},"usage":[{"stats":{"threadcount":1202}}]})"),"First scan failed");
        pump(); verify_grids(); require(squiz::json_window_count()==1 && squiz::json_tab_count()==1,"First scan did not create one window/tab");
        require(squiz::show_json_window(nullptr,instance,"E5F60708.json",R"({"tape":{"serial":"second"}})"),"Second scan failed");
        pump(); require(squiz::json_window_count()==1 && squiz::json_tab_count()==2,"New tape did not share the window");
        require(squiz::show_json_window(nullptr,instance,"A1B2C3D4.json",R"({"tape":{"serial":"refreshed","usagecount":6}})"),"Repeat scan failed");
        pump(); require(squiz::json_window_count()==1 && squiz::json_tab_count()==2,"Repeat scan created duplicate tabs");
        require(!squiz::show_json_window(nullptr,instance,"invalid.json","invalid"),"Invalid JSON accepted");
        require(squiz::json_tab_count()==2,"Invalid scan changed tab count");
        require(squiz::detach_json_tab("A1B2C3D4",POINT{100,100}),"Detach failed"); pump();
        require(squiz::json_window_count()==2 && squiz::json_tab_count()==2,"Detach duplicated/lost a report");
        require(!squiz::detach_json_tab("A1B2C3D4",POINT{100,100}),"Already detached report detached twice");
        require(squiz::show_json_window(nullptr,instance,"A1B2C3D4.json",R"({"tape":{"serial":"floating-refresh"}})"),"Detached refresh failed");
        require(squiz::json_window_count()==2 && squiz::json_tab_count()==2,"Detached refresh created a duplicate");
        require(squiz::detach_json_tab("E5F60708",POINT{200,200}),"Last tab detach failed"); pump();
        require(squiz::json_window_count()==3 && squiz::json_tab_count()==2,"Empty tab host must remain after last detach");
        verify_grids();
        require(squiz::show_json_window(nullptr,instance,"11223344.json","{}"),"New scan after detaching all tabs failed");
        require(squiz::json_window_count()==3 && squiz::json_tab_count()==3,"New scan did not reuse the empty tab host");
        squiz::close_all_json_windows(); pump();
        require(squiz::json_window_count()==0 && squiz::json_tab_count()==0,"Close all left tabs/windows alive");
        require(squiz::show_json_window(nullptr,instance,"A1B2C3D4.json","{}"),"Could not reopen after Close all");
        pump(); require(squiz::json_tab_count()==1,"Reopened window retained stale tabs");
        squiz::close_all_json_windows(); pump();
        std::cout << "Tabbed scan window checks passed.\n"; return 0;
    } catch (const std::exception& e) { squiz::close_all_json_windows(); std::cerr << e.what() << '\n'; return 1; }
}
