// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/json_upload.h
 * @brief Deliver JSON over verified HTTPS using libcurl.
 * @details Validates endpoint URLs, configures bounded requests and optional Basic authentication, and reports HTTP status separately from transport failure. Caller callbacks handle cancellation/progress; no endpoint means no delivery. This layer does not scan media, write CM or decide whether a report should be persisted.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace squiz {
/** @brief Read-only selection fields returned by the authenticated inventory service. */
struct UnassignedTape { std::string uuid,manufacturer,manufacturedate,barcode,cmid,generation; };
struct InventoryRequest { std::string url,user,password,ca_bundle; };
/** @brief Require HTTPS and a common origin when the two services share credentials. */
void validate_inventory_url(const std::string& url,const std::string& upload_url);
/** @brief Fetch all pages without following redirects. Reject incomplete or inconsistent lists. */
std::vector<UnassignedTape> fetch_unassigned(const InventoryRequest&,
    const std::function<bool()>& cancelled={},const std::function<void(long)>& status_log={});
struct JsonUpload {
    std::string url,user,password,json,event_id,filename,ca_bundle;
};
/** @brief HTTP result plus the endpoint's structured acknowledgement.
 * HTTP 2xx and accepted=true are both required; protocol/transport errors fail.
 */
struct JsonUploadResult {
    long status{};
    std::string error;
    bool accepted{};
    std::string outcome,message;
    std::vector<std::string> notes;
    std::string diagnostic;
    bool successful() const {return status>=200 && status<300 && error.empty() && accepted;}
};
/** @brief Format validated endpoint text for notifications without raw response dumps. */
std::string upload_receipt_text(const JsonUploadResult& result);
/** @brief Format a single log record using only known receipt fields and the scan event ID. */
std::string upload_log_line(const JsonUploadResult&,const std::string& event_id);
void validate_upload_url(const std::string& url);
JsonUploadResult upload_json(const JsonUpload& request,const std::function<bool()>& cancelled={},
    const std::function<void(uint64_t,uint64_t)>& progress={});
}
