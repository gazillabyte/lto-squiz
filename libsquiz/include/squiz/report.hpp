// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/include/squiz/report.hpp
 * @brief Build shared reports from cartridge data.
 * @details Exports shared report constants. Complete reports are created only through CmDecoder. External device paths, library identities and barcode enrichment are not accepted.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <squiz/decoder.hpp>

namespace squiz {
/** @brief Shared report-file extension; contents remain UTF-8 JSON. */
inline constexpr char report_file_extension[]=".squiz";
}
