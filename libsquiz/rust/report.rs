// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
use serde_json::Value;
use std::fmt;

/// Why an upload failed the report contract.
#[derive(Debug)]
pub enum ReportError {
    Json(serde_json::Error),
    Contract(&'static str),
}

impl fmt::Display for ReportError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Json(error) => write!(f, "{error}"),
            Self::Contract(message) => f.write_str(message),
        }
    }
}

impl std::error::Error for ReportError {}

/// Parse a UTF-8 JSON report and validate the same structural landmarks as
/// the desktop validator. Additional application fields are preserved.
pub fn parse_report(bytes: &[u8]) -> Result<Value, ReportError> {
    let bytes = bytes.strip_prefix(b"\xef\xbb\xbf").unwrap_or(bytes);
    let report: Value = serde_json::from_slice(bytes).map_err(ReportError::Json)?;
    validate(&report)?;
    Ok(report)
}

fn validate(report: &Value) -> Result<(), ReportError> {
    use ReportError::Contract;

    let document = report.as_object().ok_or(Contract("Squiz report must be an object"))?;
    let metadata = document.get("metadata").and_then(Value::as_object)
        .ok_or(Contract("Squiz metadata object is missing"))?;
    let tape = document.get("tape").and_then(Value::as_object).filter(|value| !value.is_empty())
        .ok_or(Contract("Squiz tape object is missing or empty"))?;

    for key in ["creator", "scanner", "schemaversion", "eventid"] {
        let value = metadata.get(key).and_then(Value::as_str);
        if !value.is_some_and(|value| value.bytes().any(|c| !matches!(c, b' ' | b'\t' | b'\r' | b'\n'))) {
            return Err(Contract("Squiz metadata identity is incomplete"));
        }
    }
    if metadata.get("scantimestamp").and_then(Value::as_u64).is_none() {
        return Err(Contract("Squiz creation time must be nonnegative epoch seconds"));
    }
    if document.contains_key("source") || document.contains_key("vendor") {
        return Err(Contract("External enrichment sections are not supported"));
    }
    let chip_id = tape.get("cm").and_then(|cm| cm.get("chipid")).and_then(Value::as_str);
    if !chip_id.is_some_and(|id| id.len() == 8 && id.bytes().all(|c| matches!(c, b'0'..=b'9' | b'A'..=b'F'))) {
        return Err(Contract("Missing or invalid tape.cm.chipid: expected eight uppercase hexadecimal characters"));
    }
    if let Some(app) = tape.get("app") {
        let app = app.as_object().ok_or(Contract("Squiz applications must be an object"))?;
        for key in ["ltfs", "squiz"] {
            if app.get(key).is_some_and(|value| !value.is_object()) {
                return Err(Contract("Known application section must be an object"));
            }
        }
        if app.get("unknown").is_some_and(|value| !value.is_array()) {
            return Err(Contract("Unknown applications must be an array"));
        }
    }
    if let Some(usage) = document.get("usage") {
        let usage = usage.as_array().ok_or(Contract("Squiz usage must be an array"))?;
        if usage.iter().any(|mount| !mount.is_object()) {
            return Err(Contract("Squiz usage entries must be objects"));
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn validates_report_contract() {
        let report = json!({
            "metadata":{"creator":"LTO Squiz","scanner":"Synthetic","schemaversion":"1.0",
                        "eventid":"fixture","scantimestamp":0},
            "tape":{"cm":{"chipid":"010203AB"},"app":{"ltfs":{},"squiz":{},"unknown":[]}},
            "usage":[{}],
        });
        assert_eq!(parse_report(&serde_json::to_vec(&report).unwrap()).unwrap(), report);
        for (path, bad) in [
            ("/tape/cm/chipid", json!("010203ab")),
            ("/metadata/scantimestamp", json!(-1)),
            ("/metadata/scantimestamp", json!(1.0)),
            ("/metadata/scanner", json!(" \t")),
            ("/tape/app/ltfs", json!(false)),
            ("/tape/app/unknown", json!({})),
            ("/usage/0", json!(null)),
        ] {
            let mut invalid = report.clone();
            *invalid.pointer_mut(path).unwrap() = bad;
            assert!(parse_report(&serde_json::to_vec(&invalid).unwrap()).is_err(), "{path}");
        }
        assert!(parse_report(b"{").is_err());
    }
}
