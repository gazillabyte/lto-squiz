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
#include "menu_icons.h"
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
void navigation_checks(HINSTANCE instance) {
    for (int i=0;i<16;++i) {
        const auto name=std::to_string(10000000+i)+".squiz";
        const auto json=i==2?R"({"tape":{"ltogeneration":6,"app":{"ltfs":{"isltfs":true}}}})":R"({"tape":{"ltogeneration":4}})";
        require(squiz::show_json_window(nullptr,instance,name,json),"Overflow scan failed");
    }
    pump();
    const auto host=progress_dialog();
    auto* tabs=DYNAMIC_DOWNCAST(CMFCTabCtrl,CWnd::FromHandlePermanent(GetDlgItem(host,IDC_SCAN_TABS)));
    require(tabs && tabs->GetTabsNum()==16,"Missing overflow tabs");
    // Navigate the real popup to the second generation, then its only tape.
    const auto timeout=SetTimer(host,710,2000,[](HWND,UINT,UINT_PTR,DWORD){ EndMenu(); });
    require(timeout!=0,"Menu timeout unavailable");
    for (int key:{VK_DOWN,VK_DOWN,VK_RIGHT,VK_RETURN}) PostMessageW(host,WM_KEYDOWN,key,1);
    CRect rect; tabs->GetWindowRect(rect);
    tabs->OnShowTabDocumentsMenu(rect.TopLeft());
    KillTimer(host,timeout);
    CString label;
    require(tabs->GetActiveTab()==0 && tabs->GetTabLabel(0,label) && label==L"10000002" && tabs->GetTabIcon(0)==0,
        "Generation selection did not promote the LTFS tab");
    auto* grid=tabs->GetTabWnd(0);
    SendMessageW(host,WM_COMMAND,ID_SCAN_DETACH,0);
    pump();
    const HWND floating=GetParent(grid->GetSafeHwnd());
    require(tabs->GetTabsNum()==15 && GetDlgItem(floating,IDC_JSON_GRID)==grid->GetSafeHwnd(),"Wrong tab detached");
    SendMessageW(floating,squiz::json_dock_message,rect.left,rect.bottom+10);
    require(tabs->GetTabsNum()==15,"Drop outside strip docked the page");
    SendMessageW(floating,squiz::json_dock_message,rect.left+5,rect.top+5);
    pump();
    require(squiz::json_window_count()==1 && tabs->GetTabsNum()==16 && tabs->GetActiveTab()==0 &&
        tabs->GetTabWnd(0)==grid && tabs->GetTabIcon(0)==0,"Docking lost the selected grid or badge");
    verify_grids();
    squiz::close_all_json_windows(); pump();
    require(squiz::show_json_window(nullptr,instance,"10000002.squiz","{}"),"Empty host setup failed");
    require(squiz::detach_json_tab("10000002",POINT{100,100}),"Last detach failed");
    pump();
    HWND single{}; EnumThreadWindows(GetCurrentThreadId(),find_grid_dialog,reinterpret_cast<LPARAM>(&single));
    GetWindowRect(GetDlgItem(progress_dialog(),IDC_SCAN_TABS),&rect);
    SendMessageW(single,squiz::json_dock_message,rect.left+5,rect.top+5);
    pump();
    require(squiz::json_window_count()==1 && squiz::json_tab_count()==1,"Last page did not rejoin empty host");
    verify_grids();
    squiz::close_all_json_windows(); pump();
}
/// Query the real tooltip registered for the static message control.
std::wstring balloon_text(HWND dialog){
    struct Lookup {HWND owner;HWND tip{};} lookup{dialog};
    EnumThreadWindows(GetCurrentThreadId(),[](HWND window,LPARAM arg)->BOOL{
        auto& item=*reinterpret_cast<Lookup*>(arg);
        wchar_t name[64]{};
        GetClassNameW(window,name,64);
        if(wcscmp(name,TOOLTIPS_CLASSW)!=0 || !(GetWindowLongW(window,GWL_STYLE)&TTS_BALLOON))return TRUE;
        TOOLINFOW tool{sizeof(tool)};
        tool.hwnd=item.owner;
        tool.uId=reinterpret_cast<UINT_PTR>(GetDlgItem(item.owner,IDC_SCAN_STATUS));
        if(!SendMessageW(window,TTM_GETTOOLINFOW,0,reinterpret_cast<LPARAM>(&tool)) || !(tool.uFlags&TTF_SUBCLASS))return TRUE;
        item.tip=window;
        return FALSE;
    },reinterpret_cast<LPARAM>(&lookup));
    require(lookup.tip && SendMessageW(lookup.tip,TTM_GETMAXTIPWIDTH,0,0)>0,"Missing wrapped status balloon");
    wchar_t text[4096]{};
    TOOLINFOW tool{sizeof(tool)};
    tool.hwnd=dialog;
    tool.uId=reinterpret_cast<UINT_PTR>(GetDlgItem(dialog,IDC_SCAN_STATUS));
    tool.lpszText=text;
    SendMessageW(lookup.tip,TTM_GETTEXTW,4096,reinterpret_cast<LPARAM>(&tool));
    return text;
}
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
POINT badge_offset(HWND dialog){
    HWND badge{};
    for(HWND w=GetTopWindow(nullptr);w;w=GetWindow(w,GW_HWNDNEXT)){
        if(GetWindow(w,GW_OWNER)!=dialog)continue;
        wchar_t name[64]{};
        GetClassNameW(w,name,64);
        if(wcscmp(name,L"LtoSquiz.DialogId")==0){badge=w;break;}
    }
    RECT frame{},label{};
    require(badge && IsWindowVisible(badge) && GetWindowRect(dialog,&frame) && GetWindowRect(badge,&label),"Missing visible caption badge");
    return {frame.right-label.right,label.top-frame.top};
}
bool aligned_footer(HWND dialog,HWND content){
    const HWND handle=GetDlgItem(dialog,IDC_DIALOG_GRIP);
    CRect grip,close,table,client;
    GetWindowRect(handle,grip);GetWindowRect(GetDlgItem(dialog,IDCANCEL),close);
    GetWindowRect(content,table);GetClientRect(dialog,client);
    ClientToScreen(dialog,&client.BottomRight());
    return IsWindowVisible(handle) && (GetWindowLongW(handle,GWL_STYLE)&SBS_SIZEGRIP) &&
        grip.BottomRight()==client.BottomRight() && close.bottom<=grip.top &&
        close.right==table.right && table.bottom<close.top;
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
    const auto dialog=progress_dialog();
    const auto tabs=GetDlgItem(dialog,IDC_SCAN_TABS);
    const auto offset=badge_offset(dialog);
    require(aligned_footer(dialog,tabs),"Initial tab footer or grip misaligned");
    CRect frame;GetWindowRect(dialog,frame);
    SetWindowPos(dialog,nullptr,0,0,frame.Width()+80,frame.Height()+60,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    const auto resized=badge_offset(dialog);
    require(resized.x==offset.x && resized.y==offset.y,"Caption badge drifted during resize");
    require(aligned_footer(dialog,tabs),"Resized tab footer or grip misaligned");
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
    const auto reply=L"HTTP: 401\r\n"+std::wstring(300,L'x')+L" & callback reply";
    require(squiz::update_json_scan(id,{1,ScanStage::complete_with_errors,100,reply}),"Delivery warning failed");
    require(balloon_text(dialog).find(reply)!=std::wstring::npos,"Balloon lost multiline callback detail");
    require(status_text().find(L"delivery needs attention")!=std::wstring::npos && status_text().find(L"401")!=std::wstring::npos,"Scan/delivery results not distinguished");
    require(!squiz::update_json_scan(id,{1,ScanStage::uploading,50,{}}),"Late event regressed terminal state");
    require(squiz::begin_json_scan(nullptr,instance,id,2),"Rescan failed");
    require(balloon_text(dialog).find(L"401")==std::wstring::npos,"Balloon retained an old reply");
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
    if(message==squiz::set_cm_updates_message){fake_updates=wparam==1;++fake_toggles;return fake_updates?1:0;}
    return DefWindowProcW(window,message,wparam,lparam);
}
bool inventory_valid=false;
void CALLBACK inspect_inventory(HWND,UINT,UINT_PTR timer,DWORD){
    HWND dialog{};
    EnumThreadWindows(GetCurrentThreadId(),find_grid_dialog,reinterpret_cast<LPARAM>(&dialog));
    // Wait for the modal dialog to finish initialization before resizing it.
    if(!dialog || !IsWindowVisible(dialog))return;
    KillTimer(nullptr,timer);
    auto* list=DYNAMIC_DOWNCAST(CListCtrl,CWnd::FromHandlePermanent(GetDlgItem(dialog,IDC_JSON_GRID)));
    if(list && list->GetItemCount()==3 && list->GetHeaderCtrl() && list->GetHeaderCtrl()->GetItemCount()==5){
        const auto title=[&](int column){
            wchar_t text[64]{};
            LVCOLUMN info{};info.mask=LVCF_TEXT;info.pszText=text;info.cchTextMax=64;
            list->GetColumn(column,&info);return CString(text);
        };
        const auto item=[&](int row,int column){
            LVITEM info{};info.mask=LVIF_IMAGE|LVIF_GROUPID;info.iItem=row;info.iSubItem=column;
            info.iImage=-1;list->GetItem(&info);return info;
        };
        wchar_t caption[128]{},close_label[64]{};
        GetWindowTextW(dialog,caption,128);
        GetDlgItemTextW(dialog,IDCANCEL,close_label,64);
        inventory_valid=CString(caption)==L"LTO Squiz - Unassigned tapes" && CString(close_label)==L"Close" &&
            list->IsGroupViewEnabled() && list->GetGroupCount()==2 &&
            title(0)==L"CM-ID" && title(1)==L"Manufacturer" && title(2)==L"Manufacture Date" && title(3)==L"Barcode" && title(4)==L"LTO Generation" &&
            list->GetItemText(0,4)==L"LTO-6" && list->GetItemText(1,4).IsEmpty() &&
            list->GetItemText(0,0)==L"00ABC123" && list->GetItemText(0,1)==L"FUJIFILM" &&
            list->GetItemText(0,2)==L"2024-11-01" && list->GetItemText(0,3)==L"0001" &&
            list->GetItemText(1,0)==L"1234ABCD" && list->GetItemText(1,1)==L"Unknown manufacturer" &&
            list->GetItemText(1,2).IsEmpty() && list->GetItemText(1,3).IsEmpty() &&
            item(0,0).iImage==0 && item(0,1).iImage>0 && item(1,1).iImage!=item(0,1).iImage &&
            item(0,0).iGroupId==item(2,0).iGroupId && item(1,0).iGroupId!=item(0,0).iGroupId;
        list->SetItemState(2,LVIS_SELECTED,LVIS_SELECTED);
        const auto click=[&](int column){
            NMLISTVIEW event{};
            event.hdr={list->GetSafeHwnd(),IDC_JSON_GRID,LVN_COLUMNCLICK};
            event.iSubItem=column;
            SendMessageW(dialog,WM_NOTIFY,IDC_JSON_GRID,reinterpret_cast<LPARAM>(&event));
        };
        click(4);
        inventory_valid=inventory_valid && list->GetGroupCount()==2 && item(1,0).iGroupId==item(2,0).iGroupId;
        click(2);
        inventory_valid=inventory_valid && list->GetGroupCount()==2 &&
            item(1,0).iGroupId==item(2,0).iGroupId && item(0,0).iGroupId!=item(1,0).iGroupId;
        click(0);
        inventory_valid=inventory_valid && list->GetGroupCount()==3;
        click(3);click(3);
        HDITEM heading{}; heading.mask=HDI_FORMAT;
        list->GetHeaderCtrl()->GetItem(3,&heading);
        inventory_valid=inventory_valid && list->GetGroupCount()==3 && (heading.fmt&HDF_SORTDOWN);
        click(1);
        inventory_valid=inventory_valid && list->GetGroupCount()==2 && list->GetItemCount()==3 &&
            list->GetNextItem(-1,LVNI_SELECTED)==2 && list->GetItemText(2,0)==L"00ABC124";
        CRect before,after,frame;
        inventory_valid=inventory_valid && aligned_footer(dialog,list->GetSafeHwnd());
        list->GetWindowRect(before);GetWindowRect(dialog,frame);
        SetWindowPos(dialog,nullptr,0,0,frame.Width()+80,frame.Height()+60,SWP_NOMOVE|SWP_NOZORDER);
        list->GetWindowRect(after);
        inventory_valid=inventory_valid && aligned_footer(dialog,list->GetSafeHwnd()) &&
            after.Width()>before.Width() && after.Height()>before.Height();
    }
    PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
}
/// Verify grouping and selection with synthetic reports only.
void CALLBACK inspect_reports(HWND,UINT,UINT_PTR timer,DWORD){
    HWND dialog{};
    EnumThreadWindows(GetCurrentThreadId(),find_grid_dialog,reinterpret_cast<LPARAM>(&dialog));
    if(!dialog || !IsWindowVisible(dialog))return;
    static unsigned ticks{};
    if(!IsWindowEnabled(GetDlgItem(dialog,IDOK)) && ++ticks<50)return;
    KillTimer(nullptr,timer);
    auto* list=DYNAMIC_DOWNCAST(CListCtrl,CWnd::FromHandlePermanent(GetDlgItem(dialog,IDC_JSON_GRID)));
    if(list && list->GetItemCount()==2 && list->GetGroupCount()==2 &&
       list->GetHeaderCtrl()->GetItemCount()==6 && list->GetItemText(0,0)==L"1234ABCD" &&
       list->GetItemText(0,2)==L"2024-11-01" && list->GetItemText(0,3)==L"TEST" &&
       list->GetItemText(0,4)==L"LTO-6" && list->GetItemText(0,5)==L"A.squiz" &&
       aligned_footer(dialog,list->GetSafeHwnd())){
        list->SetItemState(-1,LVIS_SELECTED,LVIS_SELECTED);
        SendMessageW(dialog,WM_COMMAND,IDOK,0);
        for(int row:{1,0}){
            if(!IsWindowVisible(dialog))break;
            NMITEMACTIVATE event{};
            event.hdr={list->GetSafeHwnd(),IDC_JSON_GRID,NM_DBLCLK};
            event.iItem=row;
            SendMessageW(dialog,WM_NOTIFY,IDC_JSON_GRID,reinterpret_cast<LPARAM>(&event));
        }
    }
    PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
}
void report_picker_checks(HINSTANCE instance){
    const auto dir=std::filesystem::temp_directory_path()/("squiz-picker-"+std::to_string(GetCurrentProcessId()));
    require(std::filesystem::create_directory(dir),"Could not create report fixtures");
    std::ofstream(dir/L"A.squiz")<<R"({"tape":{"cm":{"chipid":"1234ABCD"},"ltogeneration":6,"manufacturer":"HP","manufacturedate":"20241101","app":{"squiz":{"barcode":"TEST"}}}})";
    std::ofstream(dir/L"B.JSON")<<R"({"tape":{"manufacturer":"IBM"}})";
    std::ofstream(dir/L"settings.json")<<R"({"tape":{"manufacturer":"ignored"}})";
    std::ofstream(dir/L"broken.squiz")<<"{";
    const auto timer=SetTimer(nullptr,0,100,inspect_reports);
    require(timer!=0,"Report picker timer unavailable");
    std::vector<std::vector<std::filesystem::path>> batches;
    squiz::show_saved_reports(nullptr,instance,dir,[&](const auto& paths){batches.push_back(paths);});
    KillTimer(nullptr,timer);
    for(auto file:{L"A.squiz",L"B.JSON",L"settings.json",L"broken.squiz"})std::filesystem::remove(dir/file);
    std::filesystem::remove(dir);
    require(batches==std::vector<std::vector<std::filesystem::path>>{
        {dir/L"A.squiz",dir/L"B.JSON"},{dir/L"B.JSON"},{dir/L"A.squiz"}},
        "Multi-selection or repeated report double-click failed");
}
void inventory_checks(HINSTANCE instance){
    auto timer=SetTimer(nullptr,0,100,inspect_inventory);
    require(timer!=0,"Inventory test timer unavailable");
    squiz::show_inventory(nullptr,instance,{{"12345678-1234-4000-8000-123456789abc","FUJIFILM","20241101","0001","00ABC123","6"},
                                           {"22345678-1234-4000-8000-123456789abc","","","","1234ABCD"},
                                           {"32345678-1234-4000-8000-123456789abc","FUJIFILM","","0002","00ABC124"}});
    KillTimer(nullptr,timer);
    require(inventory_valid,"Inventory headings, regrouping, selection, icons or resize grip failed");
}
/// Check actual menu bitmap pixels, including nested items and checked commands.
void check_menu_images(HMENU menu){
    require(menu && GetMenuItemCount(menu)>0,"Missing menu");
    for(int i=0;i<GetMenuItemCount(menu);++i){
        MENUITEMINFOW item{sizeof(item)};
        item.fMask=MIIM_BITMAP|MIIM_FTYPE|MIIM_SUBMENU;
        require(GetMenuItemInfoW(menu,i,TRUE,&item)!=FALSE,"Menu entry unavailable");
        if(item.fType&MFT_SEPARATOR)continue;
        BITMAP image{};
        require(item.hbmpItem && GetObjectW(item.hbmpItem,sizeof(image),&image) && image.bmBits &&
            image.bmBitsPixel==32 && image.bmWidth==image.bmHeight,"Missing menu icon");
        const auto* pixels=static_cast<const std::uint32_t*>(image.bmBits);
        bool visible=false,transparent=false;
        for(int j=0;j<image.bmWidth*image.bmHeight;++j){
            if(pixels[j]>>24)visible=true;else transparent=true;
        }
        require(visible && transparent,"Menu icon lacks visible or transparent pixels");
        if(item.hSubMenu)check_menu_images(item.hSubMenu);
    }
}
void cm_menu_checks(HINSTANCE instance){
    WNDCLASSW cls{};cls.lpfnWndProc=cm_menu_owner;cls.hInstance=instance;cls.lpszClassName=L"SquizSyntheticMenuOwner";
    RegisterClassW(&cls);
    const auto owner=CreateWindowW(cls.lpszClassName,L"Synthetic owner",0,0,0,0,0,nullptr,nullptr,instance,nullptr);
    require(owner!=nullptr,"Cannot create isolated CM menu owner");
    require(squiz::begin_json_scan(owner,instance,"01010101",1),"Options test window failed");pump();
    const auto dialog=progress_dialog();const auto menu=GetMenu(dialog);const auto options=GetSubMenu(menu,1);
    check_menu_images(menu);
    {
        squiz::MenuIcons icons;icons.initialize(dialog);
        CMenu popup;popup.CreatePopupMenu();
        icons.append(popup.GetSafeHmenu(),MF_GRAYED,1,L"Reader",squiz::MenuGlyph::scanner);
        icons.append(popup.GetSafeHmenu(),MF_STRING,2,L"5",squiz::MenuGlyph::interval);
        icons.append(popup.GetSafeHmenu(),MF_STRING,3,L"10",squiz::MenuGlyph::interval);
        CheckMenuRadioItem(popup.GetSafeHmenu(),2,3,2,MF_BYCOMMAND);
        check_menu_images(popup.GetSafeHmenu());
        require((popup.GetMenuState(1,MF_BYCOMMAND)&MF_GRAYED) &&
            (popup.GetMenuState(2,MF_BYCOMMAND)&MF_CHECKED),"Menu icons changed command states");
    }
    require(options && GetMenuState(options,ID_OPTIONS_FIND_SCANNER,MF_BYCOMMAND)!=UINT(-1),"Missing scanner search");
    SendMessageW(dialog,WM_COMMAND,ID_OPTIONS_FIND_SCANNER,0);pump();
    require(searches==1 && !fake_toggles,"Find scanner must request discovery without changing write consent");
    require(options && GetMenuState(options,ID_OPTIONS_CM_UPDATES,MF_BYCOMMAND)!=UINT(-1),"Options does not contain CM update command");
    SendMessageW(dialog,WM_INITMENUPOPUP,reinterpret_cast<WPARAM>(options),MAKELPARAM(1,FALSE));
    const auto action=[options]{
        wchar_t label[128]{};
        GetMenuStringW(options,ID_OPTIONS_CM_UPDATES,label,128,MF_BYCOMMAND);
        return std::wstring(label);
    };
    require(action()==L"Enable Squiz CM updates" && !fake_toggles,"Opening Options changed consent or wrong enable label");
    SendMessageW(dialog,WM_COMMAND,ID_OPTIONS_CM_UPDATES,0);
    SendMessageW(dialog,WM_INITMENUPOPUP,reinterpret_cast<WPARAM>(options),MAKELPARAM(1,FALSE));
    require(fake_updates && fake_toggles==1 && action()==L"Disable Squiz CM updates","Options did not use shared update command/state");
    check_menu_images(menu);
    fake_updates=false; // Verification failed while the Disable command was visible.
    SendMessageW(dialog,WM_COMMAND,ID_OPTIONS_CM_UPDATES,0);
    require(!fake_updates && fake_toggles==2,"Stale Disable action enabled writes");
    SendMessageW(dialog,WM_INITMENUPOPUP,reinterpret_cast<WPARAM>(options),MAKELPARAM(1,FALSE));
    require(action()==L"Enable Squiz CM updates","Options retained stale state after external update");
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
        report_picker_checks(instance);
        progress_checks(instance);
        manufacturer_checks(instance);
        navigation_checks(instance);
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
