// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/settings_dialog.h
 * @brief Present resource-backed connection and Squiz-registration property grids.
 * @details Connection values are validated and saved through the application service, with password masking and temporary-buffer clearing. New Squiz registration uses barcode-only dialog 103 with OK/Cancel; commercial UUID mapping remains outside this dialog. Cancel performs no CM write; the caller owns consent, verified programming and success feedback.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <windows.h>
#include <optional>
#include <filesystem>
#include <functional>
#include "json_upload.h"
#include <string>
namespace squiz {
bool initialize_dialog_support(HINSTANCE instance);
std::optional<std::string> show_cm_registration(HWND,HINSTANCE,const std::string& barcode);
/// Each activation delivers a fresh selection while the browser stays open.
using AddReports=std::function<void(const std::vector<std::filesystem::path>&)>;
void show_saved_reports(HWND,HINSTANCE,const std::filesystem::path&,AddReports);
void show_inventory(HWND,HINSTANCE,const std::vector<UnassignedTape>&);
bool show_connection_settings(HWND owner, HINSTANCE instance);
}
