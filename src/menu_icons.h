// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/menu_icons.h
 * @brief Native menu artwork for the desktop and tray.
 * @details Rasterize installed Segoe MDL2 Assets symbols at the menu owner's
 * DPI. Windows retains the bitmap handles, so the cache must outlive its menus.
 * MIIM_BITMAP leaves native text, shortcuts, checkmarks and routing intact.
 */
#pragma once
#include <windows.h>
#include <map>
#include <cstdint>

namespace squiz {
/// Windows Segoe MDL2 Assets symbols, shared between equivalent menu commands.
enum class MenuGlyph : wchar_t {
    scanner=0xE772, find=0xE721, scan=0xE8FE, chip=0xE8EC, delivery=0xE724,
    inventory=0xE8F1, list=0xE8FD, refresh=0xE72C, reports=0xE838,
    close_windows=0xE89F, options=0xE713, connection=0xE703, interval=0xE916,
    update=0xE70F, log=0xE8A5, help=0xE897, about=0xE946, exit_app=0xE7E8,
    view=0xE890, detach=0xE78B
};

/// Own a small set of transparent bitmaps for one dialog or popup tree.
class MenuIcons final {
    std::map<MenuGlyph,HBITMAP> images_;
    int size_{};
    COLORREF color_{};

    HBITMAP render(MenuGlyph glyph) const {
        BITMAPINFO info{};
        auto& header=info.bmiHeader;
        header.biSize=sizeof(header);
        header.biWidth=size_;header.biHeight=-size_;
        header.biPlanes=1;header.biBitCount=32;header.biCompression=BI_RGB;
        void* bits=nullptr;
        HDC dc=CreateCompatibleDC(nullptr);
        if(!dc)return nullptr;
        HBITMAP image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        HFONT font=CreateFontW(-size_,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe MDL2 Assets");
        bool drawn=false;
        if(image && font){
            auto old_image=SelectObject(dc,image);
            auto old_font=SelectObject(dc,font);
            RECT bounds{0,0,size_,size_};
            FillRect(dc,&bounds,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            SetTextColor(dc,RGB(255,255,255));
            SetBkMode(dc,TRANSPARENT);
            const wchar_t symbol=static_cast<wchar_t>(glyph);
            drawn=DrawTextW(dc,&symbol,1,&bounds,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX)!=0;
            GdiFlush();
            SelectObject(dc,old_font);
            SelectObject(dc,old_image);
            // Turn grayscale coverage into premultiplied BGRA for the menu compositor.
            auto pixels=static_cast<std::uint32_t*>(bits);
            for(int i=0;i<size_*size_;++i){
                const auto alpha=pixels[i]&255u;
                pixels[i]=(alpha<<24)|((GetRValue(color_)*alpha/255)<<16)|
                    ((GetGValue(color_)*alpha/255)<<8)|(GetBValue(color_)*alpha/255);
            }
        }
        DeleteDC(dc);
        if(font)DeleteObject(font);
        if(!drawn && image){DeleteObject(image);return nullptr;}
        return image;
    }
public:
    MenuIcons()=default;
    MenuIcons(const MenuIcons&)=delete;
    MenuIcons& operator=(const MenuIcons&)=delete;
    ~MenuIcons(){for(const auto& entry:images_)if(entry.second)DeleteObject(entry.second);}

    /// Initialize before decorating a menu. Use system colors in high contrast.
    void initialize(HWND owner){
        size_=GetSystemMetricsForDpi(SM_CXSMICON,GetDpiForWindow(owner));
        HIGHCONTRASTW contrast{sizeof(contrast)};
        color_=(SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0) &&
                (contrast.dwFlags&HCF_HIGHCONTRASTON))?GetSysColor(COLOR_MENUTEXT):RGB(0,98,174);
    }
    /// Set only the icon, including on popup headings which have no command ID.
    void set(HMENU menu,UINT item,MenuGlyph glyph,bool by_position=false){
        if(!menu || !size_)return;
        auto& bitmap=images_[glyph];
        if(!bitmap)bitmap=render(glyph);
        if(!bitmap)return;
        MENUITEMINFOW info{sizeof(info)};
        info.fMask=MIIM_BITMAP;info.hbmpItem=bitmap;
        SetMenuItemInfoW(menu,item,by_position,&info);
    }
    void last(HMENU menu,MenuGlyph glyph){
        const int count=GetMenuItemCount(menu);
        if(count>0)set(menu,count-1,glyph,true);
    }
    /// Decorate newly appended entries by position, including non-command status rows.
    bool append(HMENU menu,UINT flags,UINT_PTR id,LPCWSTR text,MenuGlyph glyph){
        if(!AppendMenuW(menu,flags,id,text))return false;
        last(menu,glyph);
        return true;
    }
};
}
