// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cli_report.cpp
 * @brief Create and save shared cartridge-only JSON reports.
 * @details Supplies only scanner metadata to libsquiz without duplicating CM interpretation. Filenames use a verified CMID or generated event UUID; report replacement uses a temporary file and cleanup on failure. Hardware access and CM updates belong to other layers.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cli_report.h"
#include <squiz/report.hpp>
#include <boost/uuid/string_generator.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
namespace squiz::cli {
Json make_report(const MamAttributes& attributes,const std::string& scanner,
    const std::map<uint8_t,MamAttributes>& partitions,TruthValue leader){
    ReportMetadata metadata;metadata.scanner=scanner;metadata.schema_version="1.0";
    metadata.software_version=LTO_SQUIZ_VERSION;metadata.transport=ScanTransport::Scsi;
    metadata.read_status=ReadStatus::Complete;metadata.cm_updated=TruthValue::False;
    metadata.leader_loaded=leader;
    const auto input=partitions.empty()?std::map<uint8_t,MamAttributes>{{0,attributes}}:partitions;
    return CmDecoder{}.parse_json(CmDecoder{}.create_json(CmRead{input,{}},metadata));
}
std::string cm_read_summary(const Json& report){
    const auto app=report.value("tape",Json::object()).value("app",Json::object());
    const bool is_ltfs=app.contains("ltfs") && app["ltfs"].value("isltfs",false);
    const bool has_squiz=app.contains("squiz") && !app["squiz"].empty();
    return std::string("CM read: LTFS: ")+(is_ltfs?"detected":"not detected")+
        "; Squiz CM data: "+(has_squiz?"present":"not detected");
}
std::string report_filename(const Json& report){
    const auto chip=report.value("tape",Json::object()).value("cm",Json::object()).value("chipid",std::string{});
    if(chip.size()==8 && chip.find_first_not_of("0123456789ABCDEF")==std::string::npos)return chip+report_file_extension;
    // Without a verified CMID, each event needs its own name to prevent collisions.
    const auto event=report.at("metadata").at("eventid").get<std::string>();
    boost::uuids::string_generator{}(event); // Validate before treating it as a filename.
    return "scan-"+event+report_file_extension;
}
std::filesystem::path save_report(const Json& report,const std::filesystem::path& directory){
    std::filesystem::create_directories(directory);
    const auto file=report_filename(report);
    const auto path=directory/std::filesystem::u8path(file);
    const auto temp=directory/std::filesystem::u8path("."+file+"."+report.at("metadata").at("eventid").get<std::string>()+".tmp");
    try{
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if(!out)throw std::runtime_error("Cannot create report file");
        const auto json=report.dump(2)+"\n";out.write(json.data(),static_cast<std::streamsize>(json.size()));out.close();
        if(!out)throw std::runtime_error("Cannot finish report file");
        std::filesystem::rename(temp,path);
    }catch(...){std::error_code ec;std::filesystem::remove(temp,ec);throw;}
    return path;
}
}
