// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/discovery.h
 * @brief Discover reader DLLs and route identity, read and explicit write operations.
 * @details Treats malformed, missing-export and unsupported reader modules as diagnostics while continuing discovery. Raw bytes and structured identities cross caller-owned buffers; interpretation stays in libsquiz. Programming uses a separate optional export, explicit permission, bounded plans and isolated-worker routing when present.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <optional>
#include <memory>
#include "lto_squiz_detector.h"
namespace squiz {
enum class CmStatus { not_checked, detected, not_detected, error, unsupported };
class ReaderModule;
class ReaderWorker;
struct Discovery {
    std::wstring reader;
    CmStatus cm_status{CmStatus::not_checked};
    std::wstring cm_details;
    std::optional<lto_squiz_cm_info> cm_info;
    std::shared_ptr<ReaderModule> reader_module;
    std::shared_ptr<ReaderWorker> reader_worker;
    std::vector<std::wstring> diagnostics;
};
std::filesystem::path executable_directory();
std::filesystem::path reader_directory(const std::filesystem::path& application_directory);
using DiagnosticSink = std::function<void(const std::wstring&)>;
Discovery discover(const std::filesystem::path& directory, const DiagnosticSink& sink = {});
Discovery poll_reader(const Discovery& selected, const DiagnosticSink& sink = {});
std::vector<uint8_t> read_raw_memory(const Discovery& selected, const DiagnosticSink& sink = {});
void write_raw_memory(const Discovery&,const std::vector<uint8_t>& before,const std::vector<uint8_t>& after,
    const std::vector<uint16_t>& blocks,bool requested=false,const DiagnosticSink& sink={});
std::wstring notification(const Discovery& result);
std::wstring cm_notification(const Discovery& result);
}
