// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include "discovery.h"
#include <atomic>
#include <chrono>
namespace squiz {
struct ReaderWorkerOptions {
    std::chrono::milliseconds probe_timeout{15000};
    std::chrono::milliseconds read_timeout{90000};
    const std::atomic_bool* closing{};
};
// Owns a private child process, shared-memory IPC and kill-on-close job. No DLL or PC/SC
// operation executes in the tray process, including DLL load/unload.
class ReaderWorker final {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit ReaderWorker(ReaderWorkerOptions options);
    ~ReaderWorker();
    Discovery discover(const std::filesystem::path&, const DiagnosticSink&);
    Discovery poll(const DiagnosticSink&);
    std::vector<uint8_t> read(const Discovery&, const DiagnosticSink&);
};
Discovery discover_isolated(const std::filesystem::path&, const DiagnosticSink& = {}, ReaderWorkerOptions = {});
}
