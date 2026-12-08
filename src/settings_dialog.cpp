// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#include <afxwin.h>
#include <afxdialogex.h>
#include <afxpropertygridctrl.h>
#include <afxvisualmanagervs2008.h>
#include "settings_dialog.h"
#include "property_grid_style.h"
#include "dialog_style.h"
#include "app_service.h"
#include "app_resources.h"
#include <exception>
namespace squiz {
namespace {
CWinApp connection_application;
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
    CMFCPropertyGridProperty* user_{};
    PasswordProperty* password_{};
    Settings settings_;
    bool loaded_{};
public:
    explicit ConnectionDialog(CWnd* owner) : CDialogEx(IDD_CONNECTION,owner) {}
    BOOL OnInitDialog() override {
        CDialogEx::OnInitDialog();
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
        user_ = new CMFCPropertyGridProperty(dialog_string(IDS_USER_LABEL),COleVariant(settings_.user_id.c_str()),
            dialog_string(IDS_USER_HELP));
        password_ = new PasswordProperty(settings_.password);
        grid_.AddProperty(endpoint_); grid_.AddProperty(user_); grid_.AddProperty(password_);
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
    afx_msg LRESULT OnPropertyChanged(WPARAM, LPARAM value) {
        const auto* property = reinterpret_cast<CMFCPropertyGridProperty*>(value);
        if (loaded_ && (property == endpoint_ || property == user_)) {
            password_->SetValue(COleVariant(L"")); grid_.RedrawWindow();
        }
        return 0;
    }
    DECLARE_MESSAGE_MAP()
};
BEGIN_MESSAGE_MAP(ConnectionDialog,CDialogEx)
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
void show_connection_settings(HWND owner,HINSTANCE instance) {
    if (!initialize_dialog_support(instance)) {
        ::MessageBoxW(owner,dialog_string(IDS_DIALOG_INIT_ERROR),dialog_string(IDS_CONNECTION_TITLE),MB_OK|MB_ICONERROR);
        return;
    }
    ConnectionDialog dialog(owner ? CWnd::FromHandle(owner) : nullptr);
    dialog.DoModal();
}
}
