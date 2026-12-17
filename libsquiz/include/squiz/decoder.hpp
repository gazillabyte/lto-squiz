// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/include/squiz/decoder.hpp
 * @brief Declare portable CM/MAM decoding types and the stateless decoder.
 * @details Separates complete raw transponder images from SCSI attribute maps, preserving format and read-only metadata for update decisions. Caller capture metadata is required for full documents; field-only interpretation omits unavailable values. No reader handles, operating-system types or transport ownership enter this public interface.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
namespace squiz {
/** @brief One logical SCSI MAM descriptor and its original access metadata.
 * @details format uses the SCSI binary/ASCII/text code; read_only preserves the
 * descriptor protection bit so write planning cannot discard access restrictions.
 */
struct MamAttribute { uint8_t format{}; std::vector<uint8_t> bytes; bool read_only{}; };
using MamAttributes = std::map<uint16_t, MamAttribute>;
/** @brief Four-state observation shared by CM updating and leader loading.
 * True requires a confirmed observation; an uncertain write is Unknown, not False.
 * Inapplicable means the operation has no meaning for this acquisition path.
 */
enum class TruthValue { False, True, Unknown, Inapplicable };
/** @brief Caller-reported acquisition path; it is never guessed from scanner text. */
enum class ScanTransport { Unknown, Rfid, Scsi };
/** @brief Caller-reported read result, independent of subsequent CM updating. */
enum class ReadStatus { Unknown, Complete, Partial, Failed };
/** @brief Explicit host metadata accompanying deterministic raw-CM interpretation.
 * @details The creator generates a fresh UUID and UTC epoch creation time for each report.
 * Missing optional text is omitted; unknown operational states remain explicit. The scanner supplies
 * actual outcomes, rather than desired permissions such as read_only/full_load.
 */
struct ReportMetadata {
    std::string scanner, schema_version;
    std::string creator{"LTO Squiz"}, software_version;
    ScanTransport transport{ScanTransport::Unknown};
    ReadStatus read_status{ReadStatus::Unknown};
    TruthValue cm_updated{TruthValue::Unknown};
    TruthValue leader_loaded{TruthValue::Unknown};
};
/** @brief Complete raw cartridge memory in RF order, from any transport.
 * @details Logical MAM attributes alone cannot establish chip identity.
 * previous_report is supplied only when refreshing this same scan after a verified
 * update; its generated event identity is preserved by the common creator.
 */
struct CmRead {
    std::vector<uint8_t> data;
    std::string previous_report;
};
// Portable, stateless interpretation shared by applications and integrations.
// Reader transports supply bytes; this library interprets them and creates JSON.
class CmDecoder final {
public:
    /// Validate header check byte, transponder type and capacity; return initial bytes. Recheck with the initial image for 32 KiB chips.
    static size_t raw_image_size(const std::vector<uint8_t>& header);
    /// Require exactly eight uppercase hexadecimal characters in tape.cm.chipid.
    static std::string require_chip_id(const nlohmann::ordered_json& report);
    /** @brief Parse UTF-8 report JSON and check its structural landmarks.
     * @param json Report text, not a filename or raw cartridge image.
     * @return Parsed object with original values preserved.
     * @details Checks metadata identity/time and tape objects plus the shapes of
     * required CM identity and optional application/usage sections. This is not exhaustive field/schema
     * validation and does not establish authenticity or hardware read success.
     * @throws std::exception On invalid JSON, missing landmarks or wrong section types.
     */
    nlohmann::ordered_json parse_json(const std::string& json) const;
    /** @brief The common complete-report creator used by every application.
     * @param input Acquired CM representation and optional prior report for this scan.
     * @param metadata Agreed scanner/schema and observed operational states.
     * @return Canonical UTF-8 JSON; UUID/time generated internally on first creation.
     * @throws std::exception On invalid data, metadata or mismatched refresh identity.
     */
    std::string create_json(const CmRead& input,const ReportMetadata& metadata) const;
    /** @brief Decode logical MAM partitions into cartridge fields without an envelope. */
    nlohmann::ordered_json decode_mam_partitions(const std::map<uint8_t,MamAttributes>& partitions) const;
    /** @brief Convert a complete raw CM image to deterministic CM-only UTF-8 JSON.
     * @param memory Raw chip bytes in RF memory order, including the checked header.
     * @return Pretty JSON with a trailing newline, identical for identical bytes.
     * Includes the real tape.cm.chipid and all supported decoded mount statistics.
     * No clock, UUID, reader name, external barcode, file or network state is used.
     * @throws std::exception On invalid header, geometry or unsupported chip type.
     */
    std::string create_json(const std::vector<uint8_t>& memory) const;
    /** @brief Create raw-CM JSON with caller-provided report metadata first.
     * @param memory Complete checked raw chip image in RF memory order.
     * @param scanner Nonblank UTF-8 scanner/model description, e.g. Kmoon ACR122.
     * @param schema_version Nonblank caller-provided schema label, e.g. 1.0.
     * @return UTF-8 JSON with metadata.scanner and metadata.schemaversion, followed
     * by the unchanged CM-derived fields. UUID and UTC epoch seconds are generated
     * internally on each call; delivery settings and external barcodes are omitted.
     * @throws std::exception On invalid raw input, blank metadata or invalid UTF-8.
     */
    std::string create_json(const std::vector<uint8_t>& memory,
        const std::string& scanner,const std::string& schema_version) const;
    /** @brief Serialize a raw-CM report with explicit host metadata first.
     * @param memory Complete raw chip image; interpretation is scanner-independent.
     * @param metadata Caller-provided scanner/schema and actual acquisition state.
     * @return UTF-8 JSON with a newly generated event UUID and UTC epoch seconds.
     * Unknown/inapplicable observations are explicit; decoded CM fields are unchanged.
     * @throws std::exception On invalid raw data, blank required fields, invalid
     * enum values or malformed UTF-8 text.
     */
    std::string create_json(const std::vector<uint8_t>& memory,const ReportMetadata& metadata) const;
    /** @brief Decode raw memory into report fields without an event envelope.
     * @param memory Complete usable raw image, including chip header and pages.
     * @param attributes Optional logical attributes supplementing embedded MAM.
     * @return Ordered lowercase JSON with only available supported fields.
     * @throws std::exception On invalid header or unsupported raw geometry.
     */
    nlohmann::ordered_json decode(const std::vector<uint8_t>& memory, const MamAttributes& attributes = {}) const;
    /** @brief Strictly parse a complete READ ATTRIBUTE response.
     * @param read_attribute_response Four-byte length followed by descriptors.
     * @return Attribute map preserving formats, bytes and read-only flags.
     * @throws std::runtime_error On truncation, duplicate IDs or length mismatch.
     */
    MamAttributes parse_mam_attributes(const std::vector<uint8_t>& read_attribute_response) const;
    /** @brief Interpret supported LTFS host attributes for LTO-5 or newer.
     * @return LTFS fields only when supported application-name evidence exists;
     * JSON null otherwise. Does not inspect or verify the magnetic-tape index.
     */
    nlohmann::ordered_json decode_ltfs(const MamAttributes& attributes, int lto_generation) const;
    /** @brief Interpret logical MAM fields without inventing unavailable RF data.
     * @details Includes validated tape.app.squiz values when attribute 0x1700 exists.
     * RF chip ID and raw mount-history pages are omitted on this input path.
     */
    nlohmann::ordered_json decode_mam_attributes(const MamAttributes& attributes) const;
private:
    /// Construct canonical metadata around interpreted cartridge fields.
    nlohmann::ordered_json with_metadata(const nlohmann::ordered_json& fields,const ReportMetadata& metadata) const;
    /** @brief Decode named optional MAM measurements and application metadata.
     * @details No hardware access. Capacity describes logical partition zero;
     * missing/invalid fields are omitted and 64-bit values remain lossless.
     */
    nlohmann::ordered_json decode_mam_details(const MamAttributes& attributes) const;
    MamAttributes decode_mam_pages(const std::vector<uint8_t>& memory,bool& rejected) const;
    /** Decode once, distinguishing absent application data from a rejected page. */
    nlohmann::ordered_json decode_image(const std::vector<uint8_t>& memory,const MamAttributes& attributes,bool& rejected) const;
    nlohmann::ordered_json decode_pages(const std::vector<uint8_t>& memory) const;
};
}
