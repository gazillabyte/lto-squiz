// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/dialog_style.h
 * @brief Apply the common Windows dialog identity, icon and layout rules.
 * @details Creates stable dialog-number badges, installs application icons and standardizes property-grid label widths and button placement. Dialog resources own localized captions and control text. Styling is applied on the UI thread and follows the lifetime of the owning dialog.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <afxpropertygridctrl.h>
namespace squiz {
CString dialog_string(UINT id);
void initialize_dialog_style(CWnd& dialog, UINT dialog_id);
void size_grid_name_column(CWnd& dialog, CMFCPropertyGridCtrl& grid);
/// Anchor the native grip at bottom right and return the space needed below Close.
int layout_resize_grip(CWnd& dialog,int margin);
void layout_data_dialog(CWnd& dialog, CMFCPropertyGridCtrl& grid, UINT close_id);
}
