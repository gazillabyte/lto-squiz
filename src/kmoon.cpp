// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#include "reader_framework.h"
#include "reader_identity.h"
namespace squiz {
const ReaderDriver& reader_driver() {
    static const ReaderDriver driver{supported_instance, probe_cm, read_raw_cm,begin_cm_session,end_cm_session};
    return driver;
}
}
