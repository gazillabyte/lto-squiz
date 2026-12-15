// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/src/application_data.cpp
 * @brief Encode, validate and plan version-1 Squiz CM application records.
 * @details Owns the 128-byte SQIZ layout, big-endian numeric fields, network-order UUIDs, ten-byte barcode, derived presence flags and CRC-32/ISO-HDLC. Explicit consent gates every update, foreign/corrupt/future records are refused, omitted registration patches are preserved and verified MAM callbacks are never retried after uncertain programming.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <squiz/application_data.hpp>
#include <boost/crc.hpp>
#include <boost/uuid/string_generator.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <algorithm>
#include <limits>
#include <iomanip>
#include <sstream>
#include <stdexcept>
namespace squiz {
namespace {
using Bytes=std::vector<uint8_t>;
bool assigned(const ApplicationUuid& u){return std::any_of(u.begin(),u.end(),[](uint8_t b){return b!=0;});}
void put(Bytes& b,size_t p,uint64_t v,size_t n){for(size_t i=0;i<n;++i)b.at(p+i)=uint8_t(v>>(8*(n-1-i)));}
uint64_t get(const Bytes& b,size_t p,size_t n){uint64_t v{};for(size_t i=0;i<n;++i)v=(v<<8)|b.at(p+i);return v;}
uint32_t crc(const Bytes& b){boost::crc_32_type c;c.process_bytes(b.data(),124);return c.checksum();}
void validate_barcode(const std::string& v){
    if(v.size()>10 || std::any_of(v.begin(),v.end(),[](unsigned char c){return c<32 || c>126;}))
        throw std::runtime_error("Squiz barcode must contain at most 10 printable ASCII bytes");
}
}
ApplicationUuid application_uuid(const std::string& text){
    if(text.size()!=36 || text[8]!='-' || text[13]!='-' || text[18]!='-' || text[23]!='-')
        throw std::runtime_error("Squiz UUID must use canonical 8-4-4-4-12 notation");
    const auto parsed=boost::uuids::string_generator{}(text);ApplicationUuid u{};
    std::copy(parsed.begin(),parsed.end(),u.begin());return u;
}
std::string application_uuid_string(const ApplicationUuid& u){
    boost::uuids::uuid uuid{};std::copy(u.begin(),u.end(),uuid.begin());return boost::uuids::to_string(uuid);
}
uint16_t application_flags(const ApplicationData& d){
    return uint16_t((assigned(d.owner)?owner_present:0)|(assigned(d.reseller)?reseller_present:0)|
        (assigned(d.order)?order_present:0)|(d.dispatch_timestamp?dispatch_present:0)|
        (!d.barcode.empty()?barcode_present:0)|(assigned(d.last_scan)?scan_uuid_present:0)|
        (d.last_scan_timestamp?scan_time_present:0));
}
Bytes encode_application_data(const ApplicationData& d){
    validate_barcode(d.barcode);Bytes b(application_data_size,0);
    std::copy_n("SQIZ",4,b.begin());put(b,4,1,2);put(b,6,application_flags(d),2);
    std::copy(d.owner.begin(),d.owner.end(),b.begin()+8);std::copy(d.reseller.begin(),d.reseller.end(),b.begin()+24);
    std::copy(d.order.begin(),d.order.end(),b.begin()+40);std::copy(d.barcode.begin(),d.barcode.end(),b.begin()+64);
    std::copy(d.last_scan.begin(),d.last_scan.end(),b.begin()+74);
    put(b,56,d.dispatch_timestamp,8);put(b,90,d.last_scan_timestamp,8);put(b,98,d.update_counter,4);put(b,124,crc(b),4);
    return b;
}
ApplicationData decode_application_data(const Bytes& b){
    if(b.size()!=application_data_size || !std::equal(b.begin(),b.begin()+4,"SQIZ"))
        throw std::runtime_error("Existing application data is not a 128-byte Squiz record");
    if(get(b,4,2)!=1)throw std::runtime_error("Unsupported Squiz application-data version");
    if(get(b,124,4)!=crc(b))throw std::runtime_error("Squiz application-data CRC mismatch");
    if(std::any_of(b.begin()+102,b.begin()+124,[](uint8_t v){return v!=0;}))throw std::runtime_error("Squiz reserved bytes are not zero");
    ApplicationData d;std::copy_n(b.begin()+8,16,d.owner.begin());std::copy_n(b.begin()+24,16,d.reseller.begin());
    std::copy_n(b.begin()+40,16,d.order.begin());std::copy_n(b.begin()+74,16,d.last_scan.begin());
    d.dispatch_timestamp=get(b,56,8);d.last_scan_timestamp=get(b,90,8);d.update_counter=uint32_t(get(b,98,4));
    const auto end=std::find(b.begin()+64,b.begin()+74,0);
    if(std::any_of(end,b.begin()+74,[](uint8_t v){return v!=0;}))throw std::runtime_error("Invalid Squiz barcode padding");
    d.barcode.assign(b.begin()+64,end);validate_barcode(d.barcode);
    if(get(b,6,2)!=application_flags(d))throw std::runtime_error("Squiz presence flags disagree with the payload");
    return d;
}
Bytes plan_application_update(const Bytes& existing,const ApplicationUpdate& u){
    if(!u.requested)throw std::runtime_error("CM user-data update was not explicitly requested");
    if(!assigned(u.last_scan) || !u.last_scan_timestamp)throw std::runtime_error("CM update requires a nonzero scan UUID and timestamp");
    ApplicationData d;
    if(!existing.empty() && !(existing.size()==application_data_size && std::all_of(existing.begin(),existing.end(),[](uint8_t v){return v==0;})))
        d=decode_application_data(existing);
    if(d.update_counter==std::numeric_limits<uint32_t>::max())throw std::runtime_error("Squiz update counter is exhausted");
    if(u.owner)d.owner=*u.owner;
    if(u.reseller)d.reseller=*u.reseller;
    if(u.order)d.order=*u.order;
    if(u.dispatch_timestamp)d.dispatch_timestamp=*u.dispatch_timestamp;
    if(u.barcode)d.barcode=*u.barcode;
    else if(d.barcode.empty() && !u.fallback_barcode.empty())d.barcode=u.fallback_barcode;
    d.last_scan=u.last_scan;d.last_scan_timestamp=u.last_scan_timestamp;++d.update_counter;
    return encode_application_data(d);
}
nlohmann::ordered_json application_data_json(const ApplicationData& d){
    nlohmann::ordered_json j={{"version",1},{"updatecounter",d.update_counter}};
    if(assigned(d.owner))j["owneruuid"]=application_uuid_string(d.owner);
    if(assigned(d.reseller))j["reselleruuid"]=application_uuid_string(d.reseller);
    if(assigned(d.order))j["orderuuid"]=application_uuid_string(d.order);
    if(d.dispatch_timestamp)j["dispatchtimestamp"]=d.dispatch_timestamp;
    if(!d.barcode.empty())j["barcode"]=d.barcode;
    if(assigned(d.last_scan))j["lastscanuuid"]=application_uuid_string(d.last_scan);
    if(d.last_scan_timestamp)j["lastscantimestamp"]=d.last_scan_timestamp;
    return j;
}
nlohmann::ordered_json decode_squiz_attribute(const MamAttributes& a){
    // Some drives report private attributes as ASCII even when binary was
    // requested. Recognition still requires the exact binary schema and CRC.
    const auto it=a.find(squiz_attribute_id);if(it==a.end() || it->second.format>1)return nullptr;
    try{return application_data_json(decode_application_data(it->second.bytes));}catch(const std::exception&){return nullptr;}
}
Bytes squiz_write_parameter_list(const Bytes& payload){
    decode_application_data(payload);
    Bytes bytes(9,0);put(bytes,0,133,4);put(bytes,4,squiz_attribute_id,2);put(bytes,7,128,2);
    bytes.insert(bytes.end(),payload.begin(),payload.end());return bytes;
}
MamAttributes update_mam_application(const MamAttributes& expected,const ApplicationUpdate& u,const ReadMam& read,const WriteSquiz& write){
    if(!u.requested)throw std::runtime_error("CM user-data update was not explicitly requested");
    for(const auto id:{uint16_t(0x0400),uint16_t(0x0401)}){
        const auto it=expected.find(id);
        if(it==expected.end() || std::all_of(it->second.bytes.begin(),it->second.bytes.end(),[](uint8_t b){return b==0 || b==' ';}))
            throw std::runtime_error("CM update requires cartridge manufacturer and serial identity");
    }
    const auto same=[](const MamAttributes& a,const MamAttributes& b){
        if(a.size()!=b.size())return false;
        for(const auto& [id,value]:a){const auto it=b.find(id);
            if(it==b.end() || value.format!=it->second.format || value.bytes!=it->second.bytes || value.read_only!=it->second.read_only)return false;}
        return true;
    };
    const auto it=expected.find(squiz_attribute_id);Bytes existing;
    if(it!=expected.end()){
        if(it->second.format>1 || it->second.read_only)throw std::runtime_error("Squiz attribute is not writable binary-compatible data");
        existing=it->second.bytes;
    }
    const auto payload=plan_application_update(existing,u);
    if(!same(expected,read()))throw std::runtime_error("CM attributes changed before update; no write issued");
    // Never retry this call: an exception may mean that programming occurred.
    write(payload);
    const auto verified=read();auto wanted=expected;wanted[squiz_attribute_id]={0,payload,false};
    const auto stored=verified.find(squiz_attribute_id);
    if(stored!=verified.end() && stored->second.format<=1 && !stored->second.read_only && stored->second.bytes==payload)
        wanted[squiz_attribute_id]=stored->second;
    // Creating an attribute consumes free MAM space. Permit only a well-formed
    // non-increasing capacity value, with descriptor metadata preserved. Existing
    // record updates and every unrelated attribute retain exact comparison.
    if(it==expected.end()){
        const auto before=expected.find(0x0004),after=verified.find(0x0004);
        if(before!=expected.end() && after!=verified.end() && before->second.format==0 && after->second.format==0 &&
            before->second.bytes.size()==8 && after->second.bytes.size()==8 && before->second.read_only==after->second.read_only &&
            get(after->second.bytes,0,8)<=get(before->second.bytes,0,8))wanted[0x0004]=after->second;
    }
    if(!same(wanted,verified)){
        std::ostringstream differences;size_t count=0;
        const auto describe=[&](uint16_t id,const std::string& reason){
            if(count++<8)differences<<"; attribute 0x"<<std::hex<<std::uppercase<<std::setw(4)<<std::setfill('0')<<id<<std::dec<<": "<<reason;
        };
        for(const auto& [id,before]:wanted){
            const auto after=verified.find(id);
            if(after==verified.end()){describe(id,"missing from readback");continue;}
            const auto& value=after->second;
            if(before.format!=value.format || before.read_only!=value.read_only)describe(id,"descriptor changed");
            else if(before.bytes.size()!=value.bytes.size())describe(id,"length "+std::to_string(before.bytes.size())+" -> "+std::to_string(value.bytes.size()));
            else if(before.bytes!=value.bytes){const auto mismatch=std::mismatch(before.bytes.begin(),before.bytes.end(),value.bytes.begin());
                describe(id,"content differs at byte "+std::to_string(mismatch.first-before.bytes.begin()));}
        }
        for(const auto& [id,value]:verified)if(!wanted.count(id))describe(id,"unexpected attribute in readback");
        if(count>8)differences<<"; additional differences omitted";
        throw std::runtime_error("CM write readback mismatch"+differences.str()+"; write may have completed, inspect cartridge; no retry or rollback attempted");
    }
    return verified;
}
}
