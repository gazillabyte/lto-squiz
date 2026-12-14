// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/callback_dispatcher.h
 * @brief Dispatch optional vendor callbacks through isolated worker processes.
 * @details Keeps reader scanning independent of vendor initialization, scan notifications and shutdown. Callback results and optional UTF-8 replies are returned to the host; dummy or unavailable modules do not count as completed scan processing.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "discovery.h"
#include <atomic>
#include <chrono>
#include <future>
namespace squiz {
class WorkerProcess;
enum class CallbackState { unavailable, dummy, active };
struct CallbackOptions {
    std::chrono::milliseconds initialize_timeout{10000}, scan_timeout{30000}, shutdown_timeout{2000};
};
struct CallbackResult { bool called{}; bool success{}; std::string message; };
class CallbackDispatcher final {
    const std::atomic_bool* closing_;
    DiagnosticSink sink_;
    CallbackOptions options_;
    std::unique_ptr<WorkerProcess> process_;
    std::future<void> startup_;
    CallbackState state_{CallbackState::unavailable};
    bool closed_{};
    void initialize(const std::filesystem::path&);
    void wait();
public:
    CallbackDispatcher(const std::filesystem::path&,const std::atomic_bool*,DiagnosticSink,CallbackOptions={});
    ~CallbackDispatcher();
    CallbackState state();
    CallbackResult notify(const std::string& json);
    void close();
};
}
