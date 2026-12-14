// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/json_upload_probe.cpp
 * @brief Validate json upload probe with isolated fixtures.
 * @details Provides a subprocess entry point for local HTTPS integration tests, keeping network error/status and URL-policy behavior observable without reader or tape hardware. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
// Integration-test helper; not installed or shipped.
#include "json_upload.h"
#include <nlohmann/json.hpp>
#include <iostream>
int main(int argc,char** argv){
    if(argc!=4)return 2;
    squiz::JsonUpload request{argv[1],"test-user","test-password",
        "{\"creator\":\"LTO Squiz\",\"label\":\"synthetic caf\u00e9\"}\n",
        "00000000-0000-4000-8000-000000000001","synthetic-report.squiz",std::string(argv[2])=="-"?"":argv[2]};
    try{
        const auto result=squiz::upload_json(request,[&]{return std::string(argv[3])=="cancel";});
        std::cout<<nlohmann::json({{"status",result.status},{"error",result.error}}).dump()<<'\n';return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
