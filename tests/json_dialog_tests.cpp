// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#include <afxwin.h>
#include <afxpropertygridctrl.h>
#include <afxole.h>
#include <afxtabctrl.h>
#include "json_dialog.h"
#include "app_resources.h"
#include <fstream>
#include <filesystem>
#include <iostream>
#include <stdexcept>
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
}
int wmain(int argc,wchar_t** argv) {
    const auto instance=GetModuleHandleW(nullptr);
    try {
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
        require(squiz::json_window_count()==2 && squiz::json_tab_count()==2,"Empty tab host retained after detach");
        verify_grids();
        require(squiz::show_json_window(nullptr,instance,"11223344.json","{}"),"New host after detaching all tabs failed");
        require(squiz::json_window_count()==3 && squiz::json_tab_count()==3,"New scan did not create a tab host");
        squiz::close_all_json_windows(); pump();
        require(squiz::json_window_count()==0 && squiz::json_tab_count()==0,"Close all left tabs/windows alive");
        require(squiz::show_json_window(nullptr,instance,"A1B2C3D4.json","{}"),"Could not reopen after Close all");
        pump(); require(squiz::json_tab_count()==1,"Reopened window retained stale tabs");
        squiz::close_all_json_windows(); pump();
        std::cout << "Tabbed scan window checks passed.\n"; return 0;
    } catch (const std::exception& e) { squiz::close_all_json_windows(); std::cerr << e.what() << '\n'; return 1; }
}
