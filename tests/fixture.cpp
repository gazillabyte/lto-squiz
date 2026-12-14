// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/fixture.cpp
 * @brief Validate fixture with isolated fixtures.
 * @details Builds selectable synthetic reader discovery/CM-result DLLs for export and classification tests; supplied buffers and statuses follow the public test ABI. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "lto_squiz_detector.h"
#include <algorithm>
namespace { bool checked = false; }
extern "C" int32_t __cdecl check(wchar_t* name, uint32_t capacity) {
    if (!name || capacity < 16) return -1;
#if FIXTURE_RESULT == 0
    name[0] = 0;
    return 0;
#elif FIXTURE_RESULT == 3
    std::fill_n(name, capacity, L'x');
    return 1;
#else
    checked = true;
    const wchar_t* value = FIXTURE_RESULT == 1 ? L"First reader" : L"Later reader";
    std::copy_n(value, wcslen(value) + 1, name);
    return 1;
#endif
}
#ifdef FIXTURE_CM_RESULT
extern "C" int32_t __cdecl detect_cm(const wchar_t* reader, wchar_t* details, uint32_t capacity) {
    if (!checked || !reader || wcscmp(reader, L"First reader") != 0 || !details || capacity < 24) return -1;
    constexpr wchar_t message[] = L"Fixture CM diagnostic.";
    std::copy_n(message, sizeof(message)/sizeof(wchar_t), details);
    return FIXTURE_CM_RESULT;
}
#endif
