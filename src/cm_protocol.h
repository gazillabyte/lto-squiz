// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <array>
#include <functional>
#include <string>
#include <vector>
namespace squiz {
using Bytes = std::vector<uint8_t>;
using Acr122Exchange = std::function<Bytes(const Bytes&)>;
// Suspend firmware auto polling for the lifetime of an exclusively owned
// reader connection. saved belongs to the caller and is restored on close.
void begin_cm_session(const Acr122Exchange&,Bytes& saved);
void end_cm_session(const Acr122Exchange&,const Bytes& saved);
struct CmProbeResult {
    int32_t status;
    std::wstring details;
    uint16_t type{};
    std::array<uint8_t, 4> serial{};
};
// Implements only LTO-CM identification, from ECMA-319 Annex F and the
// ACS ACR122U / NXP PN532 manuals. No memory read/write commands are issued.
CmProbeResult probe_cm(const Acr122Exchange& exchange);
struct RawCmResult {
    int32_t status;
    std::wstring details;
    Bytes memory;
};
RawCmResult read_raw_cm(const Acr122Exchange& exchange, const std::array<uint8_t, 4>& expected_chip);
}
