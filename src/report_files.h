// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/** @file src/report_files.h
 * @brief Open saved report documents and register the Windows file handler.
 * @details File loading is read only and never performs reader, CM-write, callback
 * or upload work. IPC transports bounded path lists, not executable commands.
 * Registration is per-user and does not modify protected Windows UserChoice.
 */
#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>
namespace squiz {
/** @brief Validated report text and its original Unicode path. */
struct SavedReport {std::filesystem::path path;std::string json;};
/** @brief Read a bounded .squiz (or legacy .json) document with a tape object.
 * @throws std::exception For invalid encoding/JSON, excessive depth, or bad paths.
 */
SavedReport load_saved_report(const std::filesystem::path& path);
/** @brief Register an unpackaged exe for .squiz under HKCU; override root for tests. */
void register_squiz_handler(const std::filesystem::path& exe,const std::wstring& classes=L"Software\\Classes");
/** @brief Encode/decode bounded Unicode path lists for the existing instance. */
std::string encode_report_paths(const std::vector<std::filesystem::path>& paths);
std::vector<std::filesystem::path> decode_report_paths(const void* data,size_t size);
inline constexpr ULONG_PTR report_copydata_tag=0x53515A31;
}
