// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/worker_process.h
 * @brief Contain reader/callback processes with bounded Windows IPC.
 * @details Owns process handles, shared mappings, request/response events and a kill-on-close job. Calls are serialized and checked for timeout, cancellation and child exit. Failed or timed-out programming requests are not replayed; a child lifetime boundary cannot provide atomic EEPROM rollback.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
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
