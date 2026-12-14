// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/reader_backend.h
 * @brief Define the transport-neutral reader-backend boundary.
 * @details Backends expose discovery, chip identification, complete raw reads and orderly close. Optional programming returns unsupported unless implemented explicitly. The framework owns ABI marshaling while the host/libsquiz owns interpretation, user consent and update planning.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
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
    virtual RawCmResult write(const std::wstring&,const std::array<uint8_t,4>&,
        const Bytes&,const Bytes&,const std::vector<uint16_t>&,Log&) {
        return {-1,L"This reader does not support CM programming.",{}};
    }
    virtual void close(Log&) = 0;
};
ReaderBackend& reader_backend();
}
