// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
// Layout adaptation from LTO-CM-Analyzer, Copyright (c) 2019 Kevin (MIT).
use std::{collections::BTreeSet, fmt};

#[derive(Debug, PartialEq, Eq)]
pub enum CmError {
    IncompleteHeader,
    InvalidChipId,
    UnsupportedTransponder,
    UnknownCapacity,
    UnverifiedGeneration,
}

impl fmt::Display for CmError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(match self {
            Self::IncompleteHeader => "Raw CM header is incomplete",
            Self::InvalidChipId => "Raw CM serial check byte is invalid",
            Self::UnsupportedTransponder => "Unsupported CM transponder type",
            Self::UnknownCapacity => "Unknown CM size",
            Self::UnverifiedGeneration => "Cannot verify generation for 32 KiB CM, transfer size uncertain",
        })
    }
}

impl std::error::Error for CmError {}

/// Return the transfer length declared by a raw CM header. For a 32 KiB
/// chip, repeat with the initial 32,640-byte read to verify the generation
/// and determine whether another 96 bytes are needed.
pub fn raw_image_size(image: &[u8]) -> Result<usize, CmError> {
    if image.len() < 32 {
        return Err(CmError::IncompleteHeader);
    }
    if image[..4].iter().fold(0, |sum, value| sum ^ value) != image[4] {
        return Err(CmError::InvalidChipId);
    }
    if !matches!(be16(image, 6), Some(1..=3)) {
        return Err(CmError::UnsupportedTransponder);
    }
    match image[5] {
        4 => Ok(4096),
        8 => Ok(8160),
        16 => Ok(16320),
        32 if image.len() < 32640 => Ok(32640),
        32 => match manufacturer_type(image) {
            Some(0x0100) => Ok(32640),
            Some(0x0200) => Ok(32736),
            _ => Err(CmError::UnverifiedGeneration),
        },
        _ => Err(CmError::UnknownCapacity),
    }
}

fn be16(bytes: &[u8], position: usize) -> Option<u16> {
    let word = bytes.get(position..position + 2)?;
    Some(u16::from_be_bytes([word[0], word[1]]))
}

fn multiply(mut a: u8, mut b: u8) -> u8 {
    let mut result = 0;
    while b != 0 {
        if b & 1 != 0 {
            result ^= a;
        }
        let reduction = if a & 0x80 != 0 { 0x1d } else { 0 };
        a = (a << 1) ^ reduction;
        b >>= 1;
    }
    result
}

fn check_bytes(bytes: &[u8]) -> bool {
    if bytes.len() < 4 {
        return false;
    }
    let (payload, expected) = bytes.split_at(bytes.len() - 4);
    let a201 = (0..201).fold(1, |value, _| multiply(value, 2));
    let a246 = (0..246).fold(1, |value, _| multiply(value, 2));
    let mut check = [0; 4];
    for &byte in payload {
        let feedback = byte ^ check[0];
        let first = multiply(feedback, a201);
        check = [check[1] ^ first, check[2] ^ multiply(feedback, a246), check[3] ^ first, feedback];
    }
    check == expected
}

fn manufacturer_type(image: &[u8]) -> Option<u16> {
    let start = 36;
    let first = usize::from(be16(image, start + 2)?);
    if first < start + 12 || first > image.len() {
        return None;
    }
    let mut seen = BTreeSet::new();
    let mut previous = first;
    let mut manufacturer = None;
    for position in (start..=first - 8).step_by(4) {
        let word = be16(image, position)?;
        let id = word & 0x0fff;
        let address = usize::from(be16(image, position + 2)?);
        if address < previous || address > image.len() {
            return None;
        }
        previous = address;
        if id == 0x0fff {
            return if word == 0x0fff && check_bytes(&image[start..position + 8]) {
                manufacturer
            } else {
                None
            };
        }
        if id >= 0x0ffc {
            continue;
        }
        let next = usize::from(be16(image, position + 6)?);
        if next > image.len() || next.checked_sub(address)? < 8 || !seen.insert(id) {
            return None;
        }
        let length = usize::from(be16(image, address + 2)?);
        if length < 8 || length > next - address || be16(image, address)? != word {
            return None;
        }
        if id == 1 && word >> 12 <= 2 && length == 64 && check_bytes(&image[address..address + length]) {
            manufacturer = Some(be16(image, address + 22)? & 0x3fff);
        }
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn checks_header_and_refuses_unverified_large_image() {
        let mut image = vec![0; 32];
        image[..8].copy_from_slice(&[1, 2, 3, 4, 4, 4, 0, 1]);
        for (kib, bytes) in [(4, 4096), (8, 8160), (16, 16320), (32, 32640)] {
            image[5] = kib;
            assert_eq!(raw_image_size(&image), Ok(bytes));
        }
        image.resize(32640, 0);
        assert_eq!(raw_image_size(&image), Err(CmError::UnverifiedGeneration));
        image[4] ^= 1;
        assert_eq!(raw_image_size(&image), Err(CmError::InvalidChipId));
    }
}
