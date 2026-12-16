// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cli_report.h
 * @brief Create and save shared cartridge-only JSON reports.
 * @details Supplies capture timestamps and event UUIDs to libsquiz without duplicating CM interpretation. Stable filenames use verified CM IDs; report replacement uses a temporary file and cleanup on failure. Hardware access and CM updates belong to other layers.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <squiz/decoder.hpp>
#include "scsi_device.h"
#include <filesystem>
namespace squiz::cli {
using Json=nlohmann::ordered_json;
/// Select the raw CM reader before any library movement. Unknown drives fail closed.
scsi::CartridgeReader raw_reader(const scsi::Inquiry& drive);
/// Create or refresh a report from the complete raw CM, exactly as for RFID.
Json make_report(const scsi::Bytes& memory,const std::string& scanner,
    TruthValue leader=TruthValue::Unknown,const std::string& previous={});
/** @brief Summarize detected LTFS and validated Squiz data for verbose output.
 * @param report A decoded scan report, before any optional CM update.
 * @return A human-readable presence summary; absent evidence is not detected.
 * @note This formats existing interpretation only and performs no device I/O.
 */
std::string cm_read_summary(const Json& report);
std::string report_filename(const Json& report);
std::filesystem::path save_report(const Json& report,const std::filesystem::path& directory);
}
