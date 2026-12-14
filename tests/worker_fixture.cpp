// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/worker_fixture.cpp
 * @brief Validate worker fixture with isolated fixtures.
 * @details Implements selectable synthetic reader failure/hang/lifetime modes for worker-process containment tests and uses only fixture-owned identity data. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "lto_squiz_detector.h"
#include <windows.h>
#include <algorithm>
namespace { unsigned probes{}; }
extern "C" int32_t __cdecl check(wchar_t* name,uint32_t capacity) {
    wchar_t lock_name[256]{};
    if (GetEnvironmentVariableW(L"LTO_SQUIZ_TEST_LOCK",lock_name,256)) {
        const auto lock=CreateMutexW(nullptr,FALSE,lock_name);
        if (!lock || WaitForSingleObject(lock,0)!=WAIT_OBJECT_0) return -1;
        // Simulates OS-owned reader resources; process exit must release it.
    }
#if WORKER_FIXTURE_MODE == 1
    Sleep(INFINITE);
#elif WORKER_FIXTURE_MODE == 5
    RaiseException(EXCEPTION_ACCESS_VIOLATION,EXCEPTION_NONCONTINUABLE,0,nullptr);
#endif
    constexpr wchar_t reader[]=L"Worker fixture reader \u65e5\u672c";
    if (capacity<std::size(reader)) return -1;
    std::copy_n(reader,std::size(reader),name); return 1;
}
extern "C" int32_t __cdecl detect_cm(const wchar_t*,wchar_t* details,uint32_t capacity) {
    ++probes;
#if WORKER_FIXTURE_MODE == 2
    Sleep(INFINITE);
#elif WORKER_FIXTURE_MODE == 3
    if (probes>1) Sleep(INFINITE);
#endif
    if (capacity) details[0]=0;
    return 1;
}
extern "C" int32_t __cdecl get_cm_info(const wchar_t*,lto_squiz_cm_info* info) {
    if (!info || info->struct_size!=sizeof(*info)) return -1;
    info->type=1;
    const uint8_t serial[]={1,2,3,4}; std::copy_n(serial,4,info->serial);
    return 1;
}
extern "C" int32_t __cdecl read_cm(const wchar_t*,const uint8_t*,uint8_t* memory,uint32_t capacity,uint32_t* written,wchar_t* details,uint32_t detail_capacity) {
    *written=0;
#if WORKER_FIXTURE_MODE == 4
    Sleep(INFINITE);
#endif
    if (capacity<4096) return -1;
    std::fill_n(memory,4096,uint8_t{0});
    const uint8_t header[]={1,2,3,4,4,4,0,1}; std::copy_n(header,8,memory);
    *written=4096; if (detail_capacity) details[0]=0;
    return 1;
}
