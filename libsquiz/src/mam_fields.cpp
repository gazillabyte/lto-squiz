// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/** @file libsquiz/src/mam_fields.cpp
 * @brief Decode named capacity, activity, host and media properties from MAM.
 * @details Shares read-only interpretation between RFID and SCSI reports. Dates
 * without a recorded timezone are never marked UTC. Byte counters are lossless
 * decimal strings; partition capacity is explicitly identified and never treated
 * as a file-size total. Unsupported records are omitted instead of hex dumped.
 */
#include "mam_fields.hpp"
#include <boost/multiprecision/cpp_int.hpp>
#include <algorithm>
#include <limits>
#include <optional>
#include <iomanip>
#include <sstream>
namespace squiz {
namespace {
using Json=nlohmann::ordered_json;
using Bytes=std::vector<uint8_t>;
std::optional<uint64_t> number(const MamAttributes& a,uint16_t id,size_t width){
    const auto it=a.find(id);
    if(it==a.end() || it->second.format!=0 || it->second.bytes.size()!=width)return {};
    uint64_t value{};for(auto b:it->second.bytes)value=(value<<8)|b;return value;
}
Json ascii_field(const MamAttributes& a,uint16_t id,size_t width){
    const auto it=a.find(id);if(it==a.end() || it->second.format!=1 || it->second.bytes.size()!=width)return nullptr;
    std::string s(it->second.bytes.begin(),it->second.bytes.end());
    while(!s.empty() && (s.back()==0 || s.back()==' '))s.pop_back();
    if(s.empty() || std::any_of(s.begin(),s.end(),[](unsigned char c){return c<32 || c>126;}))return nullptr;
    return s;
}
bool valid_date(const std::string& s){
    if(s.size()!=8 || s.find_first_not_of("0123456789")!=std::string::npos)return false;
    const int y=std::stoi(s.substr(0,4)),m=std::stoi(s.substr(4,2)),d=std::stoi(s.substr(6,2));
    if(y<1 || m<1 || m>12)return false;
    const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    return d>=1 && d<=days[m-1]+(m==2 && y%4==0 && (y%100!=0 || y%400==0));
}
void put(Json& j,const char* key,const Json& value){if(!value.is_null() && !(value.is_string() && value.get_ref<const std::string&>().empty()))j[key]=value;}
}
namespace detail {
std::string decimal(const Bytes& bytes,size_t first,size_t count){
    boost::multiprecision::cpp_int value=0;
    for(size_t n=0;n<count;++n){value<<=8;value+=bytes.at(first+n);}return value.str();
}
Json mam_text(const MamAttributes& a,uint16_t id,size_t width){
    const auto it=a.find(id);if(it==a.end() || it->second.bytes.size()!=width)return nullptr;
    if(it->second.format==1)return ascii_field(a,id,width);
    if(it->second.format!=2)return nullptr;
    unsigned encoding=0;const auto loc=a.find(0x0805);
    if(loc!=a.end()){
        if(loc->second.format!=0 || loc->second.bytes.size()!=1)return nullptr;
        encoding=loc->second.bytes[0];
    }
    const auto& b=it->second.bytes;std::string s;
    if(encoding==0 || encoding==0x81){
        const auto end=std::find(b.begin(),b.end(),0);s.assign(b.begin(),end);
        if(encoding==0 && std::any_of(s.begin(),s.end(),[](unsigned char c){return c>=128;}))return nullptr;
    }else if(encoding==0x80){
        if(b.size()%2)return nullptr;
        for(size_t p=0;p<b.size();p+=2){const auto ch=unsigned(b[p])*256+b[p+1];if(!ch)break;
            if(ch>=0xD800 && ch<=0xDFFF)return nullptr; // UCS-2 has no surrogate pairs.
            if(ch<128)s+=char(ch);
            else if(ch<2048){s+=char(0xC0|(ch>>6));s+=char(0x80|(ch&63));}
            else{s+=char(0xE0|(ch>>12));s+=char(0x80|((ch>>6)&63));s+=char(0x80|(ch&63));}
        }
    }else return nullptr;
    while(!s.empty() && s.back()==' ')s.pop_back();
    if(s.empty() || std::any_of(s.begin(),s.end(),[](unsigned char c){return c<32 || c==127;}))return nullptr;
    try{Json(s).dump();return s;}catch(const std::exception&){return nullptr;}
}
Json application_fields(const MamAttributes& a){
    Json j=Json::object();
    for(const auto& field:std::initializer_list<std::pair<const char*,std::pair<uint16_t,size_t>>>{
        {"applicationvendor",{0x0800,8}},{"applicationname",{0x0801,32}},
        {"applicationversion",{0x0802,8}},{"applicationformatversion",{0x080B,16}}})
        put(j,field.first,ascii_field(a,field.second.first,field.second.second));
    put(j,"usermediumtextlabel",mam_text(a,0x0803,160));
    put(j,"owninghost",mam_text(a,0x0807,80));
    const auto date=ascii_field(a,0x0804,12);
    if(date.is_string()){
        const auto s=date.get<std::string>();
        if(s.size()==12 && s.find_first_not_of("0123456789")==std::string::npos && valid_date(s.substr(0,8))){
            const auto h=std::stoi(s.substr(8,2)),m=std::stoi(s.substr(10,2));
            if(h<=24 && m<60 && (h!=24 || m==0))j["mamwrittenat"]=s.substr(0,4)+"-"+s.substr(4,2)+"-"+s.substr(6,2)+"T"+s.substr(8,2)+":"+s.substr(10,2);
        }
    }
    const auto pool=mam_text(a,0x0808,160);
    if(pool.is_string()){
        const auto s=pool.get<std::string>();const auto bracket=s.find('[');
        if(bracket==std::string::npos){if(s.find(']')==std::string::npos)j["mediapoolname"]=s;}
        else if(s.back()==']' && s.find('[',bracket+1)==std::string::npos && s.find(']')==s.size()-1){
            if(bracket)j["mediapoolname"]=s.substr(0,bracket);
            if(bracket+2<s.size())j["mediapooladditionalinfo"]=s.substr(bracket+1,s.size()-bracket-2);
        }
    }
    return j;
}
std::string tapealert_name(unsigned flag){
    switch(flag){
    case 1:return "read_warning";case 2:return "write_warning";case 3:return "hard_error";
    case 4:return "media_error";case 5:return "read_failure";case 6:return "write_failure";
    case 7:return "media_life";case 8:return "not_data_grade";case 9:return "write_protected";
    case 10:return "no_removal";case 11:return "cleaning_media";case 12:return "unsupported_format";
    case 14:return "unrecoverable_mechanical_failure";case 15:return "memory_chip_failure";
    case 16:return "forced_eject";case 17:return "read_only_format";case 18:return "cartridge_directory_corrupted";
    case 20:return "clean_now";case 21:return "clean_periodic";case 22:return "expired_cleaning_media";
    case 23:return "invalid_cleaning_media";case 30:return "hardware_a";case 31:return "hardware_b";
    case 32:return "interface";case 33:return "eject_media";case 34:return "firmware_download_failed";
    case 36:return "drive_temperature";case 37:return "drive_voltage";case 38:return "predictive_failure";
    case 39:return "diagnostics_required";case 50:return "lost_statistics";
    case 51:return "tape_directory_invalid_at_unload";case 52:return "tape_system_area_write_failure";
    case 53:return "tape_system_area_read_failure";case 54:return "no_start_of_data";case 55:return "load_failure";
    default:return "unmapped_flag_"+std::to_string(flag);
    }
}
}
Json CmDecoder::decode_mam_details(const MamAttributes& a) const {
    Json j=Json::object();
    const auto bytes=[&](uint16_t id)->std::optional<uint64_t>{
        auto n=number(a,id,8);if(!n || *n>std::numeric_limits<uint64_t>::max()/1048576)return {};return *n*1048576;
    };
    const auto maximum=bytes(0x0001),remaining=bytes(0x0000);
    if(maximum)j["tape"]["capacity"]["maximumbytes"]=std::to_string(*maximum);
    if(remaining)j["tape"]["capacity"]["remainingbytes"]=std::to_string(*remaining);
    if(maximum && remaining && *remaining<=*maximum)j["tape"]["capacity"]["usedbytes"]=std::to_string(*maximum-*remaining);
    if(maximum && remaining && *remaining>*maximum)j["tape"]["capacity"]["measurementsconsistent"]=false;
    if(maximum || remaining)j["tape"]["capacity"]["partition"]=0;
    for(const auto& field:std::initializer_list<std::pair<const char*,uint16_t>>{
        {"lifetimewrittenbytes",0x0220},{"lifetimereadbytes",0x0221},{"lastmountwrittenbytes",0x0222},{"lastmountreadbytes",0x0223}})
        if(auto n=bytes(field.second))j["tape"]["activity"][field.first]=std::to_string(*n);
    for(const auto& field:std::initializer_list<std::pair<const char*,uint16_t>>{{"availablebytes",0x0004},{"nominalcapacitybytes",0x0407}})
        if(auto n=number(a,field.second,8);n && *n!=std::numeric_limits<uint64_t>::max())j["tape"]["cm"][field.first]=std::to_string(*n);
    if(auto n=number(a,0x0007,2))j["tape"]["initializationcount"]=*n;
    if(auto n=number(a,0x0402,4))j["tape"]["lengthmetres"]=*n;
    if(auto n=number(a,0x0403,4))j["tape"]["widthtenthmillimetres"]=*n;
    const auto type=number(a,0x0408,1);
    if(type){
        if(*type==0 || *type==1 || *type==0x80)j["tape"]["mediumtype"]=*type==0?"data":*type==1?"cleaning":"worm";
        else j["tape"]["mediumtypecode"]=*type;
        if(*type==1)if(auto n=number(a,0x0409,2))j["tape"]["maximumcleaningcycles"]=*n;
    }
    const auto alerts=a.find(0x0002);
    if(alerts!=a.end() && alerts->second.format==0 && alerts->second.bytes.size()==8){
        Json active=Json::array();for(unsigned bit=0;bit<64;++bit)
            if(alerts->second.bytes[bit/8]&(0x80>>(bit%8)))active.push_back(detail::tapealert_name(bit+1));
        j["health"]["tapealertclear"]=active.empty();
        if(!active.empty())j["health"]["tapealertflags"]=std::move(active);
        j["health"]["tapealertsource"]="MAM previous-load flags";
    }
    for(unsigned n=0;n<4;++n){
        const auto id=uint16_t(0x020A+n);const auto it=a.find(id);
        if(it==a.end() || it->second.format!=1 || it->second.bytes.size()!=40)continue;
        MamAttributes fields{{1,{1,Bytes(it->second.bytes.begin(),it->second.bytes.begin()+8)}},
            {2,{1,Bytes(it->second.bytes.begin()+8,it->second.bytes.end())}}};
        Json drive=Json::object();put(drive,"manufacturer",ascii_field(fields,1,8));put(drive,"id",ascii_field(fields,2,32));
        if(!drive.empty())j["usage"].push_back({{"mountsago",n},{"drive",std::move(drive)}});
    }
    const auto app=detail::application_fields(a);if(!app.empty())j["application"]=app;
    const auto vendor=decode_vendor_attributes(a);if(!vendor.empty())j["vendor"]=vendor;
    return j;
}
Json CmDecoder::decode_vendor_attributes(const MamAttributes& a,const std::string& drive_vendor) const {
    Json fields=Json::object();
    auto vendor=drive_vendor;while(!vendor.empty() && vendor.back()==' ')vendor.pop_back();
    for(const auto& [id,attribute]:a){
        // Private extensions only; do not repeat LTFS or Squiz interpretation.
        if(id<0x1000 || id==0x1623 || id==0x1700 || attribute.bytes.empty())continue;
        std::ostringstream hex;hex<<"0x"<<std::hex<<std::nouppercase<<std::setw(4)<<std::setfill('0')<<id;
        std::string key=hex.str();
        Json field={{"format",attribute.format==0?"binary":attribute.format==1?"ascii":attribute.format==2?"text":"reserved"},
            {"bytecount",attribute.bytes.size()},{"readonly",attribute.read_only}};
        if(vendor=="IBM"){
            if(id==0x1000 && attribute.format==0 && attribute.bytes.size()==28)key="uniquecartridgeidentity";
            else if(id==0x1001 && attribute.format==0 && attribute.bytes.size()==24)key="alternateuniquecartridgeidentity";
            else if(id==0x1010 && attribute.format==0 && attribute.bytes.size()==1){key="mediumoptimizationneeded";field["value"]=attribute.bytes[0]!=0;}
            else if(id==0x1011 && attribute.format==0 && attribute.bytes.size()==1){key="mediumoptimizationversion";field["value"]=attribute.bytes[0];}
            else if(id==0x1100 && attribute.format==0 && attribute.bytes.size()==8){key="totaltapemotionmetres";field["value"]=detail::decimal(attribute.bytes,0,8);}
            if(key!=hex.str())field["attributeid"]=hex.str();
        }
        if(attribute.format==1)put(field,"value",ascii_field(a,id,attribute.bytes.size()));
        else if(attribute.format==2)put(field,"value",detail::mam_text(a,id,attribute.bytes.size()));
        fields[key]=std::move(field);
    }
    if(fields.empty())return Json::object();
    return Json{{"attributes",std::move(fields)}};
}
}
