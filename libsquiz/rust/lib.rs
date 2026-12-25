// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
//! Stateless LTO Squiz raw cartridge memory and report validation.

mod cm;
mod ffi;
mod report;

pub use cm::{raw_image_size, CmError};
pub use report::{parse_report, ReportError};
