// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/src/report.cpp
 * @brief Build the common ordered JSON envelope and source provenance.
 * @details Combines decoded fields with caller-supplied reader, event and UTC capture metadata. Raw reports must match detected chip identity; MAM reports omit unavailable RF-only fields. Optional drive/library provenance and physical barcode fallback are attached without altering existing MAM barcode precedence.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <squiz/report.hpp>
#include <stdexcept>

namespace squiz {
namespace {
using Json = nlohmann::ordered_json;
Json envelope(const CmCapture& capture, const Json& fields) {
    if (capture.reader_name.empty() || capture.event_id.empty() || capture.captured_at.empty())
        throw std::runtime_error("Reader and capture metadata are required to create CM JSON");
    Json report = {{"creator","LTO Squiz"},{"schemaversion","1.0"},
        {"eventid",capture.event_id},{"capturedat",capture.captured_at},{"reader",capture.reader_name}};
    for (const auto& [key,value] : fields.items()) report[key] = value;
    return report;
}
void put(Json& object, const char* key, const std::string& value) {
    if (!value.empty()) object[key] = value;
}
void add_source(Json& report, const ReportSource& input) {
    Json source = {{"transport","scsi-mam"}};
    put(source,"device",input.device);
    Json drive = Json::object();
    put(drive,"manufacturer",input.drive.manufacturer);
    put(drive,"model",input.drive.model);
    put(drive,"revision",input.drive.revision);
    put(drive,"serial",input.drive.serial);
    if (!drive.empty()) source["drive"] = std::move(drive);
    if (input.library) {
        const auto& library = *input.library;
        put(source,"changer",library.changer);
        if (library.storage_element >= 0) source["storageelement"] = library.storage_element;
        if (library.drive_element >= 0) source["driveelement"] = library.drive_element;
        if (library.return_element >= 0 && library.return_element != library.storage_element)
            source["returnelement"] = library.return_element;
        put(source,"barcode",library.barcode);
        if (!library.barcode.empty() && !report.contains("barcode"))
            report["barcode"] = {{"value",library.barcode},{"source","changer primary volume tag"}};
    }
    // Preserve the decoder-only document when no provenance was supplied.
    if (source.size() > 1) report["source"] = std::move(source);
}
}
nlohmann::ordered_json ReportBuilder::from_raw_cm(const std::vector<uint8_t>& memory,
    const CmCapture& capture, const MamAttributes& attributes) const {
    const auto fields = CmDecoder{}.decode(memory,attributes);
    if (fields.at("tape").at("cm").at("chipid") != capture.expected_chip_id ||
        fields.at("tape").at("cm").at("type") != capture.expected_type)
        throw std::runtime_error("Raw CM header does not match the detected chip identity");
    return envelope(capture,fields);
}
nlohmann::ordered_json ReportBuilder::from_mam_attributes(const MamAttributes& attributes,
    const CmCapture& capture, const ReportSource& source) const {
    if (attributes.empty()) throw std::runtime_error("The tape drive returned no MAM attributes");
    auto report = envelope(capture,CmDecoder{}.decode_mam_attributes(attributes));
    const auto vendor=CmDecoder{}.decode_vendor_attributes(attributes,source.drive.manufacturer);
    if(!vendor.empty())report["vendor"]=vendor;
    add_source(report,source);
    return report;
}
nlohmann::ordered_json ReportBuilder::from_mam_response(const std::vector<uint8_t>& response,
    const CmCapture& capture, const ReportSource& source) const {
    return from_mam_attributes(CmDecoder{}.parse_mam_attributes(response),capture,source);
}
nlohmann::ordered_json ReportBuilder::from_mam_partitions(const std::map<uint8_t,MamAttributes>& partitions,
    const CmCapture& capture,const ReportSource& source) const {
    if(partitions.empty())throw std::runtime_error("No MAM partitions supplied");
    const auto& base=partitions.begin()->second;
    auto report=from_mam_attributes(base,capture,source);
    report["tape"].erase("capacity");
    if(report.contains("ltfs"))report["ltfs"].erase("volumecoherencyinformation");
    Json entries=Json::array();
    std::map<uint8_t,Json> vendor_fields;
    Json common=Json::object();bool first=true;
    for(const auto& [number,attributes]:partitions){
        const auto vendor=CmDecoder{}.decode_vendor_attributes(attributes,source.drive.manufacturer);
        auto fields=vendor.value("attributes",Json::object());vendor_fields[number]=fields;
        if(first){common=fields;first=false;}
        else for(auto it=common.begin();it!=common.end();){
            if(!fields.contains(it.key()) || fields[it.key()]!=it.value())it=common.erase(it);else ++it;
        }
    }
    report.erase("vendor");
    if(!common.empty())report["vendor"]={{"attributes",common}};
    for(const auto& [number,attributes]:partitions){
        if(attributes.empty())throw std::runtime_error("Empty MAM partition supplied");
        auto merged=base;
        for(const auto id:{0x0000,0x0001,0x080C})merged.erase(static_cast<uint16_t>(id));
        for(const auto& [id,value]:attributes)merged[id]=value;
        const auto decoded=CmDecoder{}.decode_mam_attributes(merged);
        Json entry={{"partition",number}};
        auto vendor=vendor_fields.at(number);for(const auto& [key,value]:common.items())vendor.erase(key);
        if(!vendor.empty())entry["vendor"]={{"attributes",std::move(vendor)}};
        if(decoded.contains("tape") && decoded["tape"].contains("capacity")){
            entry["capacity"]=decoded["tape"]["capacity"];
            entry["capacity"].erase("partition");
        }
        if(decoded.contains("ltfs") && decoded["ltfs"].contains("volumecoherencyinformation"))
            entry["volumecoherencyinformation"]=decoded["ltfs"]["volumecoherencyinformation"];
        entries.push_back(std::move(entry));
    }
    report["tape"]["partitions"]=std::move(entries);
    return report;
}
}
