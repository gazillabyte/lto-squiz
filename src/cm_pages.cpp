// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
// Layout adaptation from LTO-CM-Analyzer, Copyright (c) 2019 Kevin (MIT),
// and errolt's updated usage layout. See third_party/README.md and licenses.
#include "cm_decode.h"
#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <string>
namespace squiz {
namespace {
using Bytes = std::vector<uint8_t>;
using Json = nlohmann::ordered_json;
uint16_t be16(const Bytes& b, size_t p) { return static_cast<uint16_t>((b.at(p)<<8)|b.at(p+1)); }
uint32_t be32(const Bytes& b, size_t p) {
    return (uint32_t(b.at(p))<<24)|(uint32_t(b.at(p+1))<<16)|(uint32_t(b.at(p+2))<<8)|b.at(p+3);
}
std::string integer(const Bytes& b, size_t p, size_t size) {
    uint64_t value{};
    for (size_t i=0; i<size; ++i) value=(value<<8)|b.at(p+i);
    return std::to_string(value);
}
std::string hex(const Bytes& b, size_t p, size_t size) {
    constexpr char digits[]="0123456789ABCDEF";
    std::string result;
    for (size_t i=0;i<size;++i) { result+=digits[b.at(p+i)>>4]; result+=digits[b.at(p+i)&15]; }
    return result;
}
std::optional<std::string> ascii(const Bytes& b, size_t p, size_t size) {
    std::string value(b.begin()+p,b.begin()+p+size);
    while (!value.empty() && (value.back()==' ' || value.back()==0)) value.pop_back();
    if (value.empty() || std::any_of(value.begin(),value.end(),[](unsigned char c){return c<32 || c>126;})) return {};
    return value;
}
void put_text(Json& object, const char* key, const Bytes& b, size_t p, size_t size) {
    if (auto value=ascii(b,p,size)) object[key]=*value;
}
uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t result{};
    while (b) { if (b&1) result^=a; a=static_cast<uint8_t>((a<<1)^((a&128)?0x11D:0)); b>>=1; }
    return result;
}
uint8_t alpha(unsigned power) { uint8_t value=1; while (power--) value=gf_mul(value,2); return value; }
bool check_bytes(const Bytes& b, size_t p, size_t size) {
    if (size<4 || p>b.size() || size>b.size()-p) return false;
    static const auto a201=alpha(201), a246=alpha(246);
    std::array<uint8_t,4> r{};
    for (size_t i=p;i<p+size-4;++i) {
        const auto f=static_cast<uint8_t>(b[i]^r[0]);
        r={static_cast<uint8_t>(r[1]^gf_mul(f,a201)),static_cast<uint8_t>(r[2]^gf_mul(f,a246)),
            static_cast<uint8_t>(r[3]^gf_mul(f,a201)),f};
    }
    return std::equal(r.begin(),r.end(),b.begin()+p+size-4);
}
struct Page { uint16_t id; unsigned version; size_t address; size_t size; };
struct Table { bool valid{}; size_t next{}; std::vector<Page> pages; };
Table read_table(const Bytes& b, size_t start, bool allow_padding) {
    Table result;
    if (start>b.size() || b.size()-start<12) return result;
    // Observed unprotected tables have one leading zero-version PAD descriptor.
    // It precedes the checked table, rather than participating in its checksum.
    if (allow_padding && be16(b,start)==0x0FFC) start+=4;
    if (b.size()-start<12) return result;
    const size_t first_page=be16(b,start+2);
    if (first_page<start+12 || first_page>b.size()) return result;
    std::set<uint16_t> ids;
    size_t previous=first_page;
    for (size_t p=start;p+8<=first_page;p+=4) {
        const auto word=be16(b,p);
        const auto id=static_cast<uint16_t>(word&0xFFF);
        const size_t address=be16(b,p+2);
        if (address<previous || address>b.size()) return {};
        previous=address;
        if (id==0xFFF) {
            if ((word>>12)!=0 || !check_bytes(b,start,p+8-start)) return {};
            result.valid=true; result.next=address; return result;
        }
        if (id>=0xFFC) continue;
        const size_t next=be16(b,p+6);
        if (address<first_page || next<address || next>b.size() || next-address<8 || !ids.insert(id).second) return {};
        const size_t length=be16(b,address+2);
        if (length<8 || length>next-address || be16(b,address)!=word) return {};
        result.pages.push_back({id,static_cast<unsigned>(word>>12),address,length});
    }
    return {};
}
bool valid_date(const std::string& value) {
    if (value.size()!=8 || value.find_first_not_of("0123456789")!=std::string::npos) return false;
    const int year=std::stoi(value.substr(0,4)), month=std::stoi(value.substr(4,2)), day=std::stoi(value.substr(6,2));
    if (year<1900 || month<1 || month>12) return false;
    const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    return day>=1 && day<=days[month-1]+(month==2 && year%4==0 && (year%100!=0 || year%400==0));
}
Json usage_page(const Bytes& b, const Page& page) {
    const bool legacy=page.version==0 && page.size==64;
    const bool modern=page.version==2 && page.size==96;
    if (!legacy && !modern) return nullptr;
    const size_t a=page.address, shift=modern?8:0;
    Json value={{"pageVersion",page.version}};
    put_text(value["drive"],"manufacturer",b,a+4,8);
    put_text(value["drive"],"id",b,a+12,modern?16:10);
    auto& stats=value["stats"];
    stats["suspendedWritesAtAppend"]=be16(b,a+(modern?28:22));
    stats["threadCount"]=be32(b,a+24+shift);
    stats["dataSetsWritten"]=integer(b,a+28+shift,8);
    stats["dataSetsRead"]=integer(b,a+36+shift,8);
    stats["writeRetries"]=be32(b,a+44+shift);
    stats["readRetries"]=be32(b,a+48+shift);
    stats["unrecoveredWriteErrors"]=be16(b,a+52+shift);
    stats["unrecoveredReadErrors"]=be16(b,a+54+shift);
    stats["suspendedWrites"]=be16(b,a+56+shift);
    stats["fatalSuspendedWrites"]=be16(b,a+58+shift);
    if (stats["threadCount"]==0 && !value["drive"].contains("id")) return nullptr; // Unused history slot.
    return value;
}
std::optional<MamAttributes> mam_page(const Bytes& b,const Page& page) {
    // Observed MAM002 layout: checked application page, six-byte signature,
    // then big-endian ID/length descriptors and a 0x0FFF/0 terminator.
    constexpr char signature[]="MAM002";
    if (page.version!=1 || page.size<18 || !std::equal(signature,signature+6,b.begin()+page.address+4)) return {};
    const size_t end=page.address+page.size-4;
    MamAttributes result;
    for (size_t p=page.address+10;p+4<=end;) {
        const auto id=be16(b,p), word=be16(b,p+2); const size_t length=word&0xFFF; p+=4;
        if (id==0x0FFF) return word==0?std::optional<MamAttributes>(std::move(result)):std::nullopt;
        if (length>end-p) return {};
        // Nonzero high flags include additional partition-specific records.
        // Walk their bounded length but do not conflate them with common values.
        if ((word&0xF000)==0) {
            int format=-1;
            switch (id) {
            case 0x0800: case 0x0801: case 0x0802: case 0x0806: case 0x080B: format=1; break;
            case 0x0803: format=2; break;
            case 0x0003: case 0x0009: case 0x0805: case 0x080C: case 0x0820: case 0x0821: case 0x1623: format=0; break;
            }
            if (format>=0 && !result.emplace(id,MamAttribute{static_cast<uint8_t>(format),Bytes(b.begin()+p,b.begin()+p+length)}).second) return {};
        }
        p+=length;
    }
    return {}; // No checked end marker: reject the complete attribute set.
}
}
MamAttributes CmDecoder::decode_mam_pages(const Bytes& b) const {
    const auto protected_table=read_table(b,36,false);
    if (!protected_table.valid) return {};
    const auto table=read_table(b,protected_table.next,true);
    if (!table.valid) return {};
    for (const auto& page:table.pages) if (page.id==0x200 && check_bytes(b,page.address,page.size))
        if (auto attributes=mam_page(b,page)) return *attributes;
    return {};
}
Json CmDecoder::decode_pages(const Bytes& b) const {
    Json result=Json::object();
    const auto protected_table=read_table(b,36,false);
    if (!protected_table.valid) return result;
    for (const auto& page:protected_table.pages) {
        if (!check_bytes(b,page.address,page.size)) continue;
        const size_t a=page.address;
        if (page.id==1 && page.version<=2 && page.size==64) {
            if (auto manufacturer=ascii(b,a+4,8)) result["manufacturer"]=*manufacturer;
            auto& cm=result["CM"];
            put_text(cm,"cartridgeSerialNumber",b,a+12,10);
            if (auto date=ascii(b,a+24,8); date && valid_date(*date)) cm["manufacturedAt"]=*date;
            const auto type=static_cast<uint16_t>(be16(b,a+22)&0x3FFF);
            if (type && !(type&(type-1)))
                for (unsigned n=0;n<10;++n) if (type==(1u<<n)) cm["ltoGeneration"]=n+1;
        } else if (page.id==2 && page.version<=1 && page.size==64) {
            put_text(result["media"],"servowriterManufacturer",b,a+4,48);
        } else if (page.id==0x101 && page.version==0 && page.size==64) {
            put_text(result["drive"],"initializingManufacturer",b,a+4,8);
            put_text(result["drive"],"initializingId",b,a+12,10);
        }
    }
    const auto unprotected_table=read_table(b,protected_table.next,true);
    if (!unprotected_table.valid) return result;
    std::optional<Page> status;
    std::map<uint16_t,Json> snapshots;
    for (const auto& page:unprotected_table.pages) {
        if (!check_bytes(b,page.address,page.size)) continue;
        if (page.id>=0x108 && page.id<=0x10B) {
            auto value=usage_page(b,page);
            if (!value.is_null()) snapshots.emplace(page.id,std::move(value));
        } else if (page.id==0x105 &&
            (((page.version==0 || page.version==2) && page.size==32) || (page.version==4 && page.size==96))) status=page;
    }
    Json history=Json::array();
    for (const auto& [id,snapshot]:snapshots) { (void)id;history.push_back(snapshot); }
    // Slots are a ring buffer: physical page order is not chronological.
    std::stable_sort(history.begin(),history.end(),[](const auto& left,const auto& right) { return left["stats"]["threadCount"].template get<uint32_t>()>right["stats"]["threadCount"].template get<uint32_t>(); });
    if (!history.empty()) result["usageHistory"]=history;
    if (status) {
        const auto a=status->address;
        const auto threads=be32(b,a+12);
        // The version-4 prefix is corroborated by the updated usage snapshot
        // on the same cartridge; do not trust an uncorroborated newer layout.
        const bool corroborated=status->version==0 ||
            (!history.empty() && history[0]["stats"]["threadCount"]==threads);
        if (corroborated) {
            result["CM"]["usageCount"]=std::to_string(threads);
            result["CM"]["usageCountSource"]="CM cartridge-status thread count";
            // Only the modern thread-count prefix is corroborated here; its
            // other status fields need a separately verified layout.
            if (status->version==4) return result;
            auto& health=result["health"];
            health["tapeAlertFlagsHex"]=hex(b,a+4,8);
            Json flags=Json::array();
            for (unsigned bit=0;bit<64;++bit) if (b[a+4+bit/8]&(0x80>>(bit%8))) flags.push_back(bit+1);
            if (!flags.empty()) health["tapeAlertFlags"]=std::move(flags);
            const auto unloaded=be16(b,a+16);
            health["unloadStatusCode"]=unloaded;
            if (unloaded==0) health["unloadStatus"]="normal";
            else if (unloaded==1) health["unloadStatus"]="abnormal";
        }
    }
    return result;
}
}
