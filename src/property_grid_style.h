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
#include <algorithm>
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
/// Read-only property with the same manufacturer artwork in all desktop grids.
class ManufacturerProperty : public CMFCPropertyGridProperty {
    UINT icon_id_;
public:
    ManufacturerProperty(const CString& label,const CString& value,const CString& description,UINT icon_id)
        :CMFCPropertyGridProperty(label,COleVariant(value),description),icon_id_(icon_id) {
        AllowEdit(FALSE); SetData(icon_id);
    }
    void OnDrawValue(CDC* dc,CRect rect) override {
        const UINT dpi=GetDpiForWindow(m_pWndList->GetSafeHwnd());
        const int size=std::max(1,std::min(MulDiv(16,dpi,96),rect.Height()-2));
        const int padding=MulDiv(3,dpi,96),reserve=size+padding;
        const auto icon=static_cast<HICON>(LoadImageW(AfxGetInstanceHandle(),MAKEINTRESOURCEW(icon_id_),IMAGE_ICON,size,size,LR_SHARED));
        if (!icon || rect.Width()<reserve+padding) { CMFCPropertyGridProperty::OnDrawValue(dc,rect); return; }
        const auto original=rect;
        rect.left+=reserve;
        CMFCPropertyGridProperty::OnDrawValue(dc,rect);
        // Paint just the reserved icon cell; the native grid draws the value,
        // selection, truncation and accessibility text using its usual path.
        CRect cell=original; cell.top++; cell.right=rect.left;
        COLORREF background=m_pWndList->GetBkColor();
        dc->FillSolidRect(cell,background);
        const int saved=dc->SaveDC(); dc->IntersectClipRect(original);
        DrawIconEx(dc->GetSafeHdc(),original.left+padding,original.top+(original.Height()-size)/2,icon,size,size,0,nullptr,DI_NORMAL);
        dc->RestoreDC(saved);
    }
};
}
