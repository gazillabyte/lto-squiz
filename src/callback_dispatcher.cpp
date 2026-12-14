// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/callback_dispatcher.cpp
 * @brief Dispatch optional vendor callbacks through isolated worker processes.
 * @details Keeps reader scanning independent of vendor initialization, scan notifications and shutdown. Callback results and optional UTF-8 replies are returned to the host; dummy or unavailable modules do not count as completed scan processing.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "callback_dispatcher.h"
#include "worker_process.h"
#include "reader_worker_protocol.h"
#include "lto_squiz_callback.h"
namespace squiz {
using namespace worker_protocol;
namespace {
void check(const Json& response) {
    if (!response.at("ok").get<bool>()) throw std::runtime_error(response.at("error").get<std::string>());
}
}
CallbackDispatcher::CallbackDispatcher(const std::filesystem::path& path,const std::atomic_bool* closing,DiagnosticSink sink,CallbackOptions options)
    :closing_(closing),sink_(std::move(sink)),options_(options) {
    startup_=std::async(std::launch::async,[this,path] { initialize(path); });
}
void CallbackDispatcher::initialize(const std::filesystem::path& path) {
    try {
        if (closing_ && closing_->load()) return;
        if (!std::filesystem::is_regular_file(path)) { if (sink_) sink_(L"Optional lto-squiz-callback.dll not present; DLL callbacks disabled."); return; }
        process_=std::make_unique<WorkerProcess>(executable_directory()/L"lto-squiz-reader-worker.exe",closing_,L"Callback worker");
        const auto response=process_->call({{"op","callback_initialize"},{"path",utf8(std::filesystem::absolute(path).wstring())}},options_.initialize_timeout,sink_);
        check(response);
        const auto result=response.at("result").get<int32_t>();
        if (result==RESULT_OK) { state_=CallbackState::active; if (sink_) sink_(L"Callback initialize returned RESULT_OK; DLL callbacks enabled."); }
        else {
            state_=result==RESULT_DUMMY ? CallbackState::dummy : CallbackState::unavailable;
            if (sink_) sink_(result==RESULT_DUMMY ? L"Callback initialize returned RESULT_DUMMY; on_cm_scanned and shutdown will not be called." : L"Callback initialize failed; DLL callbacks disabled.");
            process_.reset();
        }
    } catch (const std::exception& e) {
        if (sink_) sink_(L"Callback initialization failed: "+wide(e.what()));
        process_.reset(); state_=CallbackState::unavailable;
    }
}
void CallbackDispatcher::wait() { if (startup_.valid()) startup_.get(); }
CallbackState CallbackDispatcher::state() { wait(); return state_; }
CallbackResult CallbackDispatcher::notify(const std::string& json) {
    wait();
    if (closed_ || state_!=CallbackState::active || (closing_ && closing_->load())) return {};
    try {
        const auto response=process_->call({{"op","callback_scan"},{"json",json}},options_.scan_timeout,sink_);
        check(response);
        const auto result=response.at("result").get<int32_t>();
        if (sink_) sink_(L"Callback on_cm_scanned returned "+std::to_wstring(result)+L".");
        return {true,result==RESULT_OK,response.at("message").get<std::string>()};
    } catch (const std::exception& e) {
        if (sink_) sink_(L"Callback scan failed: "+wide(e.what())+L"; disabling DLL callbacks until restart.");
        process_.reset(); state_=CallbackState::unavailable; return {true,false};
    }
}
void CallbackDispatcher::close() {
    wait(); if (closed_) return; closed_=true;
    if (process_ && state_==CallbackState::active) {
        try {
            check(process_->call({{"op","callback_shutdown"}},options_.shutdown_timeout,sink_,true));
            if (sink_) sink_(L"Callback shutdown completed.");
        } catch (const std::exception& e) { if (sink_) sink_(L"Callback shutdown failed: "+wide(e.what())); }
    }
    process_.reset();
}
CallbackDispatcher::~CallbackDispatcher() { try { close(); } catch (...) {} }
}
