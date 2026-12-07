// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#include <afxwin.h>
#include <afxdialogex.h>
#include <afxole.h>
#include <afxtabctrl.h>
#include "property_grid_style.h"
#include "dialog_style.h"
#include <filesystem>
#include "json_dialog.h"
#include "json_grid.h"
#include "settings_dialog.h"
#include "app_service.h"
#include "app_resources.h"
#include "tray_commands.h"
#include <algorithm>
#include <memory>
#include <cctype>


namespace squiz {
namespace {
CString resource_text(UINT id) { CString text; text.LoadString(id); return text; }
struct FieldText { const char* key; UINT label,description; };
const FieldText field_texts[]={
#define FIELD(key,label,description) {key,label,description},
#include "grid_fields.inc"
#undef FIELD
};
CString field_label(const std::string& key) {
    for (const auto& field:field_texts) if (key==field.key) return resource_text(field.label);
    auto label=key;
    if (!label.empty()) label[0]=static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
    return CString(wide(label).c_str());
}
CString field_description(const std::string& key) {
    for (const auto& field:field_texts) if (key==field.key) return resource_text(field.description);
    return resource_text(!key.empty() && key[0]=='[' ? IDS_FIELD_ITEM : IDS_FIELD_UNKNOWN);
}
CMFCPropertyGridProperty* make_property(const JsonGridNode& node,const CString& label={},const CString& description={}) {
    const auto display_label=label.IsEmpty()?field_label(node.name):label;
    const auto display_description=description.IsEmpty()?field_description(node.name):description;
    CMFCPropertyGridProperty* property{};
    if (!node.children.empty()) {
        property=new CMFCPropertyGridProperty(display_label);
        property->SetDescription(display_description);
        for (size_t i=0;i<node.children.size();++i) {
            const auto& child=node.children[i];
            if (node.name=="usage" && child.name=="["+std::to_string(i)+"]") {
                CString mount=dialog_string(IDS_MOUNT_LATEST);
                if (child.mount_number) mount.Format(dialog_string(IDS_MOUNT_NUMBER),wide(std::to_string(*child.mount_number)).c_str());
                else if (i) mount.Format(dialog_string(IDS_MOUNT_PREVIOUS),static_cast<unsigned>(i));
                auto* item=make_property(child,mount,dialog_string(IDS_MOUNT_DESCRIPTION));
                item->Expand(FALSE); property->AddSubItem(item);
            } else property->AddSubItem(make_property(child));
        }
    } else {
        property=new CMFCPropertyGridProperty(display_label,COleVariant(wide(json_grid_display_value(node)).c_str()),display_description);
        property->AllowEdit(FALSE);
    }
    return property;
}
constexpr UINT tear_off_message=WM_APP+42;
class JsonDialog;
bool detach_page(JsonDialog&,size_t,CPoint);
class ScanTabs final : public CMFCTabCtrl {
    int dragged_tab_=-1;
    CPoint drag_start_;
public:
    afx_msg void OnLButtonDown(UINT flags,CPoint point) {
        const int index=GetTabFromPoint(point);
        CMFCTabCtrl::OnLButtonDown(flags,point);
        dragged_tab_=index; drag_start_=point;
        if (dragged_tab_>=0 && GetCapture()!=this) SetCapture();
    }
    afx_msg void OnMouseMove(UINT flags,CPoint point) {
        if (dragged_tab_>=0 && (flags&MK_LBUTTON)) {
            CRect strip; GetTabsRect(strip);
            SetCursor(LoadCursor(nullptr,strip.PtInRect(point)?IDC_ARROW:IDC_SIZEALL));
            return; // MFC's hover tracking otherwise releases capture over the grid.
        }
        CMFCTabCtrl::OnMouseMove(flags,point);
    }
    afx_msg void OnLButtonUp(UINT flags,CPoint point) {
        const int index=dragged_tab_; const auto start=drag_start_; dragged_tab_=-1;
        CRect strip; GetTabsRect(strip);
        CMFCTabCtrl::OnLButtonUp(flags,point);
        if (GetCapture()==this) ReleaseCapture();
        if (index>=0 && !strip.PtInRect(point) &&
            (abs(point.x-start.x)>=GetSystemMetrics(SM_CXDRAG) || abs(point.y-start.y)>=GetSystemMetrics(SM_CYDRAG))) {
            ClientToScreen(&point);
            GetParent()->PostMessage(tear_off_message,index,MAKELPARAM(point.x,point.y));
        }
    }
    afx_msg void OnCaptureChanged(CWnd* window) { if (window!=this) dragged_tab_=-1; CMFCTabCtrl::OnCaptureChanged(window); }
    DECLARE_MESSAGE_MAP()
};
BEGIN_MESSAGE_MAP(ScanTabs,CMFCTabCtrl)
    ON_WM_LBUTTONDOWN()
    ON_WM_MOUSEMOVE()
    ON_WM_LBUTTONUP()
    ON_WM_CAPTURECHANGED()
END_MESSAGE_MAP()
class JsonDialog final : public CDialogEx {
    friend bool detach_page(JsonDialog&,size_t,CPoint);
    bool floating_;
    struct Page {
        std::string chip_id;
        std::unique_ptr<CMFCPropertyGridCtrl> grid;
        bool ltfs{};
    };
    // MFC tab metadata must be destroyed before the page CWnd objects.
    std::vector<Page> pages_;
    CImageList badge_images_;
    ScanTabs tabs_;
    HWND owner_;
    void update_title() {
        const int active=floating_?0:tabs_.GetActiveTab();
        if (active<0 || static_cast<size_t>(active)>=pages_.size()) return;
        CString title=dialog_string(IDS_SCAN_TITLE);
        if (floating_) title.Format(dialog_string(IDS_CM_TITLE),wide(pages_[active].chip_id).c_str());
        SetWindowText(title);
    }
public:
    explicit JsonDialog(HWND owner,bool floating=false)
        :CDialogEx(IDD_JSON_REPORT,owner ? CWnd::FromHandle(owner) : nullptr),floating_(floating),owner_(owner) {}
    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();
        ModifyStyleEx(0,WS_EX_APPWINDOW);
        initialize_dialog_style(*this,IDD_JSON_REPORT);
        if (floating_) { if (auto* menu=GetMenu()) { menu->DeleteMenu(0,MF_BYPOSITION); DrawMenuBar(); } CenterWindow(); return TRUE; }
        CRect area(0,0,1,1);
        if (!tabs_.Create(CMFCTabCtrl::STYLE_3D_VS2005,area,this,IDC_SCAN_TABS,CMFCTabCtrl::LOCATION_TOP)) { DestroyWindow(); return TRUE; }
        tabs_.SetFont(GetFont()); tabs_.AutoDestroyWindow(FALSE);
        tabs_.SetFlatFrame(TRUE); tabs_.SetDrawFrame(FALSE); tabs_.SetTabBorderSize(0);
        tabs_.HideSingleTab(FALSE); tabs_.EnableTabDocumentsMenu(TRUE);
        const UINT dpi=GetDpiForWindow(GetSafeHwnd());
        const int badge_width=MulDiv(32,dpi,96), badge_height=MulDiv(16,dpi,96);
        auto bitmap=static_cast<HBITMAP>(LoadImageW(AfxGetInstanceHandle(),MAKEINTRESOURCEW(IDB_LTFS_BADGE),IMAGE_BITMAP,badge_width,badge_height,LR_CREATEDIBSECTION));
        if (bitmap) {
            badge_images_.Create(badge_width,badge_height,ILC_COLOR32|ILC_MASK,1,1);
            badge_images_.Add(CBitmap::FromHandle(bitmap),RGB(255,0,255)); DeleteObject(bitmap);
            tabs_.SetImageList(badge_images_.GetSafeHandle());
        }
        layout(); CenterWindow(); return TRUE;
    }
    bool add_scan(const std::string& filename,const std::string& json) {
        const auto nodes=json_grid_nodes(json);
        const bool ltfs=json_grid_is_ltfs(nodes);
        const auto chip_id=std::filesystem::path(filename).stem().string();
        auto existing=std::find_if(pages_.begin(),pages_.end(),[&](const auto& page) { return page.chip_id==chip_id; });
        size_t index=static_cast<size_t>(existing-pages_.begin());
        if (existing==pages_.end()) {
            auto grid=std::make_unique<CMFCPropertyGridCtrl>(); CRect rect(0,0,1,1);
            if (!grid->Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER,rect,floating_?static_cast<CWnd*>(this):static_cast<CWnd*>(&tabs_),IDC_JSON_GRID)) return false;
            grid->SetFont(GetFont()); style_property_grid(*grid);
            pages_.push_back({chip_id,std::move(grid),ltfs});
            if (!floating_) tabs_.AddTab(pages_.back().grid.get(),wide(chip_id).c_str(),ltfs?0:static_cast<UINT>(-1),FALSE);
        }
        pages_[index].ltfs=ltfs;
        if (!floating_) tabs_.SetTabIcon(static_cast<int>(index),ltfs?0:static_cast<UINT>(-1));
        auto& grid=*pages_[index].grid; grid.SetRedraw(FALSE); grid.RemoveAll();
        try { for (const auto& node:nodes) grid.AddProperty(make_property(node)); }
        catch (...) { grid.SetRedraw(TRUE); throw; }
        grid.ExpandAll();
        // Keep sections open, but start every individual usage mount collapsed.
        for (int i=0;i<grid.GetPropertyCount();++i) {
            auto* section=grid.GetProperty(i);
            if (section->GetName()==field_label("usage")) for (int j=0;j<section->GetSubItemsCount();++j) section->GetSubItem(j)->Expand(FALSE);
        }
        if (grid.GetPropertyCount()) grid.SetCurSel(grid.GetProperty(0));
        if (!floating_) { tabs_.SetActiveTab(static_cast<int>(index)); tabs_.EnsureVisible(static_cast<int>(index)); }
        layout(); grid.SetRedraw(TRUE); grid.RedrawWindow(); update_title();
        ShowWindow(SW_SHOWNORMAL); return true;
    }
    size_t tab_count() const { return pages_.size(); }
    bool floating() const { return floating_; }
    bool has_chip(const std::string& id) const { return std::any_of(pages_.begin(),pages_.end(),[&](const auto& page) { return page.chip_id==id; }); }
    bool detach_chip(const std::string& id,CPoint point) {
        for (size_t i=0;i<pages_.size();++i) if (pages_[i].chip_id==id) return detach_page(*this,i,point);
        return false;
    }
    BOOL PreTranslateMessage(MSG* message) override {
        if (!floating_ && message->message==WM_KEYDOWN && message->wParam==VK_TAB && (GetKeyState(VK_CONTROL)&0x8000) && !pages_.empty()) {
            const int count=static_cast<int>(pages_.size());
            const int step=(GetKeyState(VK_SHIFT)&0x8000)?-1:1;
            const int next=(tabs_.GetActiveTab()+count+step)%count;
            tabs_.SetActiveTab(next); tabs_.EnsureVisible(next); pages_[next].grid->SetFocus(); return TRUE;
        }
        return CDialogEx::PreTranslateMessage(message);
    }
    void OnOK() override { DestroyWindow(); }
    void OnCancel() override { DestroyWindow(); }
    void PostNcDestroy() override {
        CDialogEx::PostNcDestroy();
        if (::IsWindow(owner_)) ::PostMessageW(owner_,json_windows_changed_message,0,0);
    }
    afx_msg void OnClose() { DestroyWindow(); }
    afx_msg void OnAbout() { show_about_dialog(GetSafeHwnd(),AfxGetInstanceHandle()); }
    afx_msg LRESULT OnTearOff(WPARAM index,LPARAM coordinates) {
        detach_page(*this,static_cast<size_t>(index),CPoint(static_cast<short>(LOWORD(coordinates)),static_cast<short>(HIWORD(coordinates)))); return 0;
    }
    afx_msg void OnDetach() { CPoint point; GetCursorPos(&point); if (!floating_) detach_page(*this,static_cast<size_t>(tabs_.GetActiveTab()),point); }
    afx_msg LRESULT OnTabChanged(WPARAM,LPARAM) {
        update_title(); const int active=floating_?0:tabs_.GetActiveTab();
        if (active>=0 && static_cast<size_t>(active)<pages_.size()) size_grid_name_column(*this,*pages_[active].grid);
        return 0;
    }
    afx_msg void OnSize(UINT type,int width,int height) { CDialogEx::OnSize(type,width,height); layout(); }
    void layout() {
        if (floating_) {
            if (!pages_.empty()) { layout_data_dialog(*this,*pages_[0].grid,IDCANCEL); size_grid_name_column(*this,*pages_[0].grid); }
            return;
        }
        if (!tabs_.GetSafeHwnd()) return;
        CRect metrics(0,0,50,12), spacing(0,0,7,7), client;
        MapDialogRect(&metrics); MapDialogRect(&spacing); GetClientRect(client);
        const int x=spacing.Width(),y=spacing.Height();
        const int top=std::max<int>(y,client.bottom-y-metrics.Height());
        if (auto* button=GetDlgItem(IDCANCEL)) button->MoveWindow(std::max<int>(x,client.right-x-metrics.Width()),top,metrics.Width(),metrics.Height());
        tabs_.MoveWindow(x,y,std::max(1,client.Width()-2*x),std::max(1,top-2*y)); tabs_.RecalcLayout();
        for (const auto& page:pages_) size_grid_name_column(*this,*page.grid);
    }
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* info) {
        CDialogEx::OnGetMinMaxInfo(info); const UINT dpi=GetDpiForWindow(GetSafeHwnd());
        info->ptMinTrackSize.x=MulDiv(390,dpi,96); info->ptMinTrackSize.y=MulDiv(360,dpi,96);
    }
    DECLARE_MESSAGE_MAP()
};
BEGIN_MESSAGE_MAP(JsonDialog,CDialogEx)
    ON_COMMAND(ID_SCAN_DETACH, &JsonDialog::OnDetach)
    ON_MESSAGE(tear_off_message, &JsonDialog::OnTearOff)
    ON_COMMAND(ID_HELP_ABOUT, &JsonDialog::OnAbout)
    ON_REGISTERED_MESSAGE(AFX_WM_CHANGE_ACTIVE_TAB, &JsonDialog::OnTabChanged)
    ON_WM_CLOSE()
    ON_WM_SIZE()
    ON_WM_GETMINMAXINFO()
END_MESSAGE_MAP()
class AboutDialog final : public CDialogEx {
    CMFCPropertyGridCtrl grid_;
public:
    explicit AboutDialog(HWND owner):CDialogEx(IDD_ABOUT,CWnd::FromHandle(owner)) {}
    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();
        SetWindowText(dialog_string(IDS_ABOUT_TITLE));
        initialize_dialog_style(*this,IDD_ABOUT);
        CRect area(0,0,1,1);
        if (!grid_.Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER,area,this,IDC_JSON_GRID)) { EndDialog(IDCANCEL); return TRUE; }
        grid_.SetFont(GetFont()); style_property_grid(grid_);
        for (const auto& node:std::vector<JsonGridNode>{
            {"name","LTO Squiz",{},{}},
            {"copyright","Copyright (c) 2026 GazillaByte",{},{}},
            {"builddate",__DATE__ " " __TIME__,{},{}},
            {"sourceurl","https://github.com/gazillabyte/lto-squiz",{},{}}}) grid_.AddProperty(make_property(node));
        layout_data_dialog(*this,grid_,IDCANCEL);
        size_grid_name_column(*this,grid_);
        grid_.SetCurSel(grid_.GetProperty(0));
        CenterWindow(); return TRUE;
    }
};
std::vector<std::unique_ptr<JsonDialog>> scan_windows;
bool detach_page(JsonDialog& source,size_t index,CPoint point) {
    if (source.floating_ || index>=source.pages_.size()) return false;
    auto dialog=std::make_unique<JsonDialog>(source.owner_,true);
    if (!dialog->Create(IDD_JSON_REPORT,source.owner_?CWnd::FromHandle(source.owner_):nullptr)) return false;
    // A null MFC parent otherwise falls back to the active results window.
    // Detached windows must belong to the tray (or be unowned in previews),
    // so closing an empty tab host cannot also destroy its detached dialogs.
    ::SetWindowLongPtrW(dialog->GetSafeHwnd(),GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(source.owner_));
    dialog->pages_.reserve(1); scan_windows.reserve(scan_windows.size()+1);
    auto page=std::move(source.pages_[index]);
    source.pages_.erase(source.pages_.begin()+index);
    source.tabs_.RemoveTab(static_cast<int>(index));
    page.grid->SetParent(dialog.get());
    // The original dialog owns its resource font and can now be destroyed.
    page.grid->SetFont(dialog->GetFont()); page.grid->ShowWindow(SW_SHOW);
    dialog->pages_.push_back(std::move(page)); dialog->layout(); dialog->update_title();
    CRect rect; dialog->GetWindowRect(rect);
    MONITORINFO monitor{sizeof(monitor)}; GetMonitorInfo(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&monitor);
    const int left=std::clamp<int>(point.x,monitor.rcWork.left,std::max<int>(monitor.rcWork.left,monitor.rcWork.right-rect.Width()));
    const int top=std::clamp<int>(point.y,monitor.rcWork.top,std::max<int>(monitor.rcWork.top,monitor.rcWork.bottom-rect.Height()));
    dialog->SetWindowPos(nullptr,left,top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_SHOWWINDOW);
    scan_windows.push_back(std::move(dialog));
    if (source.pages_.empty()) source.DestroyWindow();
    else { source.layout(); source.update_title(); }
    return true;
}
}
void show_about_dialog(HWND owner,HINSTANCE instance) {
    if (initialize_dialog_support(instance)) { AboutDialog dialog(owner); dialog.DoModal(); }
}
void collect_closed_json_windows() {
    scan_windows.erase(std::remove_if(scan_windows.begin(),scan_windows.end(),[](const auto& window) { return !::IsWindow(window->GetSafeHwnd()); }),scan_windows.end());
}
size_t json_window_count() { collect_closed_json_windows(); return scan_windows.size(); }
size_t json_tab_count() { collect_closed_json_windows(); size_t count=0; for (const auto& window:scan_windows) count+=window->tab_count(); return count; }
bool detach_json_tab(const std::string& chip_id,POINT point) {
    collect_closed_json_windows();
    for (const auto& window:scan_windows) if (!window->floating() && window->has_chip(chip_id)) return window->detach_chip(chip_id,CPoint(point));
    return false;
}
bool show_json_window(HWND owner,HINSTANCE instance,const std::string& filename,const std::string& json) {
    if (!initialize_dialog_support(instance)) return false;
    collect_closed_json_windows();
    try {
        const auto chip_id=std::filesystem::path(filename).stem().string();
        for (const auto& window:scan_windows) if (window->has_chip(chip_id)) return window->add_scan(filename,json);
        for (const auto& window:scan_windows) if (!window->floating()) return window->add_scan(filename,json);
        auto dialog=std::make_unique<JsonDialog>(owner);
        if (!dialog->Create(IDD_JSON_REPORT,owner?CWnd::FromHandle(owner):nullptr) || !::IsWindow(dialog->GetSafeHwnd())) return false;
        ::SetWindowLongPtrW(dialog->GetSafeHwnd(),GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(owner));
        if (!dialog->add_scan(filename,json)) return false;
        scan_windows.push_back(std::move(dialog)); return true;
    } catch (CException* e) { e->Delete(); return false; }
    catch (...) { return false; }
}
void close_all_json_windows() {
    for (const auto& window:scan_windows) if (::IsWindow(window->GetSafeHwnd())) window->DestroyWindow();
    scan_windows.clear();
}
bool translate_json_window_message(MSG* message) {
    for (const auto& dialog:scan_windows) {
        const auto window=dialog->GetSafeHwnd();
        if (window && (message->hwnd==window || ::IsChild(window,message->hwnd))) return dialog->PreTranslateMessage(message)!=FALSE;
    }
    return false;
}
}
