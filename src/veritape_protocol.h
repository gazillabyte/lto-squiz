// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/veritape_protocol.h
 * @brief Encode and validate the VeriTape serial reader protocol.
 * @details Checks frame structure, echoed block identity, CRC-A and bounded chip geometry for identification and complete raw reads. Extended addressing is modeled explicitly instead of truncating block numbers. This protocol layer does not interpret MAM/application data or issue cartridge programming commands.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "cm_protocol.h"
namespace squiz {
using VeritapeExchange=std::function<Bytes(const Bytes&)>;
Bytes veritape_frame(Bytes payload);
size_t veritape_response_size(const Bytes& prefix);
CmProbeResult probe_veritape(const VeritapeExchange&);
RawCmResult read_veritape(const VeritapeExchange&,const std::array<uint8_t,4>&,bool extended_supported=true);
}
