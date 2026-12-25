// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
use crate::{parse_report, raw_image_size};
use std::{panic, ptr, slice};

/// Validate exactly `len` bytes of JSON. See `squiz/rust_ffi.h` for the C ABI.
///
/// # Safety
/// The caller must provide readable input and writable error buffers of the
/// specified sizes. The buffers must not overlap.
#[no_mangle]
pub unsafe extern "C" fn squiz_rust_validate_report_v1(
    input: *const u8,
    len: usize,
    error: *mut u8,
    error_capacity: usize,
) -> i32 {
    if (input.is_null() && len != 0)
        || (error.is_null() && error_capacity != 0)
        || len > isize::MAX as usize
        || error_capacity > isize::MAX as usize
    {
        return 2;
    }

    let result = panic::catch_unwind(|| {
        let bytes = if len == 0 { &[] } else { unsafe { slice::from_raw_parts(input, len) } };
        match parse_report(bytes) {
            Ok(_) => (0, String::new()),
            Err(error) => (1, error.to_string()),
        }
    });
    let (status, message) = match &result {
        Ok((status, message)) => (*status, message.as_str()),
        Err(_) => (2, "Internal Rust report validation error"),
    };
    if error_capacity != 0 {
        let mut count = message.len().min(error_capacity - 1);
        while !message.is_char_boundary(count) {
            count -= 1;
        }
        unsafe {
            ptr::copy_nonoverlapping(message.as_ptr(), error, count);
            error.add(count).write(0);
        }
    }
    status
}

/// Get the required image size. Zero indicates an invalid or unsupported header.
///
/// # Safety
/// The caller must supply readable memory for the full length.
#[no_mangle]
pub unsafe extern "C" fn squiz_rust_raw_image_size_v1(input: *const u8, len: usize) -> usize {
    if input.is_null() || len < 32 || len > isize::MAX as usize {
        return 0;
    }
    panic::catch_unwind(|| raw_image_size(unsafe { slice::from_raw_parts(input, len) }).unwrap_or(0))
        .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validates_arguments_and_truncates_error() {
        let mut error = [0xff; 4];
        assert_eq!(unsafe {
            squiz_rust_validate_report_v1(ptr::null(), 1, ptr::null_mut(), 0)
        }, 2);
        assert_eq!(unsafe {
            squiz_rust_validate_report_v1(b"{".as_ptr(), 1, error.as_mut_ptr(), error.len())
        }, 1);
        assert_eq!(error[3], 0);
    }
}
