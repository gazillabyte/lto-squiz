// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/include/squiz/application_data.hpp
 * @brief Encode, validate and plan version-1 Squiz CM application records.
 * @details Owns the 128-byte SQIZ layout, big-endian numeric fields, network-order UUIDs, ten-byte barcode, derived presence flags and CRC-32/ISO-HDLC. Explicit consent gates every update, foreign/corrupt/future records are refused, omitted registration patches are preserved and verified MAM callbacks are never retried after uncertain programming.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <array>
#include <optional>
#include <functional>
#include <squiz/decoder.hpp>
namespace squiz {
/// Project-selected vendor-specific host attribute; not a standards allocation.
inline constexpr uint16_t squiz_attribute_id=0x1700;
/// The on-media record size, including its final four-byte checksum.
inline constexpr size_t application_data_size=128;
/// RFC 9562/network-order UUID bytes; a nil value means unassigned.
using ApplicationUuid=std::array<uint8_t,16>;
/** @brief Presence bits derived from nonzero/nonempty optional fields.
 * @details Bits 7–15 are reserved. Decoding rejects unknown bits or any
 * disagreement between flags and values; flags do not grant permissions.
 */
enum ApplicationFlag:uint16_t {
    owner_present=1,reseller_present=2,order_present=4,dispatch_present=8,
    barcode_present=16,scan_uuid_present=32,scan_time_present=64
};
/** @brief Logical, naturally aligned representation of one Squiz record.
 * @details Never copy this structure directly to CM. Use explicit encoding
 * because UUID/numeric offsets are unaligned and host byte order may differ.
 * No string-to-UUID registration directory is defined by this type.
 */
struct ApplicationData {
    ApplicationUuid owner{},reseller{},order{},last_scan{};
    uint64_t dispatch_timestamp{},last_scan_timestamp{};
    std::string barcode;
    uint32_t update_counter{};
};
/** @brief Explicit scan update plus optional commercial-registration patches.
 * @details Missing patch values preserve existing fields; explicit nil/zero/
 * empty patches clear them. A scan UUID and positive UTC epoch time are required.
 * New records have nil commercial UUIDs until a caller explicitly assigns them.
 */
struct ApplicationUpdate {
    bool requested{false}; ///< False rejects updating before transport callbacks.
    ApplicationUuid last_scan{};
    uint64_t last_scan_timestamp{};
    // Omitted patch fields preserve registration; explicit zero/empty clears.
    std::optional<ApplicationUuid> owner,reseller,order;
    std::optional<uint64_t> dispatch_timestamp;
    std::optional<std::string> barcode;
    /// Fill an empty barcode only when no explicit barcode patch was supplied.
    /// A nonempty existing barcode always wins; this never enables an update.
    std::string fallback_barcode;
};
/** @brief Parse canonical 8-4-4-4-12 UUID text into network-order bytes.
 * @param text Canonical hexadecimal UUID text, case insensitive.
 * @return Sixteen bytes in the same order as the printed hexadecimal pairs.
 * @throws std::exception If the text is malformed; no version/issuer is inferred.
 */
ApplicationUuid application_uuid(const std::string& text);
/// Format UUID bytes as lowercase canonical text, without changing their order.
std::string application_uuid_string(const ApplicationUuid& uuid);
/// Derive bits 0–6 from assigned values; no reserved bits are produced.
uint16_t application_flags(const ApplicationData& data);
/** @brief Serialize a version-1 record and compute its CRC-32/ISO-HDLC.
 * @param data Logical values; barcode must fit ten printable ASCII bytes.
 * @return Exactly 128 bytes, with big-endian integers/CRC and zero padding.
 * @throws std::runtime_error If the barcode cannot be represented losslessly.
 * @note Encoding alone does not increment counters or authorize device I/O.
 */
std::vector<uint8_t> encode_application_data(const ApplicationData& data);
/** @brief Validate and decode one complete on-media Squiz record.
 * @param bytes Exactly 128 bytes, including checksum.
 * @return Logical values after checking magic, version, CRC, flags and padding.
 * @throws std::runtime_error On foreign, corrupt or unsupported records.
 */
ApplicationData decode_application_data(const std::vector<uint8_t>& bytes);
/** @brief Produce the next record without performing any hardware operation.
 * @param existing Absent bytes, exactly 128 zero bytes, or valid Squiz data.
 * @param update Explicit permission, scan identity/time and optional patches.
 * @return Encoded next record with counter incremented exactly once.
 * @throws std::runtime_error On missing consent, foreign/corrupt data, invalid
 * scan metadata, unsupported version, exhausted counter or invalid barcode.
 * @note An absent/all-zero record starts at zero; the first update stores one.
 */
std::vector<uint8_t> plan_application_update(const std::vector<uint8_t>& existing,const ApplicationUpdate& update);
/// Render lowercase JSON fields, omitting nil/zero/empty optional values.
nlohmann::ordered_json application_data_json(const ApplicationData& data);
/** @brief Read-only interpretation of private binary attribute 0x1700.
 * @return Valid Squiz JSON, or JSON null for absent, foreign or invalid data.
 * @note Lenient read-only omission must never be used as overwrite permission.
 */
nlohmann::ordered_json decode_squiz_attribute(const MamAttributes& attributes);
/// Caller-owned transport callback returning a fresh complete attribute snapshot.
using ReadMam=std::function<MamAttributes()>;
/// Caller-owned callback writing exactly one Squiz payload; must not retry.
using WriteSquiz=std::function<void(const std::vector<uint8_t>&)>;
/** @brief Apply an explicitly requested MAM update with stale/readback checks.
 * @param expected Complete attributes from the scanned cartridge, including
 * manufacturer and serial identity and any existing Squiz/read-only metadata.
 * @param update Requested update; false consent causes no transport callbacks.
 * @param read Returns fresh attributes before and after the one write.
 * @param write Programs the new 128-byte value into private attribute 0x1700.
 * @return Verified complete post-update attributes.
 * @throws std::exception On validation, transport, stale snapshot or verification
 * failure. Once write is called, failure may mean programming already occurred.
 * @warning The caller must hold the appropriate device access/reservation and
 * keep the same tape loaded. No retry, rollback or cross-host atomicity exists.
 */
MamAttributes update_mam_application(const MamAttributes& expected,const ApplicationUpdate& update,
    const ReadMam& read,const WriteSquiz& write);
/** @brief Build the single-attribute SCSI WRITE ATTRIBUTE parameter list.
 * @param payload Valid encoded Squiz record, checked before framing.
 * @return 137 bytes: length header, binary 0x1700 descriptor and 128-byte value.
 * @throws std::runtime_error If payload validation fails.
 */
std::vector<uint8_t> squiz_write_parameter_list(const std::vector<uint8_t>& payload);
/** @brief Immutable comparison baseline, candidate image and programming order.
 * @details This is a plan, not a write result. The transport must compare the
 * full current baseline, apply each block once and verify the full after-image.
 */
struct RawApplicationPlan {
    std::vector<uint8_t> before,after;
    std::vector<uint16_t> blocks;
};
/** @brief Plan the reviewed type-3 MAM002 RFID application-page update.
 * @param memory Complete 16,320-byte scanned image with valid tables/pages.
 * @param update Explicit consent and logical scan/registration patch.
 * @return Before/after images and low-address 32-byte block order; new page
 * contents/checks precede page-table activation.
 * @throws std::runtime_error On unsupported geometry/protection/layout,
 * noncanonical padding, foreign data, inadequate space or invalid metadata.
 * @warning No hardware is accessed. Multi-block programming is not atomic;
 * use a transport that compares identity/baseline and never retries blindly.
 */
RawApplicationPlan plan_raw_application_update(const std::vector<uint8_t>& memory,const ApplicationUpdate& update);
/** @brief Locate private Squiz bytes in a validated supported raw image.
 * @return Empty bytes when no private record exists; otherwise its raw value.
 * @throws std::runtime_error On unsupported/invalid layout or selectors.
 * @note A nonempty returned value is not proof of Squiz ownership; validate it.
 */
std::vector<uint8_t> raw_squiz_payload(const std::vector<uint8_t>& memory);
}
