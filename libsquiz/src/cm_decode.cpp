// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/src/cm_decode.cpp
 * @brief Interpret raw cartridge memory and logical SCSI MAM attributes.
 * @details Performs bounded header/page and attribute decoding, derives tape identity/generation/usage and recognizes LTFS only from supported evidence. Missing or invalid optional values are omitted instead of invented. Shared report creation validates capture identity and includes valid Squiz application data under tape.squiz without performing hardware I/O.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <squiz/decoder.hpp>
#include <squiz/report.hpp>
#include <squiz/application_data.hpp>
#include "mam_fields.hpp"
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
Json CmDecoder::decode(const Bytes& memory, const MamAttributes& supplied_attributes) const {
    if (memory.size() < 32) throw std::runtime_error("Raw CM header is incomplete");
    if ((memory[0]^memory[1]^memory[2]^memory[3]) != memory[4]) throw std::runtime_error("Raw CM serial check byte is invalid");
    if (be16(memory,6)<1 || be16(memory,6)>3) throw std::runtime_error("Unsupported CM transponder type");
    const auto nominal = size_t(memory[5])*1024;
    if (nominal != 4096 && nominal != 8192 && nominal != 16384 && nominal != 32768) throw std::runtime_error("Unknown CM size");
    if (memory.size() != (nominal == 4096 ? nominal : nominal/8192*8160)) throw std::runtime_error("Raw CM size does not match its usable capacity");
    auto attributes=decode_mam_pages(memory);
    for (const auto& [id,attribute]:supplied_attributes) attributes[id]=attribute;
    Json result = {{"CM",{{"chipId",hex(Bytes(memory.begin(),memory.begin()+4))},{"type",be16(memory,6)},
        {"byteCount",memory.size()},{"nominalCapacityBytes",nominal},
        {"ltoGeneration",nullptr},{"cartridgeSerialNumber",nullptr},{"manufacturedAt",nullptr}}},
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
    for (const auto* key : {"ltogeneration", "manufacturedat", "usagecount"}) {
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
    return document;
}
std::string CmDecoder::create_json(const Bytes& memory, const CmCapture& capture, const MamAttributes& attributes) const {
    return ReportBuilder{}.from_raw_cm(memory,capture,attributes).dump(2)+"\n";
}
Json CmDecoder::decode_mam_attributes(const MamAttributes& attributes) const {
    Json tape=Json::object();
    const auto put=[&](const char* key,uint16_t id,size_t size) {
        const auto value=text(attributes,id,size);
        if(value.is_string() && !value.get_ref<const std::string&>().empty()) tape[key]=value;
    };
    put("manufacturer",0x0400,8);
    put("serial",0x0401,32);
    put("manufacturedat",0x0406,8);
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
    return result;
}
std::string CmDecoder::create_mam_json(const MamAttributes& attributes,const CmCapture& capture) const {
    return ReportBuilder{}.from_mam_attributes(attributes,capture).dump(2)+"\n";
}
}
