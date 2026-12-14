// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cm_protocol.h
 * @brief Exchange LTO-CM frames through a PN532-compatible reader.
 * @details Identification and reads remain non-programming operations. The separate raw writer accepts a bounded type-3 before/after/block plan, compares the complete baseline and selected chip, checks RF ACKs and block/full readback, and never retries uncertain programming. Reader polling, RF registers and programming timing are restored before returning.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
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
RawCmResult write_raw_cm(const Acr122Exchange&,const std::array<uint8_t,4>&,
    const Bytes& before,const Bytes& after,const std::vector<uint16_t>& blocks);
}
