// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include "discovery.h"
#include <nlohmann/json.hpp>
#include <atomic>
#include <chrono>
namespace squiz {
// Shared process containment and bounded IPC for reader and callback workers.
class WorkerProcess final {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    WorkerProcess(const std::filesystem::path&,const std::atomic_bool*,std::wstring label);
    ~WorkerProcess();
    nlohmann::json call(nlohmann::json,std::chrono::milliseconds,const DiagnosticSink&,bool during_shutdown=false);
};
}
