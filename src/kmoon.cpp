// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/kmoon.cpp
 * @brief Register the Kmoon/ACR122 PN532 reader-driver descriptor.
 * @details Selects supported USB identities and binds common session, identification, raw-read and explicitly invoked raw-write operations. The common framework owns C ABI buffers and connection lifetime; libsquiz owns all page allocation, Squiz payload encoding and JSON interpretation.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "reader_framework.h"
#include "reader_identity.h"
namespace squiz {
const ReaderDriver& reader_driver() {
    static const ReaderDriver driver{supported_instance, probe_cm, read_raw_cm,begin_cm_session,end_cm_session,write_raw_cm};
    return driver;
}
}
