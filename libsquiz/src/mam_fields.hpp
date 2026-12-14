// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/** @file libsquiz/src/mam_fields.hpp
 * @brief Internal, portable helpers for named MAM field interpretation.
 * @details Decodes bounded text and unsigned identifiers without device access.
 * Unknown encodings and invalid optional values are omitted, never guessed.
 */
#pragma once
#include <squiz/decoder.hpp>
namespace squiz::detail {
/// Decode a fixed-width MAM text attribute using its localization identifier.
nlohmann::ordered_json mam_text(const MamAttributes&,uint16_t,size_t);
/// Decode application identity, localized labels and media-pool components.
nlohmann::ordered_json application_fields(const MamAttributes&);
/// Render a bounded unsigned binary identifier as lossless decimal text.
std::string decimal(const std::vector<uint8_t>&,size_t,size_t);
/// Name a standard TapeAlert flag; preserve unknown flag numbers explicitly.
std::string tapealert_name(unsigned);
}
