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
#include <squiz/decoder.hpp>
#include <nlohmann/json.hpp>
#include <iostream>
int main(int argc,char** argv){
    if(argc!=4)return 2;
    std::vector<uint8_t> raw(4096);raw[0]=1;raw[1]=2;raw[2]=3;raw[3]=4;raw[4]=4;raw[5]=4;raw[7]=1;
    squiz::ReportMetadata metadata;metadata.scanner=u8"Synthetic caf\u00e9 reader";metadata.schema_version="1.0";
    metadata.transport=squiz::ScanTransport::Rfid;metadata.read_status=squiz::ReadStatus::Complete;
    const auto json=squiz::CmDecoder{}.create_json(squiz::CmRead{raw,{}},metadata);
    const auto report=squiz::CmDecoder{}.parse_json(json);
    squiz::JsonUpload request{argv[1],"test-user","test-password",json,
        report["metadata"]["eventid"].get<std::string>(),"01020304.squiz",std::string(argv[2])=="-"?"":argv[2]};
    try{
        if(std::string(argv[3])=="inventory"){
            nlohmann::json output;
            output["tapes"]=nlohmann::json::array();
            try{
                const auto tapes=squiz::fetch_unassigned({request.url,request.user,request.password,request.ca_bundle});
                for(const auto& tape:tapes)output["tapes"].push_back({tape.uuid,tape.cmid,tape.manufacturer,tape.manufacturedate,tape.barcode,tape.generation});
                output["success"]=true;
            }catch(const std::exception& e){output["success"]=false;output["error"]=e.what();}
            std::cout<<output.dump()<<'\n';
            return 0;
        }
        const auto result=squiz::upload_json(request,[&]{return std::string(argv[3])=="cancel";});
        std::cout<<nlohmann::json({{"log",squiz::upload_log_line(result,request.event_id)},{"status",result.status},{"error",result.error},{"success",result.successful()},{"accepted",result.accepted},{"outcome",result.outcome},{"message",result.message},{"notes",result.notes}}).dump()<<'\n';return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
