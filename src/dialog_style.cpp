// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/dialog_style.cpp
 * @brief Apply the common Windows dialog identity, icon and layout rules.
 * @details Creates stable dialog-number badges, installs application icons and standardizes property-grid label widths and button placement. Dialog resources own localized captions and control text. Styling is applied on the UI thread and follows the lifetime of the owning dialog.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <afxwin.h>
#include "dialog_style.h"
#include "app_resources.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <algorithm>
#include <memory>
namespace squiz {
namespace {
constexpr UINT_PTR badge_subclass=0x53515A49;
struct DialogBadge { HWND owner{}, badge{}; HFONT font{}; UINT dpi{}; int rightInset{}, centerY{}; };
LRESULT CALLBACK badge_proc(HWND window,UINT message,WPARAM wparam,LPARAM lparam) {
    if (message==WM_NCHITTEST) return HTTRANSPARENT;
    if (message==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (message==WM_PAINT) {
        PAINTSTRUCT paint{}; auto dc=BeginPaint(window,&paint);
        RECT rect; GetClientRect(window,&rect);
        FillRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        auto* state=reinterpret_cast<DialogBadge*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        auto previous=SelectObject(dc,state && state->font ? state->font : GetStockObject(DEFAULT_GUI_FONT));
        wchar_t text[16]{}; GetWindowTextW(window,text,16);
        SetTextColor(dc,RGB(255,255,255)); SetBkMode(dc,TRANSPARENT);
        DrawTextW(dc,text,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        SelectObject(dc,previous); EndPaint(window,&paint); return 0;
    }
    return DefWindowProcW(window,message,wparam,lparam);
}
void position_badge(DialogBadge& state) {
    if (!IsWindowVisible(state.owner) || IsIconic(state.owner)) { ShowWindow(state.badge,SW_HIDE); return; }
    const UINT dpi=GetDpiForWindow(state.owner);
    const auto scale=[dpi](int value) { return MulDiv(value,dpi,96); };
    if (state.dpi!=dpi) {
        if (state.font) DeleteObject(state.font);
        state.font=CreateFontW(-scale(13),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        state.dpi=dpi;
        state.rightInset=state.centerY=0;
        auto region=CreateRoundRectRgn(0,0,scale(36)+1,scale(20)+1,scale(7),scale(7));
        if(region && !SetWindowRgn(state.badge,region,FALSE))DeleteObject(region);
        InvalidateRect(state.badge,nullptr,FALSE);
    }
    RECT owner{}; GetWindowRect(state.owner,&owner);
    // DWM can report the previous frame's button coordinates during live resize.
    // Measure the caption once per DPI and anchor to the current right edge.
    if(!state.rightInset){
        RECT buttons{};
        const int inset=owner.right-owner.left;
        if(SUCCEEDED(DwmGetWindowAttribute(state.owner,DWMWA_CAPTION_BUTTON_BOUNDS,&buttons,sizeof(buttons))) &&
           buttons.right>buttons.left && buttons.bottom>buttons.top && abs(inset-buttons.right)<=scale(16)){
            state.rightInset=inset-buttons.left+scale(8);
            state.centerY=(buttons.top+buttons.bottom)/2;
        }
    }
    const int right=owner.right-(state.rightInset?state.rightInset:scale(62));
    const int middle=owner.top+(state.centerY?state.centerY:
        GetSystemMetricsForDpi(SM_CYCAPTION,dpi)/2+GetSystemMetricsForDpi(SM_CYFRAME,dpi));
    const int width=scale(36), height=scale(20);
    SetWindowPos(state.badge,nullptr,right-width,middle-height/2,width,height,
                 SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
}
LRESULT CALLBACK owner_proc(HWND window,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR id,DWORD_PTR data) {
    auto* state=reinterpret_cast<DialogBadge*>(data);
    if (message==WM_NCDESTROY) {
        RemoveWindowSubclass(window,owner_proc,id);
        DestroyWindow(state->badge); if (state->font) DeleteObject(state->font); delete state;
        return DefSubclassProc(window,message,wparam,lparam);
    }
    const auto result=DefSubclassProc(window,message,wparam,lparam);
    if ((message==WM_WINDOWPOSCHANGED || message==WM_DPICHANGED || message==WM_EXITSIZEMOVE) && IsWindow(window))
        position_badge(*state);
    return result;
}
}
CString dialog_string(UINT id) { CString text; text.LoadString(id); return text; }
void initialize_dialog_style(CWnd& dialog,UINT dialog_id) {
    if (auto* close=dialog.GetDlgItem(IDCANCEL)) close->SetWindowText(dialog_string(dialog_id==IDD_CONNECTION?IDS_CANCEL:IDS_CLOSE));
    if (dialog_id==IDD_CONNECTION) {
        dialog.SetDlgItemText(IDOK,dialog_string(IDS_SAVE));
        dialog.SetDlgItemText(IDC_CONNECTION_FOOTER,dialog_string(IDS_CONNECTION_FOOTER));
    }
    auto instance=AfxGetInstanceHandle();
    const UINT dpi=GetDpiForWindow(dialog.GetSafeHwnd());
    for (const auto large:{true,false}) dialog.SetIcon(static_cast<HICON>(LoadImageW(instance,
        MAKEINTRESOURCEW(IDI_LTO_SQUIZ),IMAGE_ICON,
        GetSystemMetricsForDpi(large?SM_CXICON:SM_CXSMICON,dpi),
        GetSystemMetricsForDpi(large?SM_CYICON:SM_CYSMICON,dpi),LR_SHARED)),large);
    static const auto badge_class=[] {
        WNDCLASSW type{}; type.lpfnWndProc=badge_proc; type.hInstance=AfxGetInstanceHandle();
        type.lpszClassName=L"LtoSquiz.DialogId"; type.hCursor=LoadCursor(nullptr,IDC_ARROW);
        return RegisterClassW(&type);
    }();
    if (!badge_class) return;
    auto state=std::make_unique<DialogBadge>(); state->owner=dialog.GetSafeHwnd();
    CString number; number.Format(L"%03u",dialog_id);
    state->badge=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"LtoSquiz.DialogId",number,
        WS_POPUP,0,0,0,0,state->owner,nullptr,instance,nullptr);
    if (!state->badge) return;
    SetWindowLongPtrW(state->badge,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(state.get()));
    if (!SetWindowSubclass(state->owner,owner_proc,badge_subclass,reinterpret_cast<DWORD_PTR>(state.get()))) {
        DestroyWindow(state->badge); return;
    }
    position_badge(*state); state.release();
}
void size_grid_name_column(CWnd& dialog,CMFCPropertyGridCtrl& grid) {
    CRect column(0,0,100,0), client;
    ::MapDialogRect(dialog.GetSafeHwnd(),&column); grid.GetClientRect(client);
    HDITEM item{}; item.mask=HDI_WIDTH;
    item.cxy=std::min(column.Width(),client.Width()*2/5)+2;
    grid.GetHeaderCtrl().SetItem(0,&item);
}
int layout_resize_grip(CWnd& dialog,int margin) {
    auto* grip=dialog.GetDlgItem(IDC_DIALOG_GRIP);
    if(!grip)return margin;
    CRect client;dialog.GetClientRect(client);
    const auto dpi=GetDpiForWindow(dialog.GetSafeHwnd());
    const int width=GetSystemMetricsForDpi(SM_CXVSCROLL,dpi);
    const int height=GetSystemMetricsForDpi(SM_CYHSCROLL,dpi);
    grip->MoveWindow(client.Width()-width,client.Height()-height,width,height);
    return std::max(margin,height);
}
void layout_data_dialog(CWnd& dialog,CMFCPropertyGridCtrl& grid,UINT close_id) {
    CRect metrics(0,0,50,12), spacing(0,0,7,7), client;
    ::MapDialogRect(dialog.GetSafeHwnd(),&metrics); ::MapDialogRect(dialog.GetSafeHwnd(),&spacing); dialog.GetClientRect(client);
    const int x=spacing.Width(),y=spacing.Height();
    const int button_top=std::max<int>(y,client.bottom-layout_resize_grip(dialog,y)-metrics.Height());
    if (auto* close=dialog.GetDlgItem(close_id)) close->MoveWindow(std::max<int>(x,client.right-x-metrics.Width()),button_top,metrics.Width(),metrics.Height());
    if (grid.GetSafeHwnd()) grid.MoveWindow(x,y,std::max(1,client.Width()-2*x),std::max(1,button_top-2*y));
}
}
