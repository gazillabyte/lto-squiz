// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include <afxpropertygridctrl.h>
namespace squiz {
CString dialog_string(UINT id);
void initialize_dialog_style(CWnd& dialog, UINT dialog_id);
void size_grid_name_column(CWnd& dialog, CMFCPropertyGridCtrl& grid);
void layout_data_dialog(CWnd& dialog, CMFCPropertyGridCtrl& grid, UINT close_id);
}
