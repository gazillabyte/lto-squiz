// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/json_dialog.h
 * @brief Manage modeless tabbed and detached cartridge-detail windows.
 * @details Owns property-grid controls, localized field descriptions, manufacturer artwork and LTFS tab markers. Tabs can detach without destroying the empty host; progress remains with the host. Window tracking supports close-all and orderly application shutdown while retaining completed reports during refresh.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <windows.h>
#include <string>
#include <cstddef>
#include <cstdint>
namespace squiz {
enum class ScanStage { reading, decoding, saving, uploading, waiting_for_server, callback, complete, complete_with_errors, failed };
COLORREF scan_stage_colour(ScanStage);
struct ScanProgress {
    uint64_t sequence{};
    ScanStage stage{ScanStage::reading};
    int percent{-1}; // -1 means indeterminate; never estimate a read/callback percentage.
    std::wstring detail;
};
// UI-thread only. Updates for closed windows and obsolete scan sequences are ignored.
bool begin_json_scan(HWND,HINSTANCE,const std::string& chip_id,uint64_t sequence);
bool update_json_scan(const std::string& chip_id,const ScanProgress&);
bool set_json_scan_report(const std::string& chip_id,uint64_t sequence,const std::string& json);
void show_about_dialog(HWND,HINSTANCE);
bool show_json_window(HWND,HINSTANCE,const std::string& filename,const std::string& json);
/** @brief Raise the report tab explicitly opened from a saved file (UTF-8 name). */
void activate_json_window(const std::string& filename);
void collect_closed_json_windows();
size_t json_window_count();
size_t json_tab_count();
/// Complete a title-bar drop on the UI thread. Parameters are screen X and Y.
inline constexpr UINT json_dock_message=WM_APP+43;
bool detach_json_tab(const std::string& chip_id,POINT position);
void close_all_json_windows();
bool translate_json_window_message(MSG*);
}
