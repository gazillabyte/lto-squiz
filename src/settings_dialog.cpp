// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/settings_dialog.cpp
 * @brief Present resource-backed connection and Squiz-registration property grids.
 * @details Connection values are validated and saved through the application service, with password masking and temporary-buffer clearing. New Squiz registration uses dialog 103, asks for an optional ten-byte barcode and leaves commercial UUID mapping unassigned. Cancel/Skip performs no CM write; the caller owns update consent and programming.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <afxwin.h>
#include <afxdialogex.h>
#include <afxpropertygridctrl.h>
#include <afxvisualmanagervs2008.h>
#include "settings_dialog.h"
#include "property_grid_style.h"
#include "manufacturer_icons.h"
#include "dialog_style.h"
#include "app_service.h"
#include "app_resources.h"
#include <squiz/application_data.hpp>
#include <exception>
#include <map>
#include <future>
#include "report_files.h"
#include "menu_icons.h"
#include <uxtheme.h>
namespace squiz {
namespace {
CWinApp connection_application;
// The tray's modal loop can dispatch another tray command. Standalone --settings
// launches must also reactivate the editor without losing unsaved changes.
constexpr wchar_t connection_marker[]=L"GazillaByte.LTOSquiz.Connection.v1";
BOOL CALLBACK find_connection(HWND window,LPARAM output) {
    if(!::GetPropW(window,connection_marker)) return TRUE;
    *reinterpret_cast<HWND*>(output)=window;
    return FALSE;
}
void activate_connection() {
    HWND window{};
    ::EnumWindows(find_connection,reinterpret_cast<LPARAM>(&window));
    if(!window) return;
    ::ShowWindowAsync(window,::IsIconic(window)?SW_RESTORE:SW_SHOW);
    const auto popup=::GetLastActivePopup(window);
    ::SetForegroundWindow(::IsWindowVisible(popup)?popup:window);
}

class PasswordProperty : public CMFCPropertyGridProperty {
public:
    explicit PasswordProperty(const std::wstring& value)
        : CMFCPropertyGridProperty(dialog_string(IDS_PASSWORD_LABEL),COleVariant(value.c_str()),
            dialog_string(IDS_PASSWORD_HELP)) {}
    CString FormatProperty() override { return GetValue().bstrVal && *GetValue().bstrVal ? L"\x2022\x2022\x2022\x2022\x2022\x2022\x2022\x2022" : L""; }
    CString GetValueTooltip() override { return FormatProperty(); }
    CWnd* CreateInPlaceEdit(CRect rect, BOOL& default_format) override {
        auto* editor = CMFCPropertyGridProperty::CreateInPlaceEdit(rect,default_format);
        if (editor) {
            editor->SendMessage(EM_SETPASSWORDCHAR,L'\x2022');
            editor->SetWindowText(GetValue().bstrVal);
            editor->SendMessage(EM_SETLIMITTEXT,1024);
        }
        return editor;
    }
};
class ConnectionDialog : public CDialogEx {
    CMFCPropertyGridCtrl grid_;
    CMFCPropertyGridProperty* endpoint_{};
    CMFCPropertyGridProperty* inventory_{};
    CMFCPropertyGridProperty* user_{};
    PasswordProperty* password_{};
    Settings settings_;
    bool loaded_{};
public:
    explicit ConnectionDialog(CWnd* owner) : CDialogEx(IDD_CONNECTION,owner) {}
    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();
        ::SetPropW(m_hWnd,connection_marker,reinterpret_cast<HANDLE>(1));
        SetWindowText(dialog_string(IDS_CONNECTION_TITLE));
        initialize_dialog_style(*this,IDD_CONNECTION);
        auto* placeholder = GetDlgItem(IDC_CONNECTION_GRID);
        CRect rect; placeholder->GetWindowRect(rect); ScreenToClient(rect); placeholder->DestroyWindow();
        if (!grid_.Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER,rect,this,IDC_CONNECTION_GRID)) { EndDialog(IDCANCEL); return TRUE; }
        grid_.SetFont(GetFont());
        style_property_grid(grid_);
        size_grid_name_column(*this,grid_);
        try { settings_ = load_settings(); loaded_ = true; }
        catch (...) { MessageBox(dialog_string(IDS_CONNECTION_LOAD_ERROR),dialog_string(IDS_CONNECTION_TITLE),MB_OK|MB_ICONERROR); }
        endpoint_ = new CMFCPropertyGridProperty(dialog_string(IDS_ENDPOINT_LABEL),COleVariant(settings_.endpoint.c_str()),
            dialog_string(IDS_ENDPOINT_HELP));
        inventory_ = new CMFCPropertyGridProperty(dialog_string(IDS_INVENTORY_LABEL),COleVariant(settings_.inventory_url.c_str()),
            dialog_string(IDS_INVENTORY_HELP));
        user_ = new CMFCPropertyGridProperty(dialog_string(IDS_USER_LABEL),COleVariant(settings_.user_id.c_str()),
            dialog_string(IDS_USER_HELP));
        password_ = new PasswordProperty(settings_.password);
        grid_.AddProperty(endpoint_); grid_.AddProperty(inventory_); grid_.AddProperty(user_); grid_.AddProperty(password_);
        grid_.SetCurSel(endpoint_);
        SecureZeroMemory(settings_.password.data(),settings_.password.size()*sizeof(wchar_t)); settings_.password.clear();
        // The tray executable is normally launched hidden. An explicitly
        // requested settings dialog must still become visible.
        CenterWindow();
        SetWindowPos(nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_SHOWWINDOW);
        grid_.SetFocus();
        return FALSE;
    }
    void OnOK() override {
        if (!grid_.EndEditItem(TRUE)) return;
        try {
            settings_.endpoint = endpoint_->GetValue().bstrVal;
            settings_.inventory_url = inventory_->GetValue().bstrVal;
            settings_.user_id = user_->GetValue().bstrVal;
            settings_.password = password_->GetValue().bstrVal;
            save_connection(settings_);
            SecureZeroMemory(settings_.password.data(),settings_.password.size()*sizeof(wchar_t)); settings_.password.clear();
            password_->SetValue(COleVariant(L""));
            CDialogEx::OnOK();
        } catch (const std::exception& error) {
            SecureZeroMemory(settings_.password.data(),settings_.password.size()*sizeof(wchar_t)); settings_.password.clear();
            MessageBox(wide(error.what()).c_str(),dialog_string(IDS_CONNECTION_TITLE),MB_OK|MB_ICONERROR);
        }
    }
    afx_msg void OnDestroy() {
        ::RemovePropW(m_hWnd,connection_marker);
        CDialogEx::OnDestroy();
    }
    afx_msg LRESULT OnPropertyChanged(WPARAM, LPARAM value) {
        const auto* property = reinterpret_cast<CMFCPropertyGridProperty*>(value);
        if (loaded_ && (property == endpoint_ || property == inventory_ || property == user_)) {
            password_->SetValue(COleVariant(L"")); grid_.RedrawWindow();
        }
        return 0;
    }
    DECLARE_MESSAGE_MAP()
};
/** @brief Group open inventory rows by the selected field, preserving item identity. */
class InventoryDialog final:public CDialogEx {
    CImageList images_;
    CListCtrl list_;
    const std::vector<UnassignedTape>* tapes_{};
    std::filesystem::path directory_;
    ReportListing reports_;
    AddReports add_reports_;
    std::atomic_bool cancel_{false};
    std::future<ReportListing> pending_;
    bool browsing()const{return !tapes_;}

    /// Rasterize the radio waves once at the current system icon size.
    int add_rfid(int size){
        CClientDC screen(this);
        CDC dc;dc.CreateCompatibleDC(&screen);
        CBitmap bitmap;bitmap.CreateCompatibleBitmap(&screen,size,size);
        auto* original=dc.SelectObject(&bitmap);
        const auto mask=RGB(255,0,255),ink=RGB(0,98,174);
        dc.FillSolidRect(0,0,size,size,mask);
        const int saved=dc.SaveDC();
        CPen pen(PS_SOLID,std::max(1,MulDiv(size,1,12)),ink);
        CBrush brush(ink);
        dc.SelectObject(&pen);dc.SelectObject(&brush);
        const int x=size/2,y=size/2;
        for(int r:{(size-1)/2,size/4}){
            dc.Arc(x-r,y-r,x+r+1,y+r+1,x-r,y-r,x-r,y+r);
            dc.Arc(x-r,y-r,x+r+1,y+r+1,x+r,y+r,x+r,y-r);
        }
        const int dot=std::max(1,size/10);
        dc.Ellipse(x-dot,y-dot,x+dot+1,y+dot+1);
        dc.RestoreDC(saved);
        dc.SelectObject(original);
        return images_.Add(&bitmap,mask);
    }
    int grouped_column_=-1;
    bool descending_{};
    CSize minimum_{0,0};

    /// Change only group assignments. Item data, selection and images stay intact.
    void regroup(int column){
        if(column<0 || column>=list_.GetHeaderCtrl()->GetItemCount())return;
        descending_=column==grouped_column_ && !descending_;
        grouped_column_=column;
        const int selected=list_.GetNextItem(-1,LVNI_SELECTED);
        list_.SetRedraw(FALSE);
        list_.EnableGroupView(FALSE);
        list_.RemoveAllGroups();
        struct Group { CString label; int id{}; };
        std::map<std::wstring,Group> groups;
        std::vector<Group*> rows;
        for(int row=0;row<list_.GetItemCount();++row){
            CString label=list_.GetItemText(row,column);
            CString key=label;
            if(column==1)key.MakeUpper();
            if(label.IsEmpty())label=dialog_string(column==2?IDS_INVENTORY_NO_DATE:column==3?IDS_INVENTORY_BARCODE:IDS_REPORT_UNKNOWN);
            auto& group=groups[key.GetString()];
            if(group.label.IsEmpty())group.label=label;
            rows.push_back(&group);
        }
        int id=0;
        for(auto& entry:groups){
            auto& group=entry.second;
            LVGROUP header{sizeof(header)};
            header.mask=LVGF_HEADER|LVGF_GROUPID|LVGF_STATE;
            header.iGroupId=group.id=++id;
            header.stateMask=header.state=LVGS_COLLAPSIBLE;
            header.pszHeader=group.label.GetBuffer();
            list_.InsertGroup(descending_?0:-1,&header);
            group.label.ReleaseBuffer();
        }
        for(int row=0;row<list_.GetItemCount();++row){
            LVITEM item{};item.mask=LVIF_GROUPID;item.iItem=row;
            item.iGroupId=rows[row]->id;
            list_.SetItem(&item);
        }
        list_.EnableGroupView(TRUE);
        auto* headings=list_.GetHeaderCtrl();
        for(int i=0;i<headings->GetItemCount();++i){
            HDITEM item{};item.mask=HDI_FORMAT;
            headings->GetItem(i,&item);
            item.fmt&=~(HDF_SORTUP|HDF_SORTDOWN);
            if(i==column)item.fmt|=descending_?HDF_SORTDOWN:HDF_SORTUP;
            headings->SetItem(i,&item);
        }
        if(selected>=0)list_.EnsureVisible(selected,FALSE);
        list_.SetRedraw(TRUE);
        list_.RedrawWindow();
    }
    afx_msg void OnColumnClick(NMHDR* notification,LRESULT* result){
        *result=0;
        regroup(reinterpret_cast<NMLISTVIEW*>(notification)->iSubItem);
    }
    void layout(){
        if(!list_.GetSafeHwnd() || IsIconic())return;
        CRect client,button(0,0,50,12),spacing(0,0,7,7);
        GetClientRect(client);MapDialogRect(button);MapDialogRect(spacing);
        const int x=spacing.Width(),y=spacing.Height();
        const int top=client.Height()-layout_resize_grip(*this,y)-button.Height();
        GetDlgItem(IDCANCEL)->MoveWindow(client.Width()-x-button.Width(),top,button.Width(),button.Height());
        if(browsing()){
            const int left=client.Width()-2*(x+button.Width());
            GetDlgItem(IDOK)->MoveWindow(left,top,button.Width(),button.Height());
            GetDlgItem(IDC_REPORT_STATUS)->MoveWindow(x,top,left-2*x,button.Height());
        }
        list_.MoveWindow(x,y,client.Width()-2*x,top-2*y);
    }
    afx_msg void OnSize(UINT type,int width,int height){
        CDialogEx::OnSize(type,width,height);
        layout();
    }
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* info){
        CDialogEx::OnGetMinMaxInfo(info);
        if(minimum_.cx)info->ptMinTrackSize={minimum_.cx,minimum_.cy};
    }
public:
    InventoryDialog(HWND owner,const std::vector<UnassignedTape>& tapes)
        :CDialogEx(IDD_INVENTORY,CWnd::FromHandle(owner)),tapes_(&tapes){}
    InventoryDialog(HWND owner,const std::filesystem::path& directory,AddReports add)
        :CDialogEx(IDD_SAVED_REPORTS,CWnd::FromHandle(owner)),directory_(directory),add_reports_(std::move(add)){}
    ~InventoryDialog() override { cancel_=true; }
    void OnOK() override {
        if(!browsing()){CDialogEx::OnOK();return;}
        std::vector<std::filesystem::path> chosen;
        for(int row=list_.GetNextItem(-1,LVNI_SELECTED);row>=0;row=list_.GetNextItem(row,LVNI_SELECTED)){
            const auto index=list_.GetItemData(row);
            if(index<reports_.rows.size())chosen.push_back(reports_.rows[index].path);
        }
        if(!chosen.empty())add_reports_(chosen);
        list_.SetFocus();
    }
    afx_msg void OnDoubleClick(NMHDR* info,LRESULT* result){
        *result=0;
        const int row=reinterpret_cast<NMITEMACTIVATE*>(info)->iItem;
        if(!browsing() || row<0)return;
        const auto index=list_.GetItemData(row);
        if(index<reports_.rows.size())add_reports_({reports_.rows[index].path});
    }
    /// Preserve a multi-selection when right-clicking inside it. Shift+F10
    /// positions the same menu at the focused row.
    afx_msg void OnContextMenu(CWnd* source,CPoint point){
        if(!browsing() || source->GetSafeHwnd()!=list_.GetSafeHwnd())return;
        if(point==CPoint(-1,-1)){
            int row=list_.GetNextItem(-1,LVNI_FOCUSED|LVNI_SELECTED);
            if(row<0)row=list_.GetNextItem(-1,LVNI_SELECTED);
            CRect bounds;
            if(row<0 || !list_.GetItemRect(row,bounds,LVIR_BOUNDS))return;
            point=bounds.CenterPoint();
            list_.ClientToScreen(&point);
        }else{
            LVHITTESTINFO hit{};hit.pt=point;
            list_.ScreenToClient(&hit.pt);
            const int row=list_.SubItemHitTest(&hit);
            if(row<0)return;
            if(!list_.GetItemState(row,LVIS_SELECTED)){
                list_.SetItemState(-1,0,LVIS_SELECTED);
                list_.SetItemState(row,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
            }
        }
        MenuIcons icons;
        icons.initialize(GetSafeHwnd());
        CMenu menu;
        if(!menu.CreatePopupMenu())return;
        icons.append(menu.GetSafeHmenu(),MF_STRING,IDOK,dialog_string(IDS_REPORT_OPEN),MenuGlyph::reports);
        if(::TrackPopupMenu(menu.GetSafeHmenu(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
                            point.x,point.y,0,GetSafeHwnd(),nullptr)==IDOK)OnOK();
    }
    afx_msg void OnTimer(UINT_PTR id){
        if(id!=1 || !pending_.valid()){CDialogEx::OnTimer(id);return;}
        if(pending_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        KillTimer(id);
        try{
            reports_=pending_.get();
            populate(reports_.rows);
            CString status;
            status.Format(dialog_string(IDS_REPORT_STATUS),static_cast<unsigned>(reports_.rows.size()),static_cast<unsigned>(reports_.skipped));
            if(reports_.rows.empty() && !reports_.skipped)status=dialog_string(IDS_REPORT_EMPTY);
            SetDlgItemText(IDC_REPORT_STATUS,status);
            GetDlgItem(IDOK)->EnableWindow(!reports_.rows.empty());
        }catch(const std::exception&){SetDlgItemText(IDC_REPORT_STATUS,dialog_string(IDS_REPORT_ERROR));}
    }
    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();
        SetWindowText(dialog_string(browsing()?IDS_REPORT_CAPTION:IDS_INVENTORY_CAPTION));
        initialize_dialog_style(*this,browsing()?IDD_SAVED_REPORTS:IDD_INVENTORY);
        if(!list_.SubclassDlgItem(IDC_JSON_GRID,this)){EndDialog(IDCANCEL);return TRUE;}
        CRect window;GetWindowRect(window);minimum_=window.Size();
        layout();
        SetWindowTheme(list_.GetSafeHwnd(),L"Explorer",nullptr);
        list_.SetExtendedStyle(LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_SUBITEMIMAGES|LVS_EX_INFOTIP);
        const auto dpi=GetDpiForWindow(GetSafeHwnd());
        const int size=MulDiv(16,dpi,96);
        images_.Create(size,size,ILC_COLOR32|ILC_MASK,8,8);
        list_.SetImageList(&images_,LVSIL_SMALL);
        CRect client;list_.GetClientRect(client);
        const int total=client.Width()-GetSystemMetricsForDpi(SM_CXVSCROLL,dpi)-2;
        const int generation=MulDiv(108,dpi,96);
        const int width=browsing()?total*65/100:total-generation;
        const int chip=width*21/100,maker=width*31/100,date=width*26/100;
        list_.InsertColumn(0,dialog_string(IDS_INVENTORY_CMID),LVCFMT_LEFT,chip);
        list_.InsertColumn(1,dialog_string(IDS_INVENTORY_MANUFACTURER),LVCFMT_LEFT,maker);
        list_.InsertColumn(2,dialog_string(IDS_INVENTORY_DATE),LVCFMT_LEFT,date);
        list_.InsertColumn(3,dialog_string(IDS_CM_BARCODE_LABEL),LVCFMT_LEFT,width-chip-maker-date);
        list_.InsertColumn(4,dialog_string(IDS_REPORT_GEN),LVCFMT_LEFT,generation);
        if(browsing()){
            list_.InsertColumn(5,dialog_string(IDS_REPORT_FILE),LVCFMT_LEFT,total-width-generation);
            SetDlgItemText(IDOK,dialog_string(IDS_REPORT_OPEN));
            GetDlgItem(IDOK)->EnableWindow(FALSE);
            SetDlgItemText(IDC_REPORT_STATUS,dialog_string(IDS_REPORT_LOADING));
            try{
                pending_=std::async(std::launch::async,[this]{return list_saved_reports(directory_,cancel_);});
                if(!SetTimer(1,50,nullptr))SetDlgItemText(IDC_REPORT_STATUS,dialog_string(IDS_REPORT_ERROR));
            }catch(const std::exception&){SetDlgItemText(IDC_REPORT_STATUS,dialog_string(IDS_REPORT_ERROR));}
        }else populate(*tapes_);
        CenterWindow();
        return TRUE;
    }
    template<class Rows> void populate(const Rows& rows){
        const int size=MulDiv(16,GetDpiForWindow(GetSafeHwnd()),96);
        const int rfid=add_rfid(size);
        list_.SetRedraw(FALSE);
        std::map<UINT,int> icons;
        for(size_t index=0;index<rows.size();++index){
            const auto& tape=rows[index];
            CString name=tape.manufacturer.empty()?dialog_string(IDS_INVENTORY_UNKNOWN):CString(wide(tape.manufacturer).c_str());
            const UINT resource=manufacturer_icon_id(tape.manufacturer);
            auto [icon,missing]=icons.emplace(resource,-1);
            if(missing){
                auto handle=static_cast<HICON>(LoadImageW(AfxGetInstanceHandle(),MAKEINTRESOURCEW(resource),IMAGE_ICON,size,size,LR_SHARED));
                if(handle)icon->second=images_.Add(handle);
            }
            auto cmid=wide(tape.cmid);
            LVITEM item{};
            item.mask=LVIF_TEXT|LVIF_PARAM|LVIF_IMAGE;
            item.iItem=list_.GetItemCount();
            item.pszText=cmid.data();item.iImage=rfid;item.lParam=static_cast<LPARAM>(index);
            const int row=list_.InsertItem(&item);
            list_.SetItem(row,1,LVIF_TEXT|LVIF_IMAGE,name,icon->second,0,0,0);
            const auto& d=tape.manufacturedate;
            if(d.size()==8)list_.SetItemText(row,2,wide(d.substr(0,4)+"-"+d.substr(4,2)+"-"+d.substr(6)).c_str());
            list_.SetItemText(row,3,wide(tape.barcode).c_str());
            if(!tape.generation.empty())list_.SetItemText(row,4,wide("LTO-"+tape.generation).c_str());
            if(browsing())list_.SetItemText(row,5,reports_.rows[index].path.filename().c_str());
        }
        regroup(1);
        if(list_.GetItemCount())list_.SetItemState(0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    }
    DECLARE_MESSAGE_MAP()
};
BEGIN_MESSAGE_MAP(InventoryDialog,CDialogEx)
    ON_WM_CONTEXTMENU()
    ON_WM_TIMER()
    ON_NOTIFY(NM_DBLCLK,IDC_JSON_GRID,&InventoryDialog::OnDoubleClick)
    ON_NOTIFY(LVN_COLUMNCLICK,IDC_JSON_GRID,&InventoryDialog::OnColumnClick)
    ON_WM_SIZE()
    ON_WM_GETMINMAXINFO()
END_MESSAGE_MAP()
class CmRegistrationDialog:public CDialogEx {
    CMFCPropertyGridCtrl grid_;
    CMFCPropertyGridProperty* barcode_{};
public:
    std::string barcode;
    CmRegistrationDialog(CWnd* owner,const std::string& value):CDialogEx(IDD_CM_REGISTRATION,owner),barcode(value){}
    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();SetWindowText(dialog_string(IDS_CM_REGISTRATION_TITLE));
        initialize_dialog_style(*this,IDD_CM_REGISTRATION);
        SetDlgItemText(IDOK,dialog_string(IDS_CM_WRITE));SetDlgItemText(IDCANCEL,dialog_string(IDS_CM_CANCEL));
        auto* placeholder=GetDlgItem(IDC_CM_REGISTRATION_GRID);CRect rect;
        placeholder->GetWindowRect(rect);ScreenToClient(rect);placeholder->DestroyWindow();
        if(!grid_.Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER,rect,this,IDC_CM_REGISTRATION_GRID)){EndDialog(IDCANCEL);return TRUE;}
        grid_.SetFont(GetFont());style_property_grid(grid_);size_grid_name_column(*this,grid_);
        barcode_=new CMFCPropertyGridProperty(dialog_string(IDS_CM_BARCODE_LABEL),COleVariant(wide(barcode).c_str()),dialog_string(IDS_CM_BARCODE_HELP));
        grid_.AddProperty(barcode_);
        grid_.SetCurSel(barcode_);return TRUE;
    }
    void OnOK() override {
        if(!grid_.EndEditItem(TRUE))return;
        try{
            barcode=utf8(barcode_->GetValue().bstrVal);ApplicationData data;data.barcode=barcode;encode_application_data(data);
            CDialogEx::OnOK();
        }catch(const std::exception& e){MessageBox(wide(e.what()).c_str(),dialog_string(IDS_CM_REGISTRATION_TITLE),MB_OK|MB_ICONERROR);}
    }
};
BEGIN_MESSAGE_MAP(ConnectionDialog,CDialogEx)
    ON_WM_DESTROY()
    ON_REGISTERED_MESSAGE(AFX_WM_PROPERTY_CHANGED,&ConnectionDialog::OnPropertyChanged)
END_MESSAGE_MAP()
}
bool initialize_dialog_support(HINSTANCE instance) {
    static bool initialized = false;
    if (!initialized) {
        INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_PROGRESS_CLASS};
        if (!InitCommonControlsEx(&controls)) return false;
        if (!AfxWinInit(instance,nullptr,GetCommandLineW(),SW_SHOWNORMAL)) return false;
        CMFCVisualManager::SetDefaultManager(RUNTIME_CLASS(CMFCVisualManagerVS2008));
        initialized = true;
    }
    return true;
}
std::optional<std::string> show_cm_registration(HWND owner,HINSTANCE instance,const std::string& barcode){
    if(!initialize_dialog_support(instance))return {};
    CmRegistrationDialog dialog(owner?CWnd::FromHandle(owner):nullptr,barcode);
    if(dialog.DoModal()!=IDOK)return {};
    return dialog.barcode;
}
void show_saved_reports(HWND owner,HINSTANCE instance,const std::filesystem::path& directory,AddReports add){
    if(!initialize_dialog_support(instance) || !add)return;
    InventoryDialog dialog(owner,directory,std::move(add));
    dialog.DoModal();
}
void show_inventory(HWND owner,HINSTANCE instance,const std::vector<UnassignedTape>& tapes){
    if(!initialize_dialog_support(instance))return;
    InventoryDialog dialog(owner,tapes);
    dialog.DoModal();
}
bool show_connection_settings(HWND owner,HINSTANCE instance) {
    if (!initialize_dialog_support(instance)) {
        ::MessageBoxW(owner,dialog_string(IDS_DIALOG_INIT_ERROR),dialog_string(IDS_CONNECTION_TITLE),MB_OK|MB_ICONERROR);
        return false;
    }
    // Existence, not mutex ownership, guards against same-thread reentry.
    const HANDLE gate=::CreateMutexW(nullptr,FALSE,L"Local\\GazillaByte.LTOSquiz.Connection.v1");
    const DWORD status=::GetLastError();
    if(!gate) {
        ::MessageBoxW(owner,dialog_string(IDS_DIALOG_INIT_ERROR),dialog_string(IDS_CONNECTION_TITLE),MB_OK|MB_ICONERROR);
        return false;
    }
    struct CloseGate { HANDLE handle; ~CloseGate(){::CloseHandle(handle);} } guard{gate};
    if(status==ERROR_ALREADY_EXISTS) {
        activate_connection();
        return false;
    }
    ConnectionDialog dialog(owner ? CWnd::FromHandle(owner) : nullptr);
    return dialog.DoModal()==IDOK;
}
}
