// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/scsi_device.h
 * @brief Define and implement injectable SCSI identification and library workflows.
 * @details Parses bounded inquiry, element-status and MAM responses, maintains owned reservations and validates changer/drive mappings. Movement rechecks occupancy and barcode identity, waits for asynchronous unload, and returns an owned cartridge before report delivery. An optional in-drive callback supports CM updates before unloading; uncertain movement is never blindly retried.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
namespace squiz::scsi {
using Bytes=std::vector<uint8_t>;
struct Reply { Bytes data; Bytes sense; uint8_t status{}; };
class Device {
public:
    virtual ~Device()=default;
    virtual Reply execute(const Bytes& cdb,size_t allocation,unsigned timeout_seconds)=0;
    /** @brief Send one explicitly requested valid Squiz payload to the device.
     * @details Default implementations refuse. Native devices must also have
     * update permission enabled at open; this is not a general Data-Out API.
     * @param requested False must not cause any programming operation.
     */
    virtual Reply write_squiz(const Bytes&,unsigned,bool requested=false){
        (void)requested;throw std::runtime_error("This transport does not support Squiz CM programming");
    }
    /** @brief Apply a bounded, unsaved Control mode page for MAM-only autoload.
     * Default transports refuse. Only movement-enabled native devices support it;
     * this interface never writes tape data or cartridge application attributes.
     */
    virtual Reply select_mam_autoload(const Bytes&,unsigned){throw std::runtime_error("MAM-only autoload configuration is unsupported");}
};
std::unique_ptr<Device> open_device(const std::string& path,bool allow_movement=false,bool allow_cm_updates=false);
struct Sense {uint8_t key{},asc{},ascq{};};
Sense decode_sense(const Bytes& sense);
class Error: public std::runtime_error {
public:
    Sense sense;
    Error(const std::string& message,Sense detail):std::runtime_error(message),sense(detail){}
};
struct Identifier {uint8_t code_set{},type{};Bytes value;};
struct Inquiry {std::string vendor,product,revision,serial;uint8_t type{};std::vector<Identifier> identifiers;};
using Cancelled=std::function<bool()>;
using Pause=std::function<void()>;
Inquiry inquiry(Device& device);
void require_type(const Inquiry& info,uint8_t type);
void wait_ready(Device& device,unsigned timeout,const Cancelled& cancelled={},const Pause& pause={},bool library_insertion=false);
/** @brief Load or unload; on unload 5/53/02, allow removal on this nexus and retry once.
 * Requires movement-enabled transport. Never resets devices, clears reservations,
 * forces another initiator to unlock, or retries an uncertain robot move.
 */
void load(Device& device,bool loading,unsigned timeout,
    const std::function<void(const std::string&)>& log={});
/** @brief Current validated device-status observation, not a history of header reads. */
struct TapeStatus {bool valid{},transition{},present{},seated{},threaded{},mam_accessible{};};
/** @brief Read LOG SENSE 11h parameter zero; malformed replies are rejected. */
TapeStatus tape_status(Device& device);
/** @brief Log full-load/threading evidence; unsupported status is explicitly unknown. */
void report_header_load(Device& device,const std::function<void(const std::string&)>& log);
/// Called while the cartridge is seated and the caller holds the drive reservation.
using CartridgeReader=std::function<Bytes(Device&)>;
/// Read a live IBM CM prefix from buffer 05h or its alias 20h. No EOD copy.
Bytes read_cm_buffer(Device& device,uint8_t id,size_t allocation);
/** @brief Read MAM without normal LOAD/readiness; reject any observed threading.
 * Uses HOLD only to seat a present unseated cartridge. Requires verified autoload
 * protection before insertion; callers must not substitute full-load fallback.
 */
Bytes read_attributes_cm_only(Device& device,unsigned timeout,
    const std::function<void(const std::string&)>& log={},const Cancelled& cancelled={},const Pause& pause={},const CartridgeReader& reader={});
/** @brief Read an already-inserted cartridge under explicit full-load permission.
 * Default false refuses threaded or unsupported CM-only status. True permits
 * normal readiness/loading, with a diagnostic, only when CM-only is unavailable.
 */
Bytes read_attributes_with_policy(Device& device,unsigned timeout,bool allow_full_load=false,
    const std::function<void(const std::string&)>& log={},const Cancelled& cancelled={},const CartridgeReader& reader={});
Bytes read_attributes(Device& device,uint8_t partition=0);
/** @brief Read available MAM partition numbers without moving or writing media.
 * @return Contiguous partition numbers reported by READ ATTRIBUTE service action 3.
 * Unsupported service actions fall back to partition zero; other errors propagate.
 */
std::vector<uint8_t> mam_partitions(Device& device);
/** @brief Read MAM for a scan even if magnetic-media readiness reports a medium error.
 * @param device Caller-owned drive; no CM/tape-data writes are performed.
 * Library insertion mode requires caller-owned movement access/reservations.
 * @param timeout Readiness wait bound in seconds.
 * @param log Receives the original medium-error diagnostic before MAM is attempted.
 * @param cancelled Optional cancellation predicate checked during readiness waiting.
 * @param library_insertion Wait for robot insertion/autoload, issuing LOAD once
 * only if the drive explicitly reports initialization command required.
 * @return Complete READ ATTRIBUTE response, still requiring caller interpretation.
 * @throws Error On busy/reserved/hardware/read-attribute failures. Only a medium
 * error from TEST UNIT READY permits the separate, non-programming MAM attempt.
 */
Bytes read_attributes_for_scan(Device& device,unsigned timeout,
    const std::function<void(const std::string&)>& log={},const Cancelled& cancelled={},bool library_insertion=false,const CartridgeReader& reader={});
struct Element {
    uint16_t address{};
    uint8_t type{};
    bool full{},exception{},accessible{};
    std::string barcode;
    std::vector<Identifier> identifiers;
    int source_element{-1};
    int return_element{-1};
};
std::vector<Element> parse_elements(const Bytes& data);
std::vector<Element> inventory(Device& changer,bool identifiers=false);
bool matches(const Inquiry& drive,const Element& element);
bool drive_mapping_matches(Device& changer,const Inquiry& drive,uint16_t address);
void move(Device& changer,uint16_t transport,uint16_t source,uint16_t destination,unsigned timeout);
struct LibraryOptions {
    CartridgeReader reader; // Empty selects logical attributes for diagnostic callers.
    uint16_t drive_element{};
    int transport_element{-1};
    std::vector<uint16_t> slots;
    std::string barcode_filter{"*"};
    unsigned timeout{300};
    bool execute{},allow_unverified_mapping{},continue_on_error{},allow_startup_unload{},cm_only{true},allow_full_load{};
};
bool barcode_matches(const std::string& barcode,const std::string& pattern);
struct LibraryPlan {uint16_t transport{},drive{};std::vector<Element> slots;bool mapping_verified{};};
LibraryPlan plan_library(Device& changer,const Inquiry& drive,const LibraryOptions& options);
struct LibraryResult {size_t scanned{},failed{};};
using Loaded=std::function<void(const Element&,const Bytes&,std::chrono::system_clock::time_point)>;
using Scan=std::function<void(const Element&,const Bytes&,std::chrono::system_clock::time_point)>;
using Log=std::function<void(const std::string&)>;
class Reservation {
    Device& device_;
    Log log_;
    bool held_{};
public:
    Reservation(Device& device,const Log& log);
    ~Reservation();
    void release();
    Reservation(const Reservation&)=delete;
    Reservation& operator=(const Reservation&)=delete;
};
bool return_startup_tape(Device& changer,Device& drive,const Inquiry& identity,
    const LibraryOptions& options,const Log& log,const Cancelled& cancelled={});
LibraryResult scan_library(Device& changer,Device& drive,const LibraryPlan& plan,
    const LibraryOptions& options,const Scan& scan,const Log& log,const Cancelled& cancelled={},const Loaded& loaded={});
}
