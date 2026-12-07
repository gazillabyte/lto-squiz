// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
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
};
const ReaderDriver& reader_driver();
}
