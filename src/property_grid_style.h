// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/property_grid_style.h
 * @brief Configure the shared Visual Studio light property-grid appearance.
 * @details Applies headerless, gridline-free controls and consistent description-pane behavior. Dialog code supplies the font, resource-backed labels and label-column width. Styling does not mutate JSON or persist edited application settings on its own.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <afxpropertygridctrl.h>
namespace squiz {
inline void style_property_grid(CMFCPropertyGridCtrl& grid) {
    grid.EnableHeaderCtrl(FALSE);
    grid.EnableDescriptionArea(TRUE);
    grid.SetDescriptionRows(3);
    grid.SetVSDotNetLook(TRUE);
    grid.MarkModifiedProperties(FALSE);
    grid.SetCustomColors(RGB(255,255,255),RGB(30,30,30),RGB(245,245,245),RGB(30,30,30),
        RGB(245,245,245),RGB(30,30,30),RGB(255,255,255));
}
}
