// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/src/cm_pages.cpp
 * @brief Decode checked CM pages and plan bounded MAM002 application updates.
 * @details Validates page tables, page integrity, record selectors and known manufacturer/usage layouts. The raw writer planner supports only the reviewed type-3 geometry, preserves unrelated records, uses table-declared empty extents and orders page contents/checks before table activation. Physical RF programming remains a reader transport responsibility.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
// Layout adaptation from LTO-CM-Analyzer, Copyright (c) 2019 Kevin (MIT),
// and errolt's updated usage layout. See third_party/README.md and licenses.
#include <squiz/decoder.hpp>
#include <squiz/application_data.hpp>
#include "mam_fields.hpp"
#include <stdexcept>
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
    const bool modern=(page.version==1 || page.version==2) && page.size==96;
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
    // Observed MAM001 and MAM002 layouts: checked application page, six-byte signature,
    // then big-endian ID/length descriptors and a 0x0FFF/0 terminator.
    if (page.size<18) return {};
    const char* signature=page.version==0 && page.size==1056?"MAM001":page.version==1?"MAM002":nullptr;
    if (!signature || !std::equal(signature,signature+6,b.begin()+page.address+4)) return {};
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
            case 0x0005: case 0x020A: case 0x020B: case 0x020C: case 0x020D:
            case 0x0800: case 0x0801: case 0x0802: case 0x0804: case 0x0806: case 0x080B: format=1; break;
            case 0x0803: case 0x0807: case 0x0808: format=2; break;
            case 0x0000: case 0x0001: case 0x0002: case 0x0003: case 0x0004: case 0x0007: case 0x0009:
            case 0x0220: case 0x0221: case 0x0222: case 0x0223:
            case 0x0402: case 0x0403: case 0x0407: case 0x0408: case 0x0409:
            case 0x0805: case 0x080C: case 0x0820: case 0x0821: case 0x1623: case 0x1700: format=0; break;
            }
            if (format>=0 && !result.emplace(id,MamAttribute{static_cast<uint8_t>(format),Bytes(b.begin()+p,b.begin()+p+length)}).second) return {};
        }
        p+=length;
    }
    return {}; // No checked end marker: reject the complete attribute set.
}
}

namespace {
void write16(Bytes& b,size_t p,size_t value){b.at(p)=uint8_t(value>>8);b.at(p+1)=uint8_t(value);}
void seal(Bytes& b,size_t p,size_t size){
    const auto a201=alpha(201),a246=alpha(246);std::array<uint8_t,4> r{};
    for(size_t i=p;i<p+size-4;++i){const auto f=uint8_t(b.at(i)^r[0]);
        r={uint8_t(r[1]^gf_mul(f,a201)),uint8_t(r[2]^gf_mul(f,a246)),uint8_t(r[3]^gf_mul(f,a201)),f};}
    std::copy(r.begin(),r.end(),b.begin()+p+size-4);
}
struct ApplicationLocation {Table table;size_t start{},end{},page{},length{},descriptor{};};
ApplicationLocation application_location(const Bytes& b){
    if(b.size()!=16320 || be16(b,6)!=3 || b.at(32)!=7 || b.at(33)!=0)
        throw std::runtime_error("RF CM writing supports only the checked type-3 16-KiB MAM002 profile");
    CmDecoder{}.decode(b);
    const auto protected_table=read_table(b,36,false);
    if(!protected_table.valid)throw std::runtime_error("Invalid protected CM table");
    ApplicationLocation l;l.start=protected_table.next;
    if(be16(b,l.start)==0x0FFC)l.start+=4;
    l.table=read_table(b,l.start,false);
    if(!l.table.valid)throw std::runtime_error("Invalid unprotected CM table");
    for(size_t p=l.start;p+8<=b.size();p+=4){
        if((be16(b,p)&0xFFF)==0xFFF){l.end=p+8;break;}
    }
    for(const auto& page:l.table.pages){
        if(!check_bytes(b,page.address,page.size))throw std::runtime_error("Invalid CM page check bytes");
        if(page.id==0x200){
            if(page.version!=1 || page.size!=3104 || !mam_page(b,page))throw std::runtime_error("Unsupported existing CM application page");
            l.page=page.address;l.length=page.size;
        }
    }
    if(!l.end)throw std::runtime_error("Missing CM table terminator");
    return l;
}
struct Record {uint16_t id,word;Bytes value;};
std::vector<Record> records(const Bytes& b,const ApplicationLocation& l){
    std::vector<Record> result;if(!l.page)return result;
    std::set<uint32_t> keys;
    for(size_t p=l.page+10;p+4<=l.page+3076;){
        const auto id=be16(b,p),word=be16(b,p+2);p+=4;
        if(id==0xFFF){
            if(word || std::any_of(b.begin()+p,b.begin()+l.page+3100,[](uint8_t v){return v!=0;}))
                throw std::runtime_error("Unsupported CM application padding; no overwrite permitted");
            return result;
        }
        const auto n=word&0xFFF;
        if(n>l.page+3076-p || !keys.insert((uint32_t(id)<<4)|(word>>12)).second || result.size()>=49)
            throw std::runtime_error("Invalid CM application record bounds or duplicate selector");
        result.push_back({id,word,Bytes(b.begin()+p,b.begin()+p+n)});p+=n;
    }
    throw std::runtime_error("Invalid CM application record terminator");
}
}
Bytes raw_squiz_payload(const Bytes& memory){
    const auto l=application_location(memory);
    for(const auto& r:records(memory,l))if(r.id==squiz_attribute_id){
        if(r.word>>12)throw std::runtime_error("Unsupported Squiz attribute selector");
        return r.value;
    }
    return {};
}
RawApplicationPlan plan_raw_application_update(const Bytes& memory,const ApplicationUpdate& update){
    if(!update.requested)throw std::runtime_error("CM user-data update was not explicitly requested");
    auto l=application_location(memory);auto entries=records(memory,l);
    Bytes existing;size_t index=entries.size();
    for(size_t i=0;i<entries.size();++i)if(entries[i].id==squiz_attribute_id){
        if(entries[i].word>>12 || index!=entries.size())throw std::runtime_error("Unsupported Squiz selector or duplicate attribute");
        index=i;existing=entries[i].value;
    }
    const auto payload=plan_application_update(existing,update);
    if(index==entries.size())entries.push_back({squiz_attribute_id,128,payload});
    else entries[index]={squiz_attribute_id,128,payload};
    if(entries.size()>49)throw std::runtime_error("CM application record index is full");
    RawApplicationPlan plan{memory,memory,{}};auto& b=plan.after;bool created=!l.page;
    if(created){
        // Use a table-declared empty extent only; never scan for arbitrary zeros.
        for(size_t p=l.start;p+8<l.end;p+=4)if(be16(b,p)==0x0FFE){
            const size_t a=be16(b,p+2);size_t limit=l.table.next;
            for(const auto& page:l.table.pages)if(page.address>=a)limit=std::min(limit,page.address);
            if(a>=l.end && limit>=a+3104 && a+3104<=255*32 &&
                std::all_of(b.begin()+a,b.begin()+a+3104,[](uint8_t v){return v==0;})){
                l.page=a;l.length=3104;l.descriptor=p;break;
            }
        }
        if(!l.page)throw std::runtime_error("No supported empty application extent is available");
        write16(b,l.descriptor,0x1200);
        for(size_t p=l.descriptor+4;p+8<l.end;p+=4){
            if(be16(b,p)!=0x0FFE)break;
            if(be16(b,p+2)<l.page+3104)write16(b,p+2,l.page+3104);
        }
        seal(b,l.start,l.end-l.start);
    }
    Bytes page(3104,0);write16(page,0,0x1200);write16(page,2,3104);std::copy_n("MAM002",6,page.begin()+4);
    size_t p=10;
    for(const auto& r:entries){
        if(p+4+r.value.size()+4>3076)throw std::runtime_error("CM application space is exhausted");
        write16(page,p,r.id);write16(page,p+2,r.word);std::copy(r.value.begin(),r.value.end(),page.begin()+p+4);p+=4+r.value.size();
    }
    write16(page,p,0x0FFF);seal(page,0,page.size());std::copy(page.begin(),page.end(),b.begin()+l.page);
    if(l.page+l.length>255*32)throw std::runtime_error("RF extended-address writes are unsupported");
    std::vector<uint16_t> table_blocks;const auto activation=uint16_t(l.descriptor/32);
    const auto checksum=uint16_t((l.page+l.length-1)/32);
    for(uint16_t n=8;n<255;++n)if(!std::equal(b.begin()+n*32,b.begin()+(n+1)*32,memory.begin()+n*32)){
        if(size_t(n)*32<l.end)table_blocks.push_back(n);
        else if(n!=checksum)plan.blocks.push_back(n);
    }
    if(!std::equal(b.begin()+checksum*32,b.begin()+(checksum+1)*32,memory.begin()+checksum*32))plan.blocks.push_back(checksum);
    for(auto it=table_blocks.rbegin();it!=table_blocks.rend();++it)if(!created || *it!=activation)plan.blocks.push_back(*it);
    if(created && std::find(table_blocks.begin(),table_blocks.end(),activation)!=table_blocks.end())plan.blocks.push_back(activation);
    const auto verified=application_location(b);
    if(raw_squiz_payload(b)!=payload || !verified.page)throw std::runtime_error("Planned CM update failed validation");
    return plan;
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
            if (auto date=ascii(b,a+24,8); date && valid_date(*date)) cm["manufactureDate"]=*date;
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
            (((page.version==0 || page.version==2) && page.size==32) || (page.version==3 && page.size==64) ||
             (page.version==4 && page.size==96))) status=page;
    }
    Json history=Json::array();
    for (const auto& [id,snapshot]:snapshots) { (void)id;history.push_back(snapshot); }
    // Slots are a ring buffer: physical page order is not chronological.
    std::stable_sort(history.begin(),history.end(),[](const auto& left,const auto& right) { return left["stats"]["threadCount"].template get<uint32_t>()>right["stats"]["threadCount"].template get<uint32_t>(); });
    if (!history.empty()) result["usageHistory"]=history;
    if (status) {
        const auto a=status->address;
        const auto threads=be32(b,a+12);
        // The version-3/4 prefix is corroborated by the updated usage snapshot
        // on the same cartridge; do not trust an uncorroborated newer layout.
        const bool corroborated=status->version==0 ||
            (!history.empty() && history[0]["stats"]["threadCount"]==threads);
        if (corroborated) {
            result["CM"]["usageCount"]=std::to_string(threads);
            result["CM"]["usageCountSource"]="CM cartridge-status thread count";
            // Only the modern thread-count prefix is corroborated here; its
            // other status fields need a separately verified layout.
            if (status->version>=3) return result;
            auto& health=result["health"];
            Json flags=Json::array();
            for (unsigned bit=0;bit<64;++bit) if (b[a+4+bit/8]&(0x80>>(bit%8))) flags.push_back(detail::tapealert_name(bit+1));
            health["tapeAlertClear"]=flags.empty();
            health["tapeAlertSource"]="CM cartridge-status flags";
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
