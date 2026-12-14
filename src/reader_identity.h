// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/reader_identity.h
 * @brief Recognize supported PC/SC USB device instance identities.
 * @details Checks the hardware identifiers used by the reader driver rather than accepting an arbitrary reader-name substring. The predicates are side-effect free and are used before opening a hardware-specific session; they do not establish cartridge compatibility or permission to program.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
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
