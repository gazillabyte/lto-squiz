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
    bool successful() const {return status>=200 && status<300 && error.empty() && accepted;}
};
/** @brief Format validated endpoint text for notifications without raw response dumps. */
std::string upload_receipt_text(const JsonUploadResult& result);
void validate_upload_url(const std::string& url);
JsonUploadResult upload_json(const JsonUpload& request,const std::function<bool()>& cancelled={},
    const std::function<void(uint64_t,uint64_t)>& progress={});
}
