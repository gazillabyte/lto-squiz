// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/include/squiz/report.hpp
 * @brief Build the common ordered JSON envelope and source provenance.
 * @details Combines decoded fields with caller-supplied reader, event and UTC capture metadata. Raw reports must match detected chip identity; MAM reports omit unavailable RF-only fields. Optional drive/library provenance and physical barcode fallback are attached without altering existing MAM barcode precedence.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <squiz/decoder.hpp>
#include <optional>

namespace squiz {
/** @brief Shared report-file extension; contents remain UTF-8 JSON. */
inline constexpr char report_file_extension[]=".squiz";
/** @brief Optional logical drive identity, with empty values omitted. */
struct DriveIdentity {
    std::string manufacturer, model, revision, serial;
};
/** @brief Changer address provenance and optional physical barcode fallback. */
struct LibrarySource {
    std::string changer;
    int storage_element{-1}, drive_element{-1}, return_element{-1};
    std::string barcode;
};
/** @brief Caller-owned source metadata without device handles or I/O. */
struct ReportSource {
    std::string device;
    DriveIdentity drive;
    std::optional<LibrarySource> library;
};

/** @brief Stateless common JSON envelope builder for raw and SCSI inputs. */
class ReportBuilder final {
public:
    /** @brief Build one report with partition-specific capacity and LTFS coherency.
     * @param partitions Parsed MAM maps keyed by actual partition number.
     * @param capture Required capture metadata.
     * @param source Optional drive and library provenance.
     * @return Common metadata once, with tape.partitions containing per-partition fields.
     * @throws std::exception If no partitions or invalid attributes were supplied.
     */
    nlohmann::ordered_json from_mam_partitions(const std::map<uint8_t,MamAttributes>& partitions,
        const CmCapture& capture, const ReportSource& source = {}) const;
    /** @brief Build a complete raw-CM report after matching captured identity.
     * @param memory Complete raw chip image.
     * @param capture Required event metadata plus detected chip ID/type.
     * @param attributes Optional logical MAM attributes supplementing raw pages.
     * @return Ordered lowercase JSON; caller chooses serialization/persistence.
     * @throws std::exception On malformed memory, mismatched identity or metadata.
     */
    nlohmann::ordered_json from_raw_cm(const std::vector<uint8_t>& memory,
        const CmCapture& capture, const MamAttributes& attributes = {}) const;
    /** @brief Build a complete logical-MAM report with optional provenance.
     * @param attributes Parsed nonempty MAM map, including descriptor metadata.
     * @param capture Required reader/event/capture text; RF identity is unused.
     * @param source Optional drive and library identities supplied by the caller.
     * @return JSON omitting unavailable RF-only data and empty source fields.
     * @throws std::exception On empty attributes or incomplete capture metadata.
     */
    nlohmann::ordered_json from_mam_attributes(const MamAttributes& attributes,
        const CmCapture& capture, const ReportSource& source = {}) const;
    /** @brief Strictly parse a raw READ ATTRIBUTE buffer and build a report.
     * @param response Complete response including the four-byte length header.
     * @param capture Caller event metadata.
     * @param source Optional logical device/library provenance.
     * @throws std::exception On malformed descriptors or invalid report inputs.
     */
    nlohmann::ordered_json from_mam_response(const std::vector<uint8_t>& response,
        const CmCapture& capture, const ReportSource& source = {}) const;
};
}
