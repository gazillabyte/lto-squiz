// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include <windows.h>
namespace squiz {
bool initialize_dialog_support(HINSTANCE instance);
void show_connection_settings(HWND owner, HINSTANCE instance);
}
