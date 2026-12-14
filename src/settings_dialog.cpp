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
#include "dialog_style.h"
#include "app_service.h"
#include "app_resources.h"
#include <squiz/application_data.hpp>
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
void show_connection_settings(HWND owner,HINSTANCE instance) {
    if (!initialize_dialog_support(instance)) {
        ::MessageBoxW(owner,dialog_string(IDS_DIALOG_INIT_ERROR),dialog_string(IDS_CONNECTION_TITLE),MB_OK|MB_ICONERROR);
        return;
    }
    ConnectionDialog dialog(owner ? CWnd::FromHandle(owner) : nullptr);
    dialog.DoModal();
}
}
