// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include "cm_protocol.h"
namespace squiz {
using VeritapeExchange=std::function<Bytes(const Bytes&)>;
Bytes veritape_frame(Bytes payload);
size_t veritape_response_size(const Bytes& prefix);
CmProbeResult probe_veritape(const VeritapeExchange&);
RawCmResult read_veritape(const VeritapeExchange&,const std::array<uint8_t,4>&,bool extended_supported=true);
}
