// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/tray_commands.h
 * @brief Share tray/report-window command message identifiers.
 * @details Defines application messages used to request a manual scan, close all windows and collect modeless window changes. Producers post commands to the owning UI thread rather than directly manipulating another window lifetime. These messages are internal and unrelated to DLL or cartridge schema versions.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <windows.h>
namespace squiz {
inline constexpr UINT find_scanner_message = WM_APP + 8;
inline constexpr UINT check_now_message = WM_APP + 3;
inline constexpr UINT json_windows_changed_message = WM_APP + 4;
inline constexpr UINT close_all_windows_message = WM_APP + 5;
/** @brief Query persisted CM-write consent or set it to the displayed action (WPARAM 1 enables). */
inline constexpr UINT query_cm_updates_message = WM_APP + 6;
inline constexpr UINT set_cm_updates_message = WM_APP + 7;
}
