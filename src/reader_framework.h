// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/reader_framework.h
 * @brief Implement the shared reader-DLL C export framework.
 * @details Serializes reader I/O, validates caller-owned buffers and caches successful chip identity. Exceptions never cross the C ABI. The optional write export requires an explicit permission value and a bounded raw plan; unsupported backends refuse instead of falling back to another operation.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "cm_protocol.h"
#include <string_view>
namespace squiz {
// A reader DLL supplies this descriptor; the common framework implements the
// stable C exports, PC/SC lifetime, buffer handling and diagnostics. No JSON,
// MAM/LTFS interpretation, settings or networking belongs in a reader DLL.
struct ReaderDriver {
    bool (*accepts)(std::wstring_view instance_id);
    CmProbeResult (*probe)(const Acr122Exchange&);
    RawCmResult (*read)(const Acr122Exchange&, const std::array<uint8_t,4>& expected_chip);
    void (*begin_session)(const Acr122Exchange&,Bytes& saved){};
    void (*end_session)(const Acr122Exchange&,const Bytes& saved){};
    RawCmResult (*write)(const Acr122Exchange&,const std::array<uint8_t,4>&,
        const Bytes&,const Bytes&,const std::vector<uint16_t>&){};
};
const ReaderDriver& reader_driver();
}
