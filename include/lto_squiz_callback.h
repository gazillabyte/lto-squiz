/* Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT */
/**
 * @file include/lto_squiz_callback.h
 * @brief Declare the vendor callback lifecycle and streamed-JSON C ABI.
 * @details Defines initialization, scan notification, optional returned UTF-8 message and orderly shutdown using caller-owned buffers. Dummy initialization suppresses scan/shutdown processing. Callback implementations must keep allocation and exceptions within their own module and must not assume DllMain is the application lifecycle hook.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#ifndef LTO_SQUIZ_CALLBACK_H
#define LTO_SQUIZ_CALLBACK_H
#include <stdint.h>
#include <objidl.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Callback ABI v2: exact C exports, __cdecl, same architecture as LTO Squiz.
 * Never throw across this boundary. Initialize/scan/shutdown are serialized
 * on the same worker thread, outside DllMain and outside the tray process. */
enum lto_squiz_callback_result { RESULT_ERROR = -1, RESULT_OK = 0, RESULT_DUMMY = 1 };
#define LTO_SQUIZ_CALLBACK_ABI_VERSION 2u
#define LTO_SQUIZ_CALLBACK_MESSAGE_CAPACITY 4096u
/* Required only for active DLLs. Version 1 scan signatures are incompatible. */
uint32_t __cdecl get_callback_api_version(void);
typedef uint32_t (__cdecl *lto_squiz_callback_version_fn)(void);
/* Only RESULT_OK activates callbacks. RESULT_DUMMY disables them without
 * calling on_cm_scanned or shutdown; initialize must leave no resources
 * requiring shutdown when it returns DUMMY, ERROR, or any other value. */
int32_t __cdecl initialize(void);
typedef int32_t (__cdecl *lto_squiz_callback_initialize_fn)(void);
/* JSON is a borrowed in-memory IStream positioned at byte zero, containing
 * the exact saved UTF-8 bytes (no extra NUL). Read until EOF; do not Release
 * or retain this stream. This private copy cannot alter the saved report.
 * message_utf8 is a caller-owned zero-initialized output buffer. Optionally
 * write a NUL-terminated UTF-8 message for the completion balloon, or leave
 * it empty. message_capacity includes the NUL and is currently 4096 bytes.
 * No credentials are supplied. Return RESULT_OK or RESULT_ERROR; a valid
 * message is displayed with either result. Never return allocated memory. */
int32_t __cdecl on_cm_scanned(IStream* json_stream, char* message_utf8, uint32_t message_capacity);
typedef int32_t (__cdecl *lto_squiz_callback_scan_fn)(IStream*,char*,uint32_t);
/* Called once after successful initialization on normal shutdown, before
 * unloading. Not guaranteed after a crash, timeout or forced termination. */
void __cdecl shutdown(void);
typedef void (__cdecl *lto_squiz_callback_shutdown_fn)(void);
#ifdef __cplusplus
}
#endif
#endif
