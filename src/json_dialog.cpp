// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/json_dialog.cpp
 * @brief Manage modeless tabbed and detached cartridge-detail windows.
 * @details Owns property-grid controls, localized field descriptions, manufacturer artwork and LTFS tab markers. Tabs can detach without destroying the empty host; progress remains with the host. Window tracking supports close-all and orderly application shutdown while retaining completed reports during refresh.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <afxwin.h>
#include <afxdialogex.h>
#include <afxole.h>
#include <afxtabctrl.h>
#include "property_grid_style.h"
#include "dialog_style.h"
#include <filesystem>
#include <map>
#include "json_dialog.h"
#include <squiz/report.hpp>
#include "json_grid.h"
#include "manufacturer_icons.h"
#include "settings_dialog.h"
#include "app_service.h"
#include "app_resources.h"
#include "menu_icons.h"
#include "tray_commands.h"
#include <algorithm>
#include <memory>
#include <cctype>
#include <uxtheme.h>
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")


namespace squiz {
COLORREF scan_stage_colour(ScanStage stage) {
    switch (stage) {
    case ScanStage::reading: return RGB(0,120,215);
    case ScanStage::decoding: return RGB(135,70,180);
    case ScanStage::saving: return RGB(0,135,125);
    case ScanStage::uploading: return RGB(210,100,0);
    case ScanStage::waiting_for_server: return RGB(160,80,0);
    case ScanStage::callback: return RGB(80,85,190);
    case ScanStage::complete: return RGB(20,140,70);
    case ScanStage::complete_with_errors: return RGB(180,125,0);
    case ScanStage::failed: return RGB(200,45,45);
    }
    return GetSysColor(COLOR_HIGHLIGHT);
}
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
        if (node.name=="manufacturer" || node.name=="servowritermanufacturer" || node.name=="initializingmanufacturer")
            property=new ManufacturerProperty(display_label,wide(json_grid_display_value(node)).c_str(),display_description,manufacturer_icon_id(node.value));
        else property=new CMFCPropertyGridProperty(display_label,COleVariant(wide(json_grid_display_value(node)).c_str()),display_description);
        property->AllowEdit(FALSE);
    }
    return property;
}
constexpr UINT tear_off_message=WM_APP+42;
struct QuietTabSelection {
    BOOL previous=CMFCTabCtrl::m_bEnableActivate;
    QuietTabSelection() { CMFCTabCtrl::m_bEnableActivate=FALSE; }
    ~QuietTabSelection() { CMFCTabCtrl::m_bEnableActivate=previous; }
};
class JsonDialog;
bool detach_page(JsonDialog&,size_t,CPoint);
class ScanTabs final : public CMFCTabCtrl {
    HWND dragged_tab_{};
    CPoint drag_start_;
public:
    void OnShowTabDocumentsMenu(CPoint point) override;
    afx_msg void OnLButtonDown(UINT flags,CPoint point) {
        const int index=GetTabFromPoint(point);
        const HWND grid=index>=0?GetTabWnd(index)->GetSafeHwnd():nullptr;
        CMFCTabCtrl::OnLButtonDown(flags,point);
        dragged_tab_=grid; drag_start_=point;
        if (dragged_tab_ && GetCapture()!=this) SetCapture();
    }
    afx_msg void OnMouseMove(UINT flags,CPoint point) {
        if (dragged_tab_ && (flags&MK_LBUTTON)) {
            CRect strip; GetTabsRect(strip);
            SetCursor(LoadCursor(nullptr,strip.PtInRect(point)?IDC_ARROW:IDC_SIZEALL));
            return; // MFC's hover tracking otherwise releases capture over the grid.
        }
        CMFCTabCtrl::OnMouseMove(flags,point);
    }
    afx_msg void OnLButtonUp(UINT flags,CPoint point) {
        const HWND grid=dragged_tab_; const auto start=drag_start_; dragged_tab_=nullptr;
        CRect strip; GetTabsRect(strip);
        CMFCTabCtrl::OnLButtonUp(flags,point);
        if (GetCapture()==this) ReleaseCapture();
        if (grid && !strip.PtInRect(point) &&
            (abs(point.x-start.x)>=GetSystemMetrics(SM_CXDRAG) || abs(point.y-start.y)>=GetSystemMetrics(SM_CYDRAG))) {
            ClientToScreen(&point);
            GetParent()->PostMessage(tear_off_message,reinterpret_cast<WPARAM>(grid),MAKELPARAM(point.x,point.y));
        }
    }
    afx_msg void OnCaptureChanged(CWnd* window) { if (window!=this) dragged_tab_=nullptr; CMFCTabCtrl::OnCaptureChanged(window); }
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
    friend class ScanTabs;
    bool floating_;
    bool moving_{},over_strip_{};
    CRect move_origin_;
    JsonDialog* dock_target(CPoint point);
    void dock(CPoint point);
    struct Page {
        std::string chip_id;
        std::unique_ptr<CMFCPropertyGridCtrl> grid;
        bool ltfs{};
        UINT manufacturer_icon{IDI_MFR_UNKNOWN};
        bool has_report{};
        bool previous_report{};
        ScanProgress progress{0,ScanStage::complete,100,{}};
        unsigned generation{};
    };
    // MFC tab metadata must be destroyed before the page CWnd objects.
    std::vector<Page> pages_;
    struct Activity { std::string chip_id; ScanProgress progress; bool has_report{},previous_report{}; };
    std::optional<Activity> activity_;
    CImageList badge_images_;
    ScanTabs tabs_;
    MenuIcons menu_icons_;
    HWND owner_;
    bool compact_{};
    int expanded_height_{};
    // MFC promotes overflowing tabs automatically. A page's grid remains
    // stable even when the visual order changes during tab activation.
    int tab_index(const Page& page) const {
        return tabs_.GetTabFromHwnd(page.grid->GetSafeHwnd());
    }
    int page_index(int tab) const {
        if (tab<0 || tab>=tabs_.GetTabsNum()) return -1;
        const auto* grid=tabs_.GetTabWnd(tab);
        for (size_t i=0;i<pages_.size();++i)
            if (pages_[i].grid.get()==grid) return static_cast<int>(i);
        return -1;
    }
    void promote(const Page& page) {
        tabs_.SetActiveTab(tab_index(page));
        const int index=tab_index(page);
        if (index>0) tabs_.MoveTab(index,0);
        tabs_.SetActiveTab(0);
        layout();
        refresh_progress();
        page.grid->SetFocus();
    }
    void refresh_progress() {
        if (floating_) return; // Progress belongs to the tab host, never a torn page.
        const int active=page_index(tabs_.GetActiveTab());
        if (!activity_ && (active<0 || static_cast<size_t>(active)>=pages_.size())) return;
        const auto* page=active>=0 && static_cast<size_t>(active)<pages_.size()?&pages_[active]:nullptr;
        const auto& progress=activity_?activity_->progress:page->progress;
        const bool previous_report=activity_?activity_->previous_report:page->previous_report;
        const bool has_report=activity_?activity_->has_report:page->has_report;
        UINT label=IDS_SCAN_READING;
        switch (progress.stage) {
        case ScanStage::reading: label=IDS_SCAN_READING; break;
        case ScanStage::decoding: label=IDS_SCAN_DECODING; break;
        case ScanStage::saving: label=IDS_SCAN_SAVING; break;
        case ScanStage::uploading: label=IDS_SCAN_UPLOADING; break;
        case ScanStage::waiting_for_server: label=IDS_SCAN_WAITING; break;
        case ScanStage::callback: label=IDS_SCAN_CALLBACK; break;
        case ScanStage::complete: label=IDS_SCAN_COMPLETE; break;
        case ScanStage::complete_with_errors: label=IDS_SCAN_DELIVERY_ERROR; break;
        case ScanStage::failed: label=IDS_SCAN_FAILED; break;
        }
        if(!activity_ && !progress.sequence && has_report)label=IDS_SAVED_REPORT;
        CString status=dialog_string(label);
        if (activity_) status=CString(wide(activity_->chip_id).c_str())+L": "+status;
        if (progress.percent>=0 && progress.stage==ScanStage::uploading) {
            CString percent; percent.Format(L" %d%%",std::clamp(progress.percent,0,100)); status+=percent;
        }
        if (previous_report) status+=L" "+dialog_string(IDS_SCAN_PREVIOUS);
        else if (!has_report && progress.stage==ScanStage::reading) status+=L" "+dialog_string(IDS_SCAN_NO_DATA);
        CString visible=status;
        if (!progress.detail.empty()) { CString extra(progress.detail.c_str()); extra.Replace(L"\r",L""); extra.Replace(L"\n",L" | "); visible+=L" "+extra; }
        SetDlgItemText(IDC_SCAN_STATUS,visible);
        if (auto* bar=GetDlgItem(IDC_SCAN_PROGRESS)) {
            const bool terminal=progress.stage==ScanStage::complete || progress.stage==ScanStage::complete_with_errors || progress.stage==ScanStage::failed;
            const bool marquee=!terminal && progress.percent<0;
            bar->SendMessage(PBM_SETMARQUEE,FALSE,0);
            bar->ModifyStyle(marquee?0:PBS_MARQUEE,marquee?PBS_MARQUEE:0);
            bar->SendMessage(PBM_SETRANGE32,0,100);
            bar->SendMessage(PBM_SETSTATE,progress.stage==ScanStage::failed?PBST_ERROR:progress.stage==ScanStage::complete_with_errors?PBST_PAUSED:PBST_NORMAL);
            HIGHCONTRASTW contrast{sizeof(contrast)};
            const bool high_contrast=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0) && (contrast.dwFlags&HCF_HIGHCONTRASTON);
            bar->SendMessage(PBM_SETBARCOLOR,0,high_contrast?GetSysColor(COLOR_HIGHLIGHT):scan_stage_colour(progress.stage));
            if (marquee) bar->SendMessage(PBM_SETMARQUEE,TRUE,40);
            else bar->SendMessage(PBM_SETPOS,terminal?100:std::clamp(progress.percent,0,100));
        }
        // Keep detailed transport results and callback replies available even
        // when the compact footer is truncated. This is UI state, never JSON.
        CString detail=status;
        if (!progress.detail.empty()) detail+=L"\r\n"+CString(progress.detail.c_str());
        update_title();
        if(progress_tip_.GetSafeHwnd() && detail!=progress_detail_){
            progress_detail_=detail;
            auto tool=status_tool();
            progress_tip_.SendMessage(TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tool));
        }
    }
    CString progress_detail_;
    CToolTipCtrl progress_tip_;
    /// Subclass the static directly so hover also works in a nested dialog loop.
    TOOLINFOW status_tool(){
        TOOLINFOW tool{sizeof(tool)};
        tool.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
        tool.hwnd=GetSafeHwnd();
        tool.uId=reinterpret_cast<UINT_PTR>(GetDlgItem(IDC_SCAN_STATUS)->GetSafeHwnd());
        tool.lpszText=const_cast<LPWSTR>(progress_detail_.GetString());
        return tool;
    }
    void update_title() {
        const int active=floating_?0:page_index(tabs_.GetActiveTab());
        if (active<0 || static_cast<size_t>(active)>=pages_.size()) return;
        CString title=dialog_string(IDS_SCAN_TITLE);
        if (floating_) title.Format(dialog_string(IDS_CM_TITLE),wide(pages_[active].chip_id).c_str());
        SetWindowText(title);
        if (floating_) {
            const UINT dpi=GetDpiForWindow(GetSafeHwnd());
            for (const auto large:{false,true}) {
                const auto icon=static_cast<HICON>(LoadImageW(AfxGetInstanceHandle(),MAKEINTRESOURCEW(pages_[active].manufacturer_icon),IMAGE_ICON,
                    GetSystemMetricsForDpi(large?SM_CXICON:SM_CXSMICON,dpi),GetSystemMetricsForDpi(large?SM_CYICON:SM_CYSMICON,dpi),LR_SHARED));
                if (icon) SetIcon(icon,large);
            }
        }
    }
public:
    explicit JsonDialog(HWND owner,bool floating=false)
        :CDialogEx(IDD_JSON_REPORT,owner ? CWnd::FromHandle(owner) : nullptr),floating_(floating),owner_(owner) {}
    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();
        ModifyStyleEx(0,WS_EX_APPWINDOW);
        initialize_dialog_style(*this,IDD_JSON_REPORT);
        menu_icons_.initialize(GetSafeHwnd());
        if(auto* bar=GetMenu()){
            const auto menu=bar->GetSafeHmenu();
            menu_icons_.set(menu,0,MenuGlyph::view,true);
            menu_icons_.set(menu,1,MenuGlyph::options,true);
            menu_icons_.set(menu,2,MenuGlyph::help,true);
            menu_icons_.set(::GetSubMenu(menu,0),ID_SCAN_DETACH,MenuGlyph::detach);
            menu_icons_.set(::GetSubMenu(menu,1),ID_OPTIONS_FIND_SCANNER,MenuGlyph::find);
            menu_icons_.set(::GetSubMenu(menu,1),ID_OPTIONS_CM_UPDATES,MenuGlyph::update);
            menu_icons_.set(::GetSubMenu(menu,2),ID_HELP_ABOUT,MenuGlyph::about);
            DrawMenuBar();
        }
        // The themed Windows progress renderer ignores custom bar colours.
        // Keep the native control, but let it honour our operation palette.
        if (auto* bar=GetDlgItem(IDC_SCAN_PROGRESS)) SetWindowTheme(bar->GetSafeHwnd(),L"",L"");
        if(!floating_ && progress_tip_.Create(this,TTS_ALWAYSTIP|TTS_NOPREFIX|TTS_BALLOON)){
            progress_tip_.SetMaxTipWidth(MulDiv(460,GetDpiForWindow(GetSafeHwnd()),96));
            progress_tip_.SetDelayTime(TTDT_INITIAL,400);
            progress_tip_.SetDelayTime(TTDT_AUTOPOP,30000);
            auto tool=status_tool();
            progress_tip_.SendMessage(TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));
            progress_tip_.Activate(TRUE);
        }
        if (floating_) {
            if (auto* menu=GetMenu()) { menu->DeleteMenu(0,MF_BYPOSITION); DrawMenuBar(); }
            GetDlgItem(IDC_SCAN_PROGRESS)->ShowWindow(SW_HIDE);
            GetDlgItem(IDC_SCAN_STATUS)->ShowWindow(SW_HIDE);
            CenterWindow(); return FALSE;
        }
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
        // Modeless background scans must not focus the default Close button.
        layout(); CenterWindow(); return FALSE;
    }
    bool add_scan(const std::string& filename,const std::string& json,bool select=true,bool pending=false) {
        const QuietTabSelection quiet;
        const auto nodes=pending?std::vector<JsonGridNode>{}:json_grid_nodes(json);
        const bool ltfs=json_grid_is_ltfs(nodes);
        const auto chip_id=std::filesystem::u8path(filename).stem().u8string();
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
        pages_[index].generation=json_grid_generation(nodes);
        pages_[index].manufacturer_icon=tape_manufacturer_icon_id(nodes);
        pages_[index].has_report=!pending;
        pages_[index].previous_report=false;
        if (!floating_) tabs_.SetTabIcon(tab_index(pages_[index]),ltfs?0:static_cast<UINT>(-1));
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
        if (!floating_ && select) tabs_.SetActiveTab(tab_index(pages_[index]));
        layout(); grid.SetRedraw(TRUE); grid.RedrawWindow(); update_title();
        refresh_progress(); ShowWindow(SW_SHOWNOACTIVATE); return true;
    }
    bool begin_scan(const std::string& id,uint64_t sequence) {
        const QuietTabSelection quiet;
        const bool existed=has_chip(id);
        if (!existed && !add_scan(id+report_file_extension,{},true,true)) return false;
        for (auto& page:pages_) if (page.chip_id==id) {
            if (!existed) page.has_report=false;
            page.previous_report=page.has_report;
            page.progress={sequence,ScanStage::reading,-1,{}};
            if (!floating_) tabs_.SetActiveTab(tab_index(page));
            refresh_progress(); ShowWindow(SW_SHOWNOACTIVATE); return true;
        }
        return false;
    }
    bool update_scan(const std::string& id,const ScanProgress& progress) {
        for (auto& page:pages_) if (page.chip_id==id && page.progress.sequence==progress.sequence) {
            const auto stage=page.progress.stage;
            if (stage==ScanStage::complete || stage==ScanStage::complete_with_errors || stage==ScanStage::failed) return false;
            page.progress=progress; refresh_progress(); return true;
        }
        return false;
    }
    bool set_report(const std::string& id,uint64_t sequence,const std::string& json) {
        for (const auto& page:pages_) if (page.chip_id==id && page.progress.sequence==sequence)
            return add_scan(id+report_file_extension,json,false);
        return false;
    }
    bool has_report(const std::string& id) const {
        for (const auto& page:pages_) if (page.chip_id==id) return page.has_report;
        return false;
    }
    void start_activity(const std::string& id,uint64_t sequence,bool previous) {
        activity_=Activity{id,{sequence,ScanStage::reading,-1,{}},previous,previous};
        refresh_progress(); ShowWindow(SW_SHOWNOACTIVATE); layout();
    }
    bool update_activity(const std::string& id,const ScanProgress& progress) {
        if (!activity_ || activity_->chip_id!=id || activity_->progress.sequence!=progress.sequence) return false;
        const auto stage=activity_->progress.stage;
        if (stage==ScanStage::complete || stage==ScanStage::complete_with_errors || stage==ScanStage::failed) return false;
        activity_->progress=progress; refresh_progress(); return true;
    }
    bool activity_saved(const std::string& id,uint64_t sequence) {
        if (activity_ && activity_->chip_id==id && activity_->progress.sequence==sequence) {
            activity_->has_report=true; activity_->previous_report=false; refresh_progress(); return true;
        }
        return false;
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
            tabs_.SetActiveTab(next); tabs_.GetTabWnd(tabs_.GetActiveTab())->SetFocus(); refresh_progress(); return TRUE;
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
    bool offer_enable_{};
    void refresh_cm_menu(CMenu* menu) {
        if(!menu || menu->GetMenuState(ID_OPTIONS_CM_UPDATES,MF_BYCOMMAND)==UINT(-1))return;
        const bool available=::IsWindow(owner_)!=FALSE;
        const bool enabled=available && ::SendMessageW(owner_,query_cm_updates_message,0,0)!=0;
        offer_enable_=available && !enabled;
        CString label=dialog_string(enabled?IDS_CM_DISABLE:IDS_CM_ENABLE);
        MENUITEMINFOW text{sizeof(text)};
        text.fMask=MIIM_STRING;text.dwTypeData=label.GetBuffer();
        ::SetMenuItemInfoW(menu->GetSafeHmenu(),ID_OPTIONS_CM_UPDATES,FALSE,&text);
        label.ReleaseBuffer();
        menu->EnableMenuItem(ID_OPTIONS_CM_UPDATES,MF_BYCOMMAND|(available?MF_ENABLED:MF_GRAYED));
    }
    afx_msg void OnFindScanner() {
        if(::IsWindow(owner_))::PostMessageW(owner_,find_scanner_message,0,0);
    }
    afx_msg void OnCmUpdates() {
        if(::IsWindow(owner_))::SendMessageW(owner_,set_cm_updates_message,offer_enable_?1:0,0);
        refresh_cm_menu(GetMenu());
    }
    afx_msg void OnInitMenuPopup(CMenu* menu,UINT index,BOOL system) {
        CDialogEx::OnInitMenuPopup(menu,index,system);
        if(!system)refresh_cm_menu(menu);
    }
    afx_msg LRESULT OnTearOff(WPARAM grid,LPARAM coordinates) {
        const int index=page_index(tabs_.GetTabFromHwnd(reinterpret_cast<HWND>(grid)));
        detach_page(*this,static_cast<size_t>(index),CPoint(static_cast<short>(LOWORD(coordinates)),static_cast<short>(HIWORD(coordinates)))); return 0;
    }
    afx_msg void OnDetach() { CPoint point; GetCursorPos(&point); if (!floating_) detach_page(*this,static_cast<size_t>(page_index(tabs_.GetActiveTab())),point); }
    afx_msg LRESULT OnTabChanged(WPARAM,LPARAM) {
        update_title(); const int active=floating_?0:page_index(tabs_.GetActiveTab());
        if (active>=0 && static_cast<size_t>(active)<pages_.size()) size_grid_name_column(*this,*pages_[active].grid);
        refresh_progress();
        return 0;
    }
    afx_msg LRESULT OnEnterMove(WPARAM,LPARAM) {
        moving_=over_strip_=false;
        GetWindowRect(move_origin_);
        return Default();
    }
    afx_msg void OnMoving(UINT side,LPRECT rect) {
        CDialogEx::OnMoving(side,rect);
        if (!floating_) return;
        moving_=true;
        CPoint point;
        const bool over=::GetCursorPos(&point) && dock_target(point);
        if (over!=over_strip_) {
            over_strip_=over;
            if (over) SetWindowText(dialog_string(IDS_RETURN_TO_TABS));
            else update_title();
        }
    }
    afx_msg LRESULT OnExitMove(WPARAM,LPARAM) {
        const auto result=Default();
        if (!moving_) return result;
        moving_=false;
        if (over_strip_) update_title();
        CRect end; GetWindowRect(end);
        CPoint point;
        // Escape restores the initial rectangle. Wait until Windows has
        // finished moving the frame before transferring its child grid.
        if (end!=move_origin_ && ::GetCursorPos(&point) && dock_target(point))
            PostMessage(json_dock_message,point.x,point.y);
        return result;
    }
    afx_msg LRESULT OnDock(WPARAM x,LPARAM y) {
        dock(CPoint(static_cast<int>(x),static_cast<int>(y)));
        return 0;
    }
    afx_msg void OnSize(UINT type,int width,int height) { CDialogEx::OnSize(type,width,height); layout(); }
    void layout() {
        if (floating_) {
            if (!pages_.empty()) { layout_data_dialog(*this,*pages_[0].grid,IDCANCEL); size_grid_name_column(*this,*pages_[0].grid); }
            return;
        }
        if (!tabs_.GetSafeHwnd()) return;
        CRect metrics(0,0,50,12), spacing(0,0,7,7), footer_gap(0,0,3,3), client, window;
        MapDialogRect(&metrics); MapDialogRect(&spacing); MapDialogRect(&footer_gap);
        GetClientRect(client); GetWindowRect(window);
        const int x=spacing.Width(),y=spacing.Height(),gap=footer_gap.Height();
        if (pages_.empty() && !compact_ && IsWindowVisible()) {
            expanded_height_=window.Height(); compact_=true;
            CRect strip; tabs_.GetTabsRect(strip);
            const int height=y+layout_resize_grip(*this,y)+std::max(metrics.Height(),strip.Height())+2*gap+2*metrics.Height()+window.Height()-client.Height();
            SetWindowPos(nullptr,0,0,window.Width(),height,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            GetClientRect(client);
        } else if (!pages_.empty() && compact_) {
            compact_=false;
            SetWindowPos(nullptr,0,0,window.Width(),expanded_height_,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            GetClientRect(client);
        }
        const int top=std::max<int>(y,client.bottom-layout_resize_grip(*this,y)-metrics.Height());
        const int button_left=std::max<int>(x,client.right-x-metrics.Width());
        const int footer_width=std::max(1,button_left-gap-x);
        if (auto* button=GetDlgItem(IDCANCEL)) button->MoveWindow(button_left,top,metrics.Width(),metrics.Height());
        const int status_top=std::max(y,top-metrics.Height()-gap);
        if (auto* status=GetDlgItem(IDC_SCAN_STATUS)) status->MoveWindow(x,status_top,std::max(1,client.Width()-2*x),metrics.Height());
        if (auto* progress=GetDlgItem(IDC_SCAN_PROGRESS)) progress->MoveWindow(x,top,footer_width,metrics.Height());
        tabs_.MoveWindow(x,y,std::max(1,client.Width()-2*x),std::max(1,status_top-y-gap)); tabs_.RecalcLayout();
        for (const auto& page:pages_) size_grid_name_column(*this,*page.grid);
    }
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* info) {
        CDialogEx::OnGetMinMaxInfo(info); const UINT dpi=GetDpiForWindow(GetSafeHwnd());
        info->ptMinTrackSize.x=MulDiv(390,dpi,96); info->ptMinTrackSize.y=MulDiv(!floating_ && pages_.empty()?130:360,dpi,96);
    }
    DECLARE_MESSAGE_MAP()
};
BEGIN_MESSAGE_MAP(JsonDialog,CDialogEx)
    ON_MESSAGE(WM_ENTERSIZEMOVE, &JsonDialog::OnEnterMove)
    ON_WM_MOVING()
    ON_MESSAGE(WM_EXITSIZEMOVE, &JsonDialog::OnExitMove)
    ON_MESSAGE(json_dock_message, &JsonDialog::OnDock)
    ON_COMMAND(ID_SCAN_DETACH, &JsonDialog::OnDetach)
    ON_MESSAGE(tear_off_message, &JsonDialog::OnTearOff)
    ON_COMMAND(ID_HELP_ABOUT, &JsonDialog::OnAbout)
    ON_COMMAND(ID_OPTIONS_FIND_SCANNER, &JsonDialog::OnFindScanner)
    ON_COMMAND(ID_OPTIONS_CM_UPDATES, &JsonDialog::OnCmUpdates)
    ON_WM_INITMENUPOPUP()
    ON_REGISTERED_MESSAGE(AFX_WM_CHANGE_ACTIVE_TAB, &JsonDialog::OnTabChanged)
    ON_WM_CLOSE()
    ON_WM_SIZE()
    ON_WM_GETMINMAXINFO()
END_MESSAGE_MAP()
void ScanTabs::OnShowTabDocumentsMenu(CPoint point) {
    auto& host=*static_cast<JsonDialog*>(GetParent());
    // TrackPopupMenu pumps messages, so snapshot IDs rather than page pointers.
    std::map<unsigned,std::vector<std::string>> groups;
    for (const auto& page:host.pages_) groups[page.generation].push_back(page.chip_id);
    CMenu menu;
    if (groups.empty() || !menu.CreatePopupMenu()) return;
    std::vector<std::string> commands;
    const int active=host.page_index(GetActiveTab());
    for (auto& [generation,ids]:groups) {
        CMenu submenu;
        if (!submenu.CreatePopupMenu()) return;
        std::sort(ids.begin(),ids.end());
        for (const auto& id:ids) {
            CString label(wide(id).c_str());
            label.Replace(L"&",L"&&");
            commands.push_back(id);
            const bool checked=active>=0 && host.pages_[active].chip_id==id;
            if (!submenu.AppendMenu(MF_STRING|(checked?MF_CHECKED:0),commands.size(),label)) return;
            host.menu_icons_.last(submenu.GetSafeHmenu(),MenuGlyph::chip);
        }
        CString title;
        if (generation) title.Format(L"LTO-%u",generation);
        else title=dialog_string(IDS_GENERATION_UNKNOWN);
        if (!menu.AppendMenu(MF_POPUP,reinterpret_cast<UINT_PTR>(submenu.GetSafeHmenu()),title)) return;
        host.menu_icons_.last(menu.GetSafeHmenu(),MenuGlyph::inventory);
        submenu.Detach(); // The parent menu owns the submenu.
    }
    const UINT command=::TrackPopupMenu(menu.GetSafeHmenu(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
        point.x,point.y,0,host.GetSafeHwnd(),nullptr);
    if (!command || command>commands.size() || !GetSafeHwnd()) return;
    for (const auto& page:host.pages_) if (page.chip_id==commands[command-1]) {
        host.promote(page);
        break;
    }
}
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
JsonDialog* JsonDialog::dock_target(CPoint point) {
    if (!floating_ || pages_.size()!=1) return nullptr;
    for (const auto& host:scan_windows) {
        if (host->floating_ || !host->GetSafeHwnd() || !host->IsWindowVisible() || host->IsIconic()) continue;
        CRect area,strip;
        host->tabs_.GetClientRect(area);
        host->tabs_.GetTabsRect(strip);
        if (!host->pages_.empty()) area.bottom=strip.bottom;
        host->tabs_.ClientToScreen(area);
        if (area.PtInRect(point) && !host->has_chip(pages_.front().chip_id)) return host.get();
    }
    return nullptr;
}
void JsonDialog::dock(CPoint point) {
    auto* host=dock_target(point);
    if (!host) return;
    host->pages_.reserve(host->pages_.size()+1);
    auto& grid=*pages_.front().grid;
    if (!grid.SetParent(&host->tabs_)) return;
    grid.SetFont(host->GetFont());
    host->pages_.push_back(std::move(pages_.front()));
    pages_.clear();
    const auto& page=host->pages_.back();
    host->tabs_.AddTab(&grid,wide(page.chip_id).c_str(),page.ltfs?0:static_cast<UINT>(-1),FALSE);
    host->layout();
    host->SetForegroundWindow();
    host->promote(page);
    DestroyWindow();
}
bool detach_page(JsonDialog& source,size_t index,CPoint point) {
    if (source.floating_ || index>=source.pages_.size()) return false;
    const int tab=source.tab_index(source.pages_[index]);
    if (tab<0) return false;
    auto dialog=std::make_unique<JsonDialog>(source.owner_,true);
    if (!dialog->Create(IDD_JSON_REPORT,source.owner_?CWnd::FromHandle(source.owner_):nullptr)) return false;
    // A null MFC parent otherwise falls back to the active results window.
    // Detached windows must belong to the tray (or be unowned in previews),
    // so closing an empty tab host cannot also destroy its detached dialogs.
    ::SetWindowLongPtrW(dialog->GetSafeHwnd(),GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(source.owner_));
    dialog->pages_.reserve(1); scan_windows.reserve(scan_windows.size()+1);
    auto page=std::move(source.pages_[index]);
    if (!source.activity_) source.activity_=JsonDialog::Activity{page.chip_id,page.progress,page.has_report,page.previous_report};
    source.pages_.erase(source.pages_.begin()+index);
    source.tabs_.RemoveTab(tab);
    page.grid->SetParent(dialog.get());
    // The original dialog owns its resource font and can now be destroyed.
    page.grid->SetFont(dialog->GetFont()); page.grid->ShowWindow(SW_SHOW);
    dialog->pages_.push_back(std::move(page)); dialog->layout(); dialog->update_title(); dialog->refresh_progress();
    CRect rect; dialog->GetWindowRect(rect);
    MONITORINFO monitor{sizeof(monitor)}; GetMonitorInfo(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&monitor);
    const int left=std::clamp<int>(point.x,monitor.rcWork.left,std::max<int>(monitor.rcWork.left,monitor.rcWork.right-rect.Width()));
    const int top=std::clamp<int>(point.y,monitor.rcWork.top,std::max<int>(monitor.rcWork.top,monitor.rcWork.bottom-rect.Height()));
    dialog->SetWindowPos(nullptr,left,top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_SHOWWINDOW);
    scan_windows.push_back(std::move(dialog));
    source.layout(); source.update_title(); source.refresh_progress();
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
        const auto chip_id=std::filesystem::u8path(filename).stem().u8string();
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
void activate_json_window(const std::string& filename){
    const auto id=std::filesystem::u8path(filename).stem().u8string();
    for(const auto& window:scan_windows)if(window->has_chip(id)){
        window->ShowWindow(SW_RESTORE);window->SetForegroundWindow();return;
    }
}
bool begin_json_scan(HWND owner,HINSTANCE instance,const std::string& chip_id,uint64_t sequence) {
    if (!sequence || chip_id.size()!=8 || chip_id.find_first_not_of("0123456789ABCDEF")!=std::string::npos || !initialize_dialog_support(instance)) return false;
    collect_closed_json_windows();
    try {
        JsonDialog* host{};
        JsonDialog* target{};
        for (const auto& window:scan_windows) {
            if (!window->floating()) host=window.get();
            if (window->has_chip(chip_id)) target=window.get();
        }
        if (!host) {
            auto dialog=std::make_unique<JsonDialog>(owner);
            if (!dialog->Create(IDD_JSON_REPORT,owner?CWnd::FromHandle(owner):nullptr) || !::IsWindow(dialog->GetSafeHwnd())) return false;
            ::SetWindowLongPtrW(dialog->GetSafeHwnd(),GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(owner));
            host=dialog.get(); scan_windows.push_back(std::move(dialog));
        }
        host->start_activity(chip_id,sequence,target && target->has_report(chip_id));
        return (target?target:host)->begin_scan(chip_id,sequence);
    } catch (CException* e) { e->Delete(); return false; }
    catch (...) { return false; }
}
bool update_json_scan(const std::string& chip_id,const ScanProgress& progress) {
    collect_closed_json_windows();
    bool updated=false;
    for (const auto& window:scan_windows) if (window->has_chip(chip_id)) updated=window->update_scan(chip_id,progress) || updated;
    for (const auto& host:scan_windows) if (!host->floating()) updated=host->update_activity(chip_id,progress) || updated;
    return updated;
}
bool set_json_scan_report(const std::string& chip_id,uint64_t sequence,const std::string& json) {
    collect_closed_json_windows();
    try {
        bool updated=false;
        for (const auto& window:scan_windows) if (window->has_chip(chip_id)) {
            updated=window->set_report(chip_id,sequence,json) || updated;
        }
        for (const auto& host:scan_windows) if (!host->floating()) updated=host->activity_saved(chip_id,sequence) || updated;
        return updated;
    } catch (CException* e) { e->Delete(); }
    catch (...) {}
    return false;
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
