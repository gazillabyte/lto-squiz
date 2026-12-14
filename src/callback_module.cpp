// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/callback_module.cpp
 * @brief Own the callback DLL lifecycle inside its worker process.
 * @details Loads a callback using its documented C ABI, validates exports and marshals caller-owned JSON/message buffers. Initialization controls whether scan/shutdown callbacks are permitted; exceptions and failed callbacks become structured results instead of crossing a DLL boundary.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "callback_module.h"
#include <stdexcept>
#include <utility>
#include <array>
#include <algorithm>
#include <shlwapi.h>
#include <wrl/client.h>
namespace squiz {
CallbackModule::~CallbackModule() { try { close(); } catch (...) {} }
int32_t CallbackModule::load(const std::filesystem::path& path) {
    close();
    const auto previous=GetThreadErrorMode();
    SetThreadErrorMode(previous|SEM_FAILCRITICALERRORS|SEM_NOOPENFILEERRORBOX,nullptr);
    module_=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto error=GetLastError();
    SetThreadErrorMode(previous,nullptr);
    if (!module_) throw std::runtime_error("Cannot load callback DLL; Windows error "+std::to_string(error));
    const auto init=reinterpret_cast<lto_squiz_callback_initialize_fn>(GetProcAddress(module_,"initialize"));
    if (!init) { close(); throw std::runtime_error("Callback DLL has no initialize export"); }
    const auto result=init();
    if (result!=RESULT_OK) { close(); return result; }
    scan_=reinterpret_cast<lto_squiz_callback_scan_fn>(GetProcAddress(module_,"on_cm_scanned"));
    shutdown_=reinterpret_cast<lto_squiz_callback_shutdown_fn>(GetProcAddress(module_,"shutdown"));
    const auto version=reinterpret_cast<lto_squiz_callback_version_fn>(GetProcAddress(module_,"get_callback_api_version"));
    if (!scan_ || !shutdown_ || !version || version()!=LTO_SQUIZ_CALLBACK_ABI_VERSION) {
        if (shutdown_) { active_=true; close(); } else close();
        throw std::runtime_error("Active callback DLL requires ABI v2, get_callback_api_version, on_cm_scanned and shutdown; rebuild older DLLs");
    }
    active_=true; return RESULT_OK;
}
CallbackScanResult CallbackModule::scan(const std::string& json) {
    if (!active_) throw std::runtime_error("Callback DLL is not active");
    Microsoft::WRL::ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(json.data()),static_cast<UINT>(json.size())));
    if (!stream) throw std::runtime_error("Cannot create callback JSON stream");
    LARGE_INTEGER start{};
    if (FAILED(stream->Seek(start,STREAM_SEEK_SET,nullptr))) throw std::runtime_error("Cannot rewind callback JSON stream");
    std::array<char,LTO_SQUIZ_CALLBACK_MESSAGE_CAPACITY> buffer{};
    const auto result=scan_(stream.Get(),buffer.data(),static_cast<uint32_t>(buffer.size()));
    const auto end=std::find(buffer.begin(),buffer.end(),'\0');
    if (end==buffer.end()) throw std::runtime_error("Callback message is not NUL-terminated");
    std::string message(buffer.begin(),end);
    if (!message.empty() && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,message.data(),static_cast<int>(message.size()),nullptr,0))
        throw std::runtime_error("Callback message is not valid UTF-8");
    return {result,std::move(message)};
}
void CallbackModule::close() {
    const auto module=std::exchange(module_,nullptr);
    const auto stop=std::exchange(shutdown_,nullptr);
    const bool initialized=std::exchange(active_,false);
    scan_=nullptr;
    struct Unload { HMODULE value; ~Unload(){ if(value) FreeLibrary(value); } } unload{module};
    if (initialized && stop) stop();
}
}
