// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/src/cm_decode.cpp
 * @brief Interpret raw cartridge memory and logical SCSI MAM attributes.
 * @details Performs bounded header/page and attribute decoding, derives tape identity/generation/usage and recognizes LTFS only from supported evidence. Missing or invalid optional values are omitted instead of invented. Shared report creation validates capture identity and includes valid Squiz application data under tape.squiz without performing hardware I/O.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <squiz/decoder.hpp>
#ifdef LIBSQUIZ_USE_RUST_VALIDATOR
#include <squiz/rust_ffi.h>
#endif
#include <squiz/cm_geometry.hpp>
#include <squiz/report.hpp>
#include <squiz/application_data.hpp>
#include "mam_fields.hpp"
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <chrono>
#include <algorithm>
#include <array>
#include <iomanip>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
namespace squiz {
namespace {
using Json = nlohmann::ordered_json;
using Bytes = std::vector<uint8_t>;
Json lowercase_keys(Json value) {
    if (value.is_object()) {
        Json object=Json::object();
        for (auto& [key,field]:value.items()) {
            auto lower=key;
            for (auto& c:lower) if (c>='A' && c<='Z') c=static_cast<char>(c-'A'+'a');
            object[lower]=lowercase_keys(std::move(field));
        }
        return object;
    }
    if (value.is_array()) for (auto& field:value) field=lowercase_keys(std::move(field));
    return value;
}
bool remove_empty(Json& value) {
    if (value.is_object() || value.is_array()) {
        for (auto it = value.begin(); it != value.end();) {
            if (remove_empty(it.value())) it = value.erase(it);
            else ++it;
        }
        return value.empty();
    }
    return value.is_null() || (value.is_string() && value.get_ref<const std::string&>().empty());
}
uint16_t be16(const Bytes& b, size_t p) { return static_cast<uint16_t>((b.at(p)<<8)|b.at(p+1)); }
uint32_t be32(const Bytes& b, size_t p) { return (uint32_t(b.at(p))<<24)|(uint32_t(b.at(p+1))<<16)|(uint32_t(b.at(p+2))<<8)|b.at(p+3); }
std::string hex(const Bytes& bytes) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setfill('0');
    for (auto value : bytes) out << std::setw(2) << unsigned(value);
    return out.str();
}
std::string ascii(const Bytes& bytes) {
    std::string value(bytes.begin(), bytes.end());
    while (!value.empty() && (value.back() == ' ' || value.back() == '\0')) value.pop_back();
    if (std::any_of(value.begin(), value.end(), [](unsigned char c) { return c < 32 || c > 126; }))
        throw std::runtime_error("Invalid ASCII attribute");
    return value;
}
Json text(const MamAttributes& attributes, uint16_t id, size_t expected, uint8_t format = 1) {
    const auto it = attributes.find(id);
    if (it == attributes.end() || it->second.format != format || it->second.bytes.size() != expected) return nullptr;
    try { return ascii(it->second.bytes); } catch (...) { return nullptr; }
}
Json uuid(const MamAttributes& attributes, uint16_t id) {
    auto value = text(attributes, id, 36, 0);
    static const std::regex pattern("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$");
    return value.is_string() && std::regex_match(value.get<std::string>(), pattern) ? value : Json(nullptr);
}
std::string integer_string(const Bytes& bytes, size_t begin, size_t count) {
    if (count > 8) throw std::runtime_error("Integer is too large");
    uint64_t value{};
    for (size_t i = begin; i < begin+count; ++i) value = (value<<8)|bytes.at(i);
    return std::to_string(value);
}
}
MamAttributes CmDecoder::parse_mam_attributes(const Bytes& data) const {
    if (data.size() < 4 || be32(data,0) != data.size()-4) throw std::runtime_error("Incomplete MAM attribute response");
    MamAttributes attributes;
    for (size_t p = 4; p < data.size();) {
        if (data.size()-p < 5) throw std::runtime_error("Truncated MAM attribute descriptor");
        const auto id = be16(data,p), size = be16(data,p+3);
        if (size > data.size()-p-5 || attributes.count(id)) throw std::runtime_error("Invalid MAM descriptor length or duplicate ID");
        attributes.emplace(id, MamAttribute{static_cast<uint8_t>(data[p+2]&3), Bytes(data.begin()+p+5,data.begin()+p+5+size),bool(data[p+2]&0x80)});
        p += 5+size;
    }
    return attributes;
}
Json CmDecoder::decode_ltfs(const MamAttributes& a, int generation) const {
    Json result = {{"eligible", generation > 0 ? Json(generation >= 5) : Json(nullptr)}, {"isLTFS", nullptr},
        {"evidence", "MAM attributes unavailable"}, {"applicationVendor", text(a,0x0800,8)},
        {"applicationName", text(a,0x0801,32)}, {"applicationVersion", text(a,0x0802,8)},
        {"applicationFormatVersion", text(a,0x080B,16)}, {"userMediumTextLabel", nullptr},
        {"volumeChangeReference", nullptr}, {"volumeCoherencyInformation", nullptr},
        {"volumeUUID", uuid(a,0x0820)}, {"mediaPoolUUID", uuid(a,0x0821)}, {"volumeLockState", nullptr}};
    if (generation > 0 && generation < 5) { result["isLTFS"] = false; result["evidence"] = "LTO generation is below 5"; }
    else if (generation >= 5 && result["applicationName"].is_string()) {
        const auto name = result["applicationName"].get<std::string>();
        result["isLTFS"] = name == "LTFS" || name.rfind("LTFS ",0) == 0;
        result["evidence"] = "MAM application-name marker (not a tape-index verification)";
    }
    const auto host=detail::application_fields(a);
    auto vcr = a.find(0x0009);
    if (vcr != a.end() && vcr->second.format == 0 && !vcr->second.bytes.empty()) {
        const auto& bytes = vcr->second.bytes;
        const bool reliable = !std::all_of(bytes.begin(),bytes.end(),[](auto c){return c == 0;}) &&
            !std::all_of(bytes.begin(),bytes.end(),[](auto c){return c == 0xFF;});
        result["volumeChangeReference"] = {{"value",detail::decimal(bytes,0,bytes.size())},{"reliable",reliable}};
    }
    auto lock = a.find(0x1623);
    if (lock != a.end() && lock->second.format == 0 && lock->second.bytes.size() == 1) {
        const auto code = lock->second.bytes[0];
        const char* labels[] = {"unlocked","locked_by_user","permanent_write_error_unspecified","permanently_locked_by_user",
            "permanent_write_error_data_partition","permanent_write_error_index_partition","permanent_write_error_both_partitions"};
        result["volumeLockState"] = {{"code",code},{"meaning",code <= 6 ? labels[code] : "unknown"}};
    }
    auto vci = a.find(0x080C);
    if (vci != a.end() && vci->second.format == 0) {
        const auto& b = vci->second.bytes;
        if (!b.empty() && b.size() >= size_t(1+b[0]+18)) {
            const size_t n = b[0], p = 1+n;
            const auto length = be16(b,p+16);
            if (b.size() == p+18+length) {
                Json value = {{"indexGeneration",integer_string(b,p,8)},{"indexBlock",integer_string(b,p+8,8)}};
                if(n){
                    const auto recorded=detail::decimal(b,1,n);
                    if(result["volumeChangeReference"].is_object()){
                        const bool matches=recorded==result["volumeChangeReference"]["value"].get<std::string>();
                        value["changeReferenceMatches"]=matches;
                        if(!matches)value["recordedChangeReference"]=recorded;
                    }else value["recordedChangeReference"]=recorded;
                }
                if (length >= 43 && std::equal(b.begin()+p+18,b.begin()+p+22,"LTFS") && b[p+22] == 0 && b[p+59] == 0) {
                    MamAttributes candidate{{0x0820,{0,Bytes(b.begin()+p+23,b.begin()+p+59)}}};
                    auto recorded=uuid(candidate,0x0820);
                    if(recorded.is_string()){
                        auto canonical=result["volumeUUID"];
                        if(canonical.is_string()){
                            auto left=canonical.get<std::string>(),right=recorded.get<std::string>();
                            for(auto* s:{&left,&right})for(auto& c:*s)if(c>='A' && c<='F')c+=char('a'-'A');
                            value["volumeUUIDMatches"]=left==right;
                            if(left!=right)value["recordedVolumeUUID"]=recorded;
                        }else result["volumeUUID"]=recorded;
                    }
                    value["acsiVersion"] = b[p+60];
                }
                result["volumeCoherencyInformation"] = std::move(value);
            }
        }
    }
    // Only expose LTFS metadata when a supported generation and a valid LTFS
    // application marker establish its presence. Missing data is not a negative
    // LTFS status to publish in the report or notification.
    if (generation < 5 || result["isLTFS"] != true) return nullptr;
    remove_empty(result);
    auto named=lowercase_keys(std::move(result));
    for(const auto& [key,value]:host.items())named[key]=value;
    return named;
}
namespace {
/** @brief Group recognized application formats and retain unknown host descriptors losslessly.
 * Raw hex preserves every payload byte, including NULs and invalid text. Standard
 * drive/media attributes are excluded; only host application descriptors are collected.
 */
void group_applications(Json& document,const MamAttributes& attributes) {
    Json app=Json::object();
    if(document.contains("ltfs")){app["ltfs"]=std::move(document["ltfs"]);document.erase("ltfs");}
    if(document.contains("tape") && document["tape"].contains("squiz")){
        app["squiz"]=std::move(document["tape"]["squiz"]);document["tape"].erase("squiz");
    }
    // Standard host labels have meaning even without an LTFS signature.
    const auto standard=detail::application_fields(attributes);
    if(!app.contains("ltfs"))for(const auto& [key,value]:standard.items())app[key]=value;
    Json unknown=Json::array();
    for(const auto& [id,attribute]:attributes) {
        if(id<0x0800 || (id>=0x1000 && id<0x1400) || attribute.bytes.empty())continue;
        // Recognized formats are emitted once as named fields, not duplicated raw.
        if(id==0x1700 && app.contains("squiz"))continue;
        const std::map<uint16_t,const char*> named={{0x0800,"applicationvendor"},{0x0801,"applicationname"},
            {0x0802,"applicationversion"},{0x0803,"usermediumtextlabel"},{0x0804,"mamwrittendatetime"},
            {0x0807,"owninghost"},{0x0808,"mediapoolname"},{0x080B,"applicationformatversion"}};
        const auto name=named.find(id);
        if(!app.contains("ltfs") && name!=named.end() && standard.contains(name->second))continue;
        // Barcode is already represented by the common barcode field.
        if(id==0x0806 && document.contains("barcode"))continue;
        if(id==0x0805 && standard.contains("usermediumtextlabel"))continue;
        if(app.contains("ltfs") && ((id>=0x0800 && id<=0x0808) || id==0x080B || id==0x080C || id==0x0820 || id==0x0821 || id==0x1623))continue;
        std::ostringstream identity,payload;
        identity<<"0x"<<std::hex<<std::setw(4)<<std::setfill('0')<<id;
        payload<<std::hex<<std::setfill('0');
        for(const auto byte:attribute.bytes)payload<<std::setw(2)<<unsigned(byte);
        unknown.push_back({{"attributeid",identity.str()},{"format",attribute.format},
            {"readonly",attribute.read_only},{"bytecount",attribute.bytes.size()},{"rawhex",payload.str()}});
    }
    if(!unknown.empty())app["unknown"]=std::move(unknown);
    // Generic named host fields live directly under app, rather than a second section.
    document.erase("application");
    if(!app.empty())document["tape"]["app"]=std::move(app);
}
}
size_t CmDecoder::raw_image_size(const Bytes& memory) {
#ifdef LIBSQUIZ_USE_RUST_VALIDATOR
    const auto size=squiz_rust_raw_image_size_v1(memory.data(),memory.size());
    if(size!=0)return size;
    // Keep existing diagnostics for invalid header and geometry.
    if(memory.size()>=32 && (memory[0]^memory[1]^memory[2]^memory[3])==memory[4] &&
        be16(memory,6)>=1 && be16(memory,6)<=3) {
        (void)geometry::read_size(memory);
        throw std::runtime_error("Rust CM geometry validation failed");
    }
#endif
    if (memory.size() < 32) throw std::runtime_error("Raw CM header is incomplete");
    if ((memory[0]^memory[1]^memory[2]^memory[3]) != memory[4]) throw std::runtime_error("Raw CM serial check byte is invalid");
    if (be16(memory,6)<1 || be16(memory,6)>3) throw std::runtime_error("Unsupported CM transponder type");
    return geometry::read_size(memory);
}
Json CmDecoder::decode(const Bytes& memory, const MamAttributes& supplied_attributes) const {
    bool rejected=false;
    return decode_image(memory,supplied_attributes,rejected);
}
Json CmDecoder::decode_image(const Bytes& memory,const MamAttributes& supplied_attributes,bool& rejected) const {
    if (memory.size()!=raw_image_size(memory)) throw std::runtime_error("Raw CM size does not match its usable capacity");
    const auto nominal=size_t(memory[5])*1024;
    auto attributes=decode_mam_pages(memory,rejected);
    for (const auto& [id,attribute]:supplied_attributes) attributes[id]=attribute;
    Json result = {{"CM",{{"chipId",hex(Bytes(memory.begin(),memory.begin()+4))},{"type",be16(memory,6)},
        {"byteCount",memory.size()},{"nominalCapacityBytes",nominal},
        {"ltoGeneration",nullptr},{"cartridgeSerialNumber",nullptr},{"manufactureDate",nullptr}}},
        {"barcode",{{"value",text(attributes,0x0806,32)},{"source",nullptr}}},
        {"manufacturer",nullptr}};
    if (result["barcode"]["value"].is_string()) result["barcode"]["source"] = "MAM 0x0806";
    const auto decoded_pages=decode_pages(memory);
    for (const auto& [section,value]:decoded_pages.items()) {
        if (section=="CM") for (const auto& [key,field]:value.items()) result["CM"][key]=field;
        else result[section]=value;
    }
    const int generation=result["CM"]["ltoGeneration"].is_number_integer() ? result["CM"]["ltoGeneration"].get<int>() : 0;
    const auto count = attributes.find(0x0003);
    if (count != attributes.end() && count->second.format == 0 && count->second.bytes.size() == 8) {
        result["CM"]["usageCount"] = integer_string(count->second.bytes,0,8);
        result["CM"]["usageCountSource"] = "MAM 0x0003 load count";
    }
    result["LTFS"] = decode_ltfs(attributes,generation);
    remove_empty(result);
    auto fields=lowercase_keys(std::move(result));
    Json tape=Json::object();
    if (fields.contains("manufacturer")) tape["manufacturer"]=std::move(fields["manufacturer"]);
    auto cm=std::move(fields["cm"]);
    if (cm.contains("cartridgeserialnumber")) {
        tape["serial"]=std::move(cm["cartridgeserialnumber"]);
        cm.erase("cartridgeserialnumber");
    }
    for (const auto* key : {"ltogeneration", "manufacturedate", "usagecount"}) {
        if (cm.contains(key)) {
            tape[key]=std::move(cm[key]);
            cm.erase(key);
        }
    }
    tape["cm"]=std::move(cm);
    Json document={{"tape",std::move(tape)}};
    for (auto& [section,value]:fields.items()) {
        if (section=="cm" || section=="manufacturer") continue;
        document[section=="usagehistory" ? "usage" : section]=std::move(value);
    }
    auto squiz=decode_squiz_attribute(attributes);
    if(!squiz.is_null())document["tape"]["squiz"]=std::move(squiz);
    auto details=decode_mam_details(attributes);
    if(document.contains("ltfs"))details.erase("application");
    if(document.contains("usage"))details.erase("usage");
    if(details.contains("tape") && details["tape"].contains("cm"))details["tape"]["cm"].erase("nominalcapacitybytes");
    document.merge_patch(details);
    group_applications(document,attributes);
    return document;
}
std::string CmDecoder::create_json(const Bytes& memory) const {
    return decode(memory).dump(2)+"\n";
}
namespace {
/** @brief Preserve boolean observations and explicit non-boolean states in JSON. */
Json state_value(TruthValue state) {
    switch(state) {
    case TruthValue::False: return false;
    case TruthValue::True: return true;
    case TruthValue::Unknown: return "unknown";
    case TruthValue::Inapplicable: return "inapplicable";
    }
    throw std::invalid_argument("Invalid observation state");
}
const char* state_name(ScanTransport state){switch(state){
    case ScanTransport::Unknown:return "unknown";case ScanTransport::Rfid:return "rfid";case ScanTransport::Scsi:return "scsi";}
    throw std::invalid_argument("Invalid scan transport");}
const char* state_name(ReadStatus state){switch(state){
    case ReadStatus::Unknown:return "unknown";case ReadStatus::Complete:return "complete";
    case ReadStatus::Partial:return "partial";case ReadStatus::Failed:return "failed";}
    throw std::invalid_argument("Invalid read status");}
bool blank(const std::string& value){return value.find_first_not_of(" \t\r\n")==std::string::npos;}
}
std::string CmDecoder::create_json(const Bytes& memory,const std::string& scanner,const std::string& schema_version) const {
    ReportMetadata metadata;metadata.scanner=scanner;metadata.schema_version=schema_version;
    return create_json(memory,metadata);
}
Json CmDecoder::with_metadata(const Json& fields,const ReportMetadata& metadata) const {
    if(blank(metadata.scanner) || blank(metadata.schema_version))throw std::invalid_argument("Scanner and schema version must not be blank");
    Json info={{"scanner",metadata.scanner},{"schemaversion",metadata.schema_version}};
    if(!metadata.creator.empty())info["creator"]=metadata.creator;
    if(!metadata.software_version.empty())info["softwareversion"]=metadata.software_version;
    info["scantimestamp"]=std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    info["eventid"]=boost::uuids::to_string(boost::uuids::random_generator()());
    info["transport"]=state_name(metadata.transport);info["readstatus"]=state_name(metadata.read_status);
    info["cmupdated"]=state_value(metadata.cm_updated);info["leaderloaded"]=state_value(metadata.leader_loaded);
    Json document={{"metadata",std::move(info)}};
    for(const auto& [key,value]:fields.items())document[key]=value;
    return document;
}
std::string CmDecoder::require_chip_id(const Json& report) {
    const auto id=Json::json_pointer("/tape/cm/chipid");
    if(report.contains(id) && report.at(id).is_string()) {
        const auto& value=report.at(id).get_ref<const std::string&>();
        if(value.size()==8 && value.find_first_not_of("0123456789ABCDEF")==std::string::npos)return value;
    }
    throw std::runtime_error("Missing or invalid tape.cm.chipid: expected eight uppercase hexadecimal characters");
}
Json CmDecoder::parse_json(const std::string& text) const {
#ifdef LIBSQUIZ_USE_RUST_VALIDATOR
    uint8_t error[512]{};
    if(squiz_rust_validate_report_v1(reinterpret_cast<const uint8_t*>(text.data()),text.size(),error,sizeof(error))!=0)
        throw std::runtime_error(error[0]?reinterpret_cast<const char*>(error):"Rust report validation failed");
    return Json::parse(text);
#else
    auto report=Json::parse(text);
    const auto require=[](bool valid,const char* message){if(!valid)throw std::runtime_error(message);};
    require(report.is_object(),"Squiz report must be an object");
    require(report.contains("metadata") && report["metadata"].is_object(),"Squiz metadata object is missing");
    require(report.contains("tape") && report["tape"].is_object() && !report["tape"].empty(),"Squiz tape object is missing or empty");
    const auto& metadata=report["metadata"];
    for(const auto* key:{"creator","scanner","schemaversion","eventid"})
        require(metadata.contains(key) && metadata[key].is_string() && !blank(metadata[key].get<std::string>()),"Squiz metadata identity is incomplete");
    require(metadata.contains("scantimestamp") && metadata["scantimestamp"].is_number_integer(),"Squiz creation time must be epoch seconds");
    if(!metadata["scantimestamp"].is_number_unsigned())require(metadata["scantimestamp"].get<int64_t>()>=0,"Squiz creation time must be nonnegative");
    require(!report.contains("source") && !report.contains("vendor"),"External enrichment sections are not supported");
    const auto& tape=report["tape"];
    require_chip_id(report);
    if(tape.contains("app")) {
        const auto& app=tape["app"];require(app.is_object(),"Squiz applications must be an object");
        for(const auto* key:{"ltfs","squiz"})if(app.contains(key))require(app[key].is_object(),"Known application section must be an object");
        if(app.contains("unknown"))require(app["unknown"].is_array(),"Unknown applications must be an array");
    }
    if(report.contains("usage")) {
        require(report["usage"].is_array(),"Squiz usage must be an array");
        for(const auto& mount:report["usage"])require(mount.is_object(),"Squiz usage entries must be objects");
    }
    return report;
#endif
}
std::string CmDecoder::create_json(const CmRead& input,const ReportMetadata& metadata) const {
    bool rejected=false;
    const auto fields=decode_image(input.data,{},rejected);
    auto status=metadata;
    if(rejected && status.read_status==ReadStatus::Complete) status.read_status=ReadStatus::Partial;
    auto report=with_metadata(fields,status);
    if(!input.previous_report.empty()) {
        const auto previous=parse_json(input.previous_report);
        const auto old_tape=previous.at("tape"),new_tape=report.at("tape");
        const auto chip=[](const Json& tape){return tape.value("cm",Json::object()).value("chipid",std::string{});};
        if(chip(old_tape)!=chip(new_tape) || old_tape.value("serial",std::string{})!=new_tape.value("serial",std::string{}) ||
            previous.at("metadata").at("scanner")!=metadata.scanner)
            throw std::runtime_error("Updated CM does not match the original scan");
        report["metadata"]["eventid"]=previous.at("metadata").at("eventid");
        report["metadata"]["scantimestamp"]=previous.at("metadata").at("scantimestamp");
    }
    const auto text=report.dump(2)+"\n";
    parse_json(text);
    return text;
}
std::string CmDecoder::create_json(const Bytes& memory,const ReportMetadata& metadata) const {
    return create_json(CmRead{memory,{}},metadata);
}
Json CmDecoder::decode_mam_attributes(const MamAttributes& attributes) const {
    Json tape=Json::object();
    const auto put=[&](const char* key,uint16_t id,size_t size) {
        const auto value=text(attributes,id,size);
        if(value.is_string() && !value.get_ref<const std::string&>().empty()) tape[key]=value;
    };
    put("manufacturer",0x0400,8);
    put("serial",0x0401,32);
    put("manufacturedate",0x0406,8);
    int generation{};
    const auto density=attributes.find(0x0405);
    if(density!=attributes.end() && density->second.format==0 && density->second.bytes.size()==1) {
        switch(density->second.bytes[0]) {
        case 0x40:generation=1;break;case 0x42:generation=2;break;
        case 0x44:generation=3;break;case 0x46:generation=4;break;
        case 0x58:generation=5;break;case 0x5A:generation=6;break;
        case 0x5C:case 0x5D:generation=7;break; // 0x5D is LTO-7 Type M (M8).
        case 0x5E:generation=8;break;case 0x60:generation=9;break;
        }
        if(generation) tape["ltogeneration"]=generation;
    }
    const auto count=attributes.find(0x0003);
    if(count!=attributes.end() && count->second.format==0 && count->second.bytes.size()==8) {
        tape["usagecount"]=integer_string(count->second.bytes,0,8);
        tape["cm"]["usagecountsource"]="MAM 0x0003 load count";
    }
    Json result=Json::object();
    if(!tape.empty()) result["tape"]=std::move(tape);
    auto barcode=text(attributes,0x0806,32);
    if(barcode.is_string() && !barcode.get_ref<const std::string&>().empty())
        result["barcode"]={{"value",barcode},{"source","MAM 0x0806"}};
    auto ltfs=decode_ltfs(attributes,generation);
    if(!ltfs.is_null()) result["ltfs"]=std::move(ltfs);
    auto squiz=decode_squiz_attribute(attributes);
    if(!squiz.is_null())result["tape"]["squiz"]=std::move(squiz);
    auto details=decode_mam_details(attributes);
    if(result.contains("ltfs"))details.erase("application");
    result.merge_patch(details);
    group_applications(result,attributes);
    return result;
}
}
