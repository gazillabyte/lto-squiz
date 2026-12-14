/* Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT */
/**
 * @file include/lto_squiz_detector.h
 * @brief Declare the public reader discovery, raw-read and optional raw-write C ABI.
 * @details All buffers and ownership remain with the caller; exact export names and architecture/calling convention must match. Identification/read exports never program CM. The separate write extension requires permission equal to one, stable chip/before-image identity and verified block/full readback; a failure may leave partially programmed data.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#ifndef LTO_SQUIZ_DETECTOR_H
#define LTO_SQUIZ_DETECTOR_H
#include <stdint.h>
#include <wchar.h>
#ifdef __cplusplus
extern "C" {
#endif
/** ABI v1: exact export name "check", C calling convention (__cdecl).
 * name_capacity counts UTF-16 wchar_t code units, including the terminator.
 * Return 1 only for an attached supported reader and a nonempty terminated
 * name; 0 for a miss; -1 for failure/insufficient capacity. Never throw across
 * this boundary. The caller owns the buffer; no memory crosses DLL heaps.
 * All detectors and the host must have the same process architecture.
 */
typedef int32_t (__cdecl *lto_squiz_check_fn)(wchar_t* name, uint32_t name_capacity);
int32_t __cdecl check(wchar_t* name, uint32_t name_capacity);
/** Optional lifecycle export for DLLs retaining a reader session. The host
 * calls this outside the loader lock before FreeLibrary. Restore reader
 * configuration and release PC/SC handles here, never in DllMain. */
typedef void (__cdecl *lto_squiz_close_reader_fn)(void);
void __cdecl close_reader(void);
/** Optional ABI extension, exact export "detect_cm". Called only after a
 * successful check(), while the same DLL is still loaded. reader_name is the
 * name returned by check(). The output is a human-readable diagnostic.
 * Return 1 for a positively identified LTO-CM, 0 when none is detected, -1 on
 * reader/transport/protocol error. All buffers are caller-owned, UTF-16, and
 * capacities include the terminator. Never write cartridge memory or throw.
 */
typedef int32_t (__cdecl *lto_squiz_detect_cm_fn)(const wchar_t* reader_name,
    wchar_t* details, uint32_t details_capacity);
int32_t __cdecl detect_cm(const wchar_t* reader_name, wchar_t* details, uint32_t details_capacity);
/** Structured identity for the most recent successful detect_cm call on this
 * thread. This adds no RF operation. Set struct_size before get_cm_info().
 * Returns 1 when populated, 0 if no identity is cached, -1 for invalid inputs.
 */
typedef struct lto_squiz_cm_info {
    uint32_t struct_size;
    uint16_t type;
    uint8_t serial[4];
} lto_squiz_cm_info;
typedef int32_t (__cdecl *lto_squiz_get_cm_info_fn)(const wchar_t* reader_name, lto_squiz_cm_info* info);
int32_t __cdecl get_cm_info(const wchar_t* reader_name, lto_squiz_cm_info* info);
/** Optional raw-memory export. expected_chip_id prevents reading a replacement
 * tape after polling. The DLL returns unmodified CM memory bytes only. The EXE
 * owns all interpretation. 1 = complete read, 0 = absent/changed chip,
 * -1 = error. bytes_written is zero on failure. No partial read is a success.
 */
typedef int32_t (__cdecl *lto_squiz_read_cm_fn)(const wchar_t* reader_name,
    const uint8_t* expected_chip_id, uint8_t* memory, uint32_t memory_capacity,
    uint32_t* bytes_written, wchar_t* details, uint32_t details_capacity);
int32_t __cdecl read_cm(const wchar_t* reader_name, const uint8_t* expected_chip_id,
    uint8_t* memory, uint32_t memory_capacity, uint32_t* bytes_written,
    wchar_t* details, uint32_t details_capacity);
/** Optional explicit programming extension. Host owns interpretation/allocation.
 * requested MUST equal 1. Compare the complete before-image and chip identity;
 * verify every programmed block and the complete after-image. Never retry.
 * 1=verified, -1=failure/unsupported. Failure may have programmed some bytes. */
typedef int32_t (__cdecl *lto_squiz_write_cm_fn)(const wchar_t*,const uint8_t*,
    const uint8_t*,const uint8_t*,uint32_t,const uint16_t*,uint32_t,uint32_t,wchar_t*,uint32_t);
int32_t __cdecl write_cm(const wchar_t*,const uint8_t*,const uint8_t*,const uint8_t*,
    uint32_t,const uint16_t*,uint32_t,uint32_t,wchar_t*,uint32_t);
#ifdef __cplusplus
}
#endif
#endif
