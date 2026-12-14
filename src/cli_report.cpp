// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cli_report.cpp
 * @brief Adapt SCSI inquiry/inventory metadata into portable JSON reports.
 * @details Supplies capture timestamps and event UUIDs to libsquiz without duplicating CM interpretation. Stable filenames use sanitized cartridge identity plus a namespace UUID; report replacement uses a temporary file and cleanup on failure. Hardware access and CM updates belong to other layers.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cli_report.h"
#include <squiz/report.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
namespace squiz::cli {
namespace {
std::string uuid(){return boost::uuids::to_string(boost::uuids::random_generator()());}
std::string utc(std::chrono::system_clock::time_point now){
    const auto t=std::chrono::system_clock::to_time_t(now);std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm,&t);
#else
    gmtime_r(&t,&tm);
#endif
    std::ostringstream out;out<<std::put_time(&tm,"%Y-%m-%dT%H:%M:%S")<<'.'<<std::setw(3)<<std::setfill('0')
        <<std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count()%1000<<'Z';return out.str();
}
}
Json make_report(const MamAttributes& attributes,const scsi::Inquiry& drive,const std::string& device,
    const scsi::Element* slot,const std::string& changer,int drive_element,std::chrono::system_clock::time_point captured_at,
    const std::map<uint8_t,MamAttributes>& partitions){
    CmCapture capture{drive.vendor+" "+drive.product,uuid(),utc(captured_at),{},0};
    ReportSource source;
    source.device=device;
    source.drive={drive.vendor,drive.product,drive.revision,drive.serial};
    if(slot) source.library=LibrarySource{changer,slot->address,drive_element,slot->return_element,slot->barcode};
    return partitions.empty()?ReportBuilder{}.from_mam_attributes(attributes,capture,source):
        ReportBuilder{}.from_mam_partitions(partitions,capture,source);
}
std::string cm_read_summary(const Json& report){
    const auto ltfs=report.find("ltfs");
    const bool is_ltfs=ltfs!=report.end() && ltfs->is_object() && ltfs->value("isltfs",false);
    const auto tape=report.find("tape");
    const bool has_squiz=tape!=report.end() && tape->is_object() && tape->contains("squiz") &&
        (*tape)["squiz"].is_object() && !(*tape)["squiz"].empty();
    return std::string("CM read: LTFS: ")+(is_ltfs?"detected":"not detected")+
        "; Squiz CM data: "+(has_squiz?"present":"not detected");
}
std::string report_filename(const Json& report){
    const auto serial=report.value("tape",Json::object()).value("serial",std::string{});
    const auto source=report.value("source",Json::object());
    auto barcode=source.value("barcode",std::string{});
    if(barcode.empty() && !source.value("changer",std::string{}).empty()){
        const auto label=report.value("barcode",Json::object());
        if(label.value("source",std::string{})=="changer primary volume tag")barcode=label.value("value",std::string{});
    }
    const auto identity=barcode.empty()?serial:barcode;
    if(identity.empty())return "scan-"+report.at("eventid").get<std::string>()+report_file_extension;
    const auto vendor=report.at("tape").value("manufacturer",std::string{});
    std::string safe;
    for(unsigned char c:identity){
        if(safe.size()==48)break;
        safe+=((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='-' || c=='_')?char(c):'_';
    }
    // Stable, collision-resistant name without trusting media text as a path.
    boost::uuids::name_generator_sha1 name(boost::uuids::ns::url());
    const auto id=boost::uuids::to_string(name(barcode.empty()?"https://ltosquiz.app/tape/"+vendor+"\x1f"+serial:
        "https://ltosquiz.app/barcode/"+barcode));
    return "tape-"+safe+"-"+id+report_file_extension;
}
std::filesystem::path save_report(const Json& report,const std::filesystem::path& directory){
    std::filesystem::create_directories(directory);
    const auto file=report_filename(report);
    const auto path=directory/std::filesystem::u8path(file);
    const auto temp=directory/std::filesystem::u8path("."+file+"."+report.at("eventid").get<std::string>()+".tmp");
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
