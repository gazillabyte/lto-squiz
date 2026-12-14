// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/include/squiz/squiz.hpp
 * @brief Expose the portable libsquiz public API through one umbrella header.
 * @details Includes interpretation, ordered JSON report building and Squiz application-data encoding/update planning. Consumers link squiz::squiz and supply transports, event metadata and explicit update permission. Including this header or decoding a cartridge never grants permission to write.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <squiz/decoder.hpp>
#include <squiz/report.hpp>
#include <squiz/application_data.hpp>
