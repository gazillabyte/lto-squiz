// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include <windows.h>
#include <string_view>
namespace squiz {
inline bool supported_instance(std::wstring_view id) {
    // Observed ACR122 USB identity. Do not match names or generic smart-card devices.
    constexpr std::wstring_view prefix = L"USB\\VID_072F&PID_2200";
    return id.size() > prefix.size() &&
        CompareStringOrdinal(id.data(), static_cast<int>(prefix.size()), prefix.data(),
            static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL &&
        (id[prefix.size()] == L'\\' || id[prefix.size()] == L'&');
}
}
