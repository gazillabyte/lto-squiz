// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file templates/callback/callback.cpp
 * @brief Provide the public vendor callback template.
 * @details Illustrates the callback ABI with a dummy initialization result so an uncustomized template performs no scan/shutdown work. Integrators replace the implementation to consume streamed UTF-8 JSON and optionally return a notification message, preserving caller-buffer and exception-boundary rules.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "lto_squiz_callback.h"
#include <windows.h>
#include <string>
BOOL WINAPI DllMain(HINSTANCE,DWORD,LPVOID) {
    // Windows automatically notifies load/unload here. Keep DllMain minimal;
    // perform real setup/cleanup in initialize/shutdown instead.
    return TRUE;
}
extern "C" int32_t __cdecl initialize(void) {
    // Replace this with your setup and return RESULT_OK to enable callbacks.
    // DUMMY means neither on_cm_scanned nor shutdown will be called.
    return RESULT_DUMMY;
}
extern "C" uint32_t __cdecl get_callback_api_version(void) { return LTO_SQUIZ_CALLBACK_ABI_VERSION; }
extern "C" int32_t __cdecl on_cm_scanned(IStream* json_stream,char* message_utf8,uint32_t message_capacity) {
    if (message_utf8 && message_capacity) message_utf8[0]='\0';
    if (!json_stream) return RESULT_ERROR;
    std::string json;
    for (;;) {
        char bytes[4096]; ULONG count{};
        const auto status=json_stream->Read(bytes,sizeof(bytes),&count);
        if (FAILED(status)) return RESULT_ERROR;
        json.append(bytes,count);
        if (status==S_FALSE || !count) break;
    }
    // Implement your integration using json. Do not Release the borrowed stream.
    // Optionally write a NUL-terminated UTF-8 reply into message_utf8, respecting
    // message_capacity; leave it empty for the normal scan-details balloon.
    return RESULT_OK;
}
extern "C" void __cdecl shutdown(void) {
    // Release resources acquired by a successful initialize().
}
