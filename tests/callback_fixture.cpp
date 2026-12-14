// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/callback_fixture.cpp
 * @brief Validate callback fixture with isolated fixtures.
 * @details Builds selectable synthetic callback modes to test lifecycle and worker containment; fixture modes deliberately model failures and are never shipped as production integrations. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "lto_squiz_callback.h"
#include <windows.h>
#include <string>
#include <cstring>
#include <algorithm>
namespace {
void record(const std::string& value) {
    wchar_t path[32768]{};
    if (!GetEnvironmentVariableW(L"LTO_SQUIZ_CALLBACK_TEST_LOG",path,32768)) return;
    const auto file=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return;
    DWORD written{}; WriteFile(file,value.data(),static_cast<DWORD>(value.size()),&written,nullptr); CloseHandle(file);
}
}
extern "C" int32_t __cdecl initialize(void) {
    record("initialize\n");
#if CALLBACK_FIXTURE_MODE == 1
    return RESULT_DUMMY;
#elif CALLBACK_FIXTURE_MODE == 2
    return RESULT_ERROR;
#elif CALLBACK_FIXTURE_MODE == 6
    Sleep(INFINITE);
#endif
    return RESULT_OK;
}
extern "C" uint32_t __cdecl get_callback_api_version(void) { return LTO_SQUIZ_CALLBACK_ABI_VERSION; }
extern "C" int32_t __cdecl on_cm_scanned(IStream* stream,char* message,uint32_t capacity) {
    if (!stream || !message || !capacity) return RESULT_ERROR;
    STATSTG stat{};
    LARGE_INTEGER zero{}; ULARGE_INTEGER position{};
    if (FAILED(stream->Stat(&stat,STATFLAG_NONAME)) || FAILED(stream->Seek(zero,STREAM_SEEK_CUR,&position)) || position.QuadPart!=0) return RESULT_ERROR;
    char first{}; ULONG one{};
    if (FAILED(stream->Read(&first,1,&one)) || FAILED(stream->Seek(zero,STREAM_SEEK_SET,nullptr))) return RESULT_ERROR;
    std::string json;
    for (;;) {
        char bytes[7]; ULONG count{};
        const auto result=stream->Read(bytes,sizeof(bytes),&count);
        if (FAILED(result)) return RESULT_ERROR;
        json.append(bytes,count);
        if (result==S_FALSE || !count) break;
    }
    if (stat.cbSize.QuadPart!=json.size()) return RESULT_ERROR;
    record("scan:"+std::to_string(json.size())+"\n"+json+"\n");
    message[0]='\0';
#if CALLBACK_FIXTURE_MODE == 9
    if (capacity>1) { message[0]=static_cast<char>(0xFF); message[1]='\0'; }
#elif CALLBACK_FIXTURE_MODE == 10
    std::fill_n(message,capacity,'x');
#elif CALLBACK_FIXTURE_MODE != 8
    const std::string reply=CALLBACK_FIXTURE_MODE==3 ? u8"Callback rejected \u65e5\u672c" : u8"Callback completed \u65e5\u672c\u00e9";
    if (reply.size()+1>capacity) return RESULT_ERROR;
    std::memcpy(message,reply.c_str(),reply.size()+1);
#endif
#if CALLBACK_FIXTURE_MODE == 3
    return RESULT_ERROR;
#elif CALLBACK_FIXTURE_MODE == 4
    Sleep(INFINITE);
#elif CALLBACK_FIXTURE_MODE == 7
    RaiseException(EXCEPTION_ACCESS_VIOLATION,EXCEPTION_NONCONTINUABLE,0,nullptr);
#endif
    return RESULT_OK;
}
extern "C" void __cdecl shutdown(void) {
    record("shutdown\n");
#if CALLBACK_FIXTURE_MODE == 5
    Sleep(INFINITE);
#endif
}
