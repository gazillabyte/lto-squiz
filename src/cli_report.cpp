// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cli_report.cpp
 * @brief Create and save shared cartridge-only JSON reports.
 * @details Supplies only scanner metadata to libsquiz without duplicating CM interpretation. Filenames use a verified CMID; report replacement uses a temporary file and cleanup on failure. Hardware access and CM updates belong to other layers.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cli_report.h"
#include <squiz/report.hpp>
#include <algorithm>
#include <fstream>
namespace squiz::cli {
scsi::CartridgeReader raw_reader(const scsi::Inquiry& drive){
    if(drive.type!=1 || drive.vendor!="IBM" || drive.product.rfind("ULT3580",0)!=0)
        throw std::runtime_error("No verified raw CM reader for "+drive.vendor+" "+drive.product+
            ". A CM-ID is required; logical MAM attributes cannot identify the chip");
    return [](scsi::Device& device){
        // IBM LTO SCSI Reference 6.7.2: 20h aliases 05h. Never use the EOD snapshot.
        uint8_t id=5;
        scsi::Bytes header;
        try{header=scsi::read_cm_buffer(device,id,32);}
        catch(const scsi::Error& e){
            if(e.sense.key!=5 || e.sense.asc!=0x24)throw;
            id=0x20;
            header=scsi::read_cm_buffer(device,id,32);
        }
        const auto size=CmDecoder::raw_image_size(header);
        auto memory=scsi::read_cm_buffer(device,id,size);
        const auto full_size=CmDecoder::raw_image_size(memory);
        if(full_size>size){
            auto full=scsi::read_cm_buffer(device,id,full_size);
            if(!std::equal(memory.begin(),memory.end(),full.begin()))
                throw std::runtime_error("CM changed while extending the LTO-10 read");
            memory=std::move(full);
        }
        if(!std::equal(header.begin(),header.end(),memory.begin()))
            throw std::runtime_error("CM header changed during READ BUFFER; cartridge identity uncertain");
        return memory;
    };
}
Json make_report(const scsi::Bytes& memory,const std::string& scanner,TruthValue leader,const std::string& previous){
    ReportMetadata metadata;metadata.scanner=scanner;metadata.schema_version="1.0";
    metadata.software_version=LTO_SQUIZ_VERSION;metadata.transport=ScanTransport::Scsi;
    metadata.read_status=ReadStatus::Complete;metadata.cm_updated=TruthValue::False;
    metadata.leader_loaded=leader;
    if(!previous.empty())metadata.cm_updated=TruthValue::True;
    return CmDecoder{}.parse_json(CmDecoder{}.create_json(CmRead{memory,previous},metadata));
}
std::string cm_read_summary(const Json& report){
    const auto app=report.value("tape",Json::object()).value("app",Json::object());
    const bool is_ltfs=app.contains("ltfs") && app["ltfs"].value("isltfs",false);
    const bool has_squiz=app.contains("squiz") && !app["squiz"].empty();
    return std::string("CM read: LTFS: ")+(is_ltfs?"detected":"not detected")+
        "; Squiz CM data: "+(has_squiz?"present":"not detected");
}
std::string report_filename(const Json& report){
    return CmDecoder::require_chip_id(report)+report_file_extension;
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
