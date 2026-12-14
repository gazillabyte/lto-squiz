// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cli_report.h
 * @brief Adapt SCSI inquiry/inventory metadata into portable JSON reports.
 * @details Supplies capture timestamps and event UUIDs to libsquiz without duplicating CM interpretation. Stable filenames use sanitized cartridge identity plus a namespace UUID; report replacement uses a temporary file and cleanup on failure. Hardware access and CM updates belong to other layers.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <squiz/decoder.hpp>
#include "scsi_device.h"
#include <filesystem>
namespace squiz::cli {
using Json=nlohmann::ordered_json;
Json make_report(const MamAttributes& attributes,const scsi::Inquiry& drive,const std::string& device,
    const scsi::Element* slot=nullptr,const std::string& changer={},int drive_element=-1,
    std::chrono::system_clock::time_point captured_at=std::chrono::system_clock::now(),
    const std::map<uint8_t,MamAttributes>& partitions={});
/** @brief Summarize detected LTFS and validated Squiz data for verbose output.
 * @param report A decoded scan report, before any optional CM update.
 * @return A human-readable presence summary; absent evidence is not detected.
 * @note This formats existing interpretation only and performs no device I/O.
 */
std::string cm_read_summary(const Json& report);
std::string report_filename(const Json& report);
std::filesystem::path save_report(const Json& report,const std::filesystem::path& directory);
}
