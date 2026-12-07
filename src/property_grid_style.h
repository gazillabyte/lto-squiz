// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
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
