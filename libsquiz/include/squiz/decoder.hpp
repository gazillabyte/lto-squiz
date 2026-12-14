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
/** @brief Caller-generated event metadata and expected raw chip identity.
 * @details Reader name, event ID and UTC capture text are mandatory for reports.
 * Expected chip ID/type are checked for raw memory, and unused for SCSI-only data.
 */
struct CmCapture {
    std::string reader_name;
    std::string event_id;
    std::string captured_at;
    std::string expected_chip_id;
    uint16_t expected_type{};
};
// Portable, stateless interpretation shared by applications and integrations.
// Reader transports supply bytes; this library interprets them and creates JSON.
class CmDecoder final {
public:
    /** @brief Describe private/vendor MAM attributes without opaque hex dumps.
     * @param attributes Logical MAM descriptors with format and access metadata.
     * @param drive_vendor Optional verified inquiry vendor for documented mappings.
     * @return Object of attributes keyed by verified names or stable attribute IDs.
     * Squiz and LTFS attributes already decoded elsewhere are excluded. Unknown
     * binary fields retain only ID/format/size/access metadata; printable text is
     * decoded using its declared encoding. No vendor identity is guessed.
     */
    nlohmann::ordered_json decode_vendor_attributes(const MamAttributes& attributes,
        const std::string& drive_vendor = {}) const;
    /** @brief Create pretty UTF-8 raw-CM JSON with a trailing newline.
     * @throws std::exception On invalid raw data, missing capture metadata or
     * identity mismatch. Equivalent to serializing ReportBuilder::from_raw_cm.
     */
    std::string create_json(const std::vector<uint8_t>& memory, const CmCapture& capture,
        const MamAttributes& attributes = {}) const;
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
     * @details Includes validated tape.squiz values when attribute 0x1700 exists.
     * RF chip ID and raw mount-history pages are omitted on this input path.
     */
    nlohmann::ordered_json decode_mam_attributes(const MamAttributes& attributes) const;
    /** @brief Create pretty UTF-8 MAM JSON with required capture metadata.
     * @throws std::exception On empty attributes or incomplete capture metadata.
     * @return Complete ordered report serialized with indentation and newline.
     */
    std::string create_mam_json(const MamAttributes& attributes, const CmCapture& capture) const;
private:
    /** @brief Decode named optional MAM measurements and application metadata.
     * @details No hardware access. Capacity describes logical partition zero;
     * missing/invalid fields are omitted and 64-bit values remain lossless.
     */
    nlohmann::ordered_json decode_mam_details(const MamAttributes& attributes) const;
    MamAttributes decode_mam_pages(const std::vector<uint8_t>& memory) const;
    nlohmann::ordered_json decode_pages(const std::vector<uint8_t>& memory) const;
};
}
