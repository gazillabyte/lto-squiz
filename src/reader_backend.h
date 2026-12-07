// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include "cm_protocol.h"
#include "logging.h"
namespace squiz {
struct ReaderMatch { int32_t status{}; std::wstring name; };
// Transport-independent contract shared by every reader DLL. Interpretation
// and JSON remain entirely in the main EXE.
class ReaderBackend {
public:
    virtual ~ReaderBackend() = default;
    virtual ReaderMatch find(Log&) = 0;
    virtual CmProbeResult probe(const std::wstring&,Log&) = 0;
    virtual RawCmResult read(const std::wstring&,const std::array<uint8_t,4>&,Log&) = 0;
    virtual void close(Log&) = 0;
};
ReaderBackend& reader_backend();
}
