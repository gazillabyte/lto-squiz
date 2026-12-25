/* Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT */
/**
 * @file libsquiz/include/squiz/rust_ffi.h
 * @brief Declare the versioned C ABI for the Rust cartridge report library.
 * @details Both functions borrow caller-owned memory for the duration of the
 * call. No allocation, exception, reader handle or Rust type crosses the ABI.
 */
#ifndef SQUIZ_RUST_FFI_H
#define SQUIZ_RUST_FFI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Validate a UTF-8 Squiz report. Returns 0 for valid input, 1 for an
 * invalid report, or 2 for invalid arguments or an internal error.
 * Pass NULL/0 to omit error text. Otherwise the caller supplies the
 * writable buffer for a NUL-terminated UTF-8 message on valid arguments.
 * Input and error buffers must not overlap. The function retains neither.
 */
int32_t squiz_rust_validate_report_v1(const uint8_t *input, size_t length,
                                    uint8_t *error, size_t error_capacity);

/** Compute the transfer size from raw CM bytes. Returns zero on failure. */
size_t squiz_rust_raw_image_size_v1(const uint8_t *input, size_t length);

#ifdef __cplusplus
}
#endif

#endif
