// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include <windows.h>
#include <string>
#include <cstddef>
namespace squiz {
void show_about_dialog(HWND,HINSTANCE);
bool show_json_window(HWND,HINSTANCE,const std::string& filename,const std::string& json);
void collect_closed_json_windows();
size_t json_window_count();
size_t json_tab_count();
bool detach_json_tab(const std::string& chip_id,POINT position);
void close_all_json_windows();
bool translate_json_window_message(MSG*);
}
