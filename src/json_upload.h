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
namespace squiz {
struct JsonUpload {
    std::string url,user,password,json,event_id,filename,ca_bundle;
};
struct JsonUploadResult {long status{};std::string error;};
void validate_upload_url(const std::string& url);
JsonUploadResult upload_json(const JsonUpload& request,const std::function<bool()>& cancelled={},
    const std::function<void(uint64_t,uint64_t)>& progress={});
}
