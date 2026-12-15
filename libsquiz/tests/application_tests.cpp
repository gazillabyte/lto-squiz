// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/tests/application_tests.cpp
 * @brief Validate application tests with isolated fixtures.
 * @details Checks the independent CRC golden record, exact offsets, consent, ownership, flags, overflow, snapshot verification and raw MAM002 planning using synthetic memory images. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
// Entirely synthetic fixtures; CRC golden value calculated independently with zlib.
#include <squiz/squiz.hpp>
#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace squiz;
using Bytes=std::vector<uint8_t>;
void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
template<class F>void rejects(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}check(failed,"Unsafe update accepted");}
uint32_t reference_crc(const Bytes& b){uint32_t c=0xFFFFFFFF;
    for(size_t i=0;i<124;++i){c^=b[i];for(int bit=0;bit<8;++bit)c=(c>>1)^((c&1)?0xEDB88320:0);}return c^0xFFFFFFFF;}
void seal_crc(Bytes& b){const auto c=reference_crc(b);for(size_t i=0;i<4;++i)b[124+i]=uint8_t(c>>(24-8*i));}
uint8_t mul(uint8_t a,uint8_t b){uint8_t r{};while(b){if(b&1)r^=a;a=uint8_t((a<<1)^((a&128)?0x11D:0));b>>=1;}return r;}
void seal_page(Bytes& b,size_t p,size_t n){
    uint8_t a=1,c=1;for(int i=0;i<201;++i)a=mul(a,2);for(int i=0;i<246;++i)c=mul(c,2);
    std::array<uint8_t,4> r{};for(size_t i=p;i<p+n-4;++i){auto f=uint8_t(b[i]^r[0]);r={uint8_t(r[1]^mul(f,a)),uint8_t(r[2]^mul(f,c)),uint8_t(r[3]^mul(f,a)),f};}
    std::copy(r.begin(),r.end(),b.begin()+p+n-4);
}
void word(Bytes& b,size_t p,uint16_t value){b.at(p)=uint8_t(value>>8);b.at(p+1)=uint8_t(value);}
Bytes raw_fixture(){
    Bytes b(16320);b[0]=1;b[1]=2;b[2]=3;b[3]=4;b[4]=4;b[5]=16;b[7]=3;b[32]=7;
    word(b,36,0x0FFE);word(b,38,64);word(b,40,0x0FFF);word(b,42,256);seal_page(b,36,12);
    word(b,256,0x0FFE);word(b,258,512);word(b,260,0x0FFE);word(b,262,512);
    word(b,264,0x0FFF);word(b,266,16320);seal_page(b,256,16);return b;
}
int main(){try{
    ApplicationData d;d.owner=application_uuid("00112233-4455-6677-8899-aabbccddeeff");
    d.last_scan=application_uuid("11223344-5566-7788-99aa-bbccddeeff00");d.barcode="TEST0001";d.last_scan_timestamp=1;d.update_counter=1;
    const auto bytes=encode_application_data(d);
    check(bytes.size()==128 && bytes[6]==0 && bytes[7]==0x71 && bytes[89]==0 && bytes[97]==1 && bytes[101]==1,"Layout or endianness changed");
    check(bytes[124]==0xB2 && bytes[125]==0x27 && bytes[126]==0x20 && bytes[127]==0x63 && reference_crc(bytes)==0xB2272063,"Golden CRC disagrees");
    check(encode_application_data(decode_application_data(bytes))==bytes,"Payload round trip failed");
    check(application_uuid_string(d.owner)=="00112233-4455-6677-8899-aabbccddeeff","UUID byte order changed");
    for(size_t i=0;i<128;++i){auto bad=bytes;bad[i]^=0x80;rejects([&]{decode_application_data(bad);});}
    for(const auto offset:{size_t(4),size_t(6),size_t(102),size_t(73)}){auto bad=bytes;bad[offset]^=0x80;seal_crc(bad);rejects([&]{decode_application_data(bad);});}
    rejects([&]{application_uuid("not-a-uuid");});
    d.barcode="12345678901";rejects([&]{encode_application_data(d);});d.barcode="TEST0001";
    ApplicationUpdate u;u.last_scan=d.last_scan;u.last_scan_timestamp=2;
    rejects([&]{plan_application_update({},u);});u.requested=true;
    const auto created=plan_application_update({},u);check(decode_application_data(created).update_counter==1,"First update counter must be one");
    check(plan_application_update(Bytes(128),u)==created,"Empty allocation initialization disagrees");
    rejects([&]{plan_application_update(Bytes(127),u);});rejects([&]{plan_application_update(Bytes(128,0xFF),u);});
    const auto updated=decode_application_data(plan_application_update(bytes,u));
    check(updated.owner==d.owner && updated.barcode==d.barcode && updated.update_counter==2,"Registration was not preserved");
    u.fallback_barcode="LIBRARY001";
    check(decode_application_data(plan_application_update(created,u)).barcode=="LIBRARY001","Existing Squiz record with empty barcode was not populated");
    check(decode_application_data(plan_application_update(bytes,u)).barcode==d.barcode,"Existing Squiz barcode was overwritten by a library label");
    check(decode_application_data(plan_application_update({},u)).barcode=="LIBRARY001","New Squiz record did not use the tape barcode");
    u.fallback_barcode.clear();
    u.barcode="";check(decode_application_data(plan_application_update(bytes,u)).barcode.empty(),"Explicit clear was ignored");u.barcode.reset();
    d.update_counter=std::numeric_limits<uint32_t>::max();rejects([&]{plan_application_update(encode_application_data(d),u);});
    MamAttributes attributes{{0x0400,{1,{'T','E','S','T',' ',' ',' ',' '}}},{0x0401,{1,Bytes(32,'X')}}};
    auto state=attributes;int reads{},writes{};
    const auto read=[&]{++reads;return state;};const auto write=[&](const Bytes& payload){++writes;state[squiz_attribute_id]={0,payload};};
    auto off=u;off.requested=false;rejects([&]{update_mam_application(attributes,off,read,write);});check(!reads && !writes,"Default-off operation touched transport");
    const auto verified=update_mam_application(attributes,u,read,write);check(reads==2 && writes==1 && verified.count(squiz_attribute_id),"Verified update did not execute exactly once");
    const auto parameters=squiz_write_parameter_list(created);check(parameters.size()==137 && parameters[3]==133 && parameters[4]==0x17 && parameters[5]==0 && parameters[8]==128,"WRITE ATTRIBUTE framing changed");
    check(CmDecoder{}.decode_mam_attributes(verified)["tape"]["app"]["squiz"]["lastscanuuid"]==application_uuid_string(u.last_scan),"MAM report omitted Squiz data");
    state=attributes;state[0x0401].bytes[0]='Y';writes=0;rejects([&]{update_mam_application(attributes,u,read,write);});check(!writes,"Stale identity was written");
    state=attributes;rejects([&]{update_mam_application(attributes,u,read,[&](const Bytes&){++writes;});});check(writes==1,"Mismatch caused a write retry");
    state=attributes;state[squiz_attribute_id]={2,bytes};writes=0;rejects([&]{update_mam_application(state,u,read,write);});check(!writes,"Localized text data overwritten");
    state[squiz_attribute_id]={0,bytes,true};rejects([&]{update_mam_application(state,u,read,write);});check(!writes,"Read-only attribute overwritten");
    auto capacity_attributes=attributes;capacity_attributes[4]={0,{0,0,0,0,0,0,0x0B,0xB8},true}; // Synthetic 3000 bytes.
    state=capacity_attributes;writes=0;
    const auto normalized=update_mam_application(capacity_attributes,u,read,[&](const Bytes& p){
        ++writes;state[squiz_attribute_id]={1,p};state[4].bytes={0,0,0,0,0,0,0x0B,0x34}; // 2868 bytes.
    });
    check(writes==1 && decode_squiz_attribute(normalized)["updatecounter"]==1,"ASCII descriptor/free-space allocation normalization failed");
    const auto next_normalized=update_mam_application(normalized,u,read,[&](const Bytes& p){++writes;state[squiz_attribute_id]={1,p};});
    check(decode_squiz_attribute(next_normalized)["updatecounter"]==2,"Existing valid ASCII-labelled Squiz record could not be updated");
    state=capacity_attributes;writes=0;
    rejects([&]{update_mam_application(capacity_attributes,u,read,[&](const Bytes& p){++writes;state[squiz_attribute_id]={1,p};state[4].bytes.pop_back();});});
    check(writes==1,"Malformed capacity caused a write retry");
    state=capacity_attributes;
    writes=0;bool detailed_mismatch=false;
    try{update_mam_application(capacity_attributes,u,read,[&](const Bytes& p){++writes;state[squiz_attribute_id]={1,p};state[0x0401].bytes[0]='Z';});}
    catch(const std::exception& e){const std::string message=e.what();detailed_mismatch=message.find("attribute 0x0401: content differs at byte 0")!=std::string::npos && message.find("write may have completed")!=std::string::npos;}
    check(detailed_mismatch && writes==1,"Mismatch diagnostics lost the attribute/offset or retried a write");
    state=capacity_attributes;state[squiz_attribute_id]={1,Bytes(128,'A')};writes=0;
    rejects([&]{update_mam_application(state,u,read,write);});check(!writes,"Foreign ASCII payload overwritten");
    auto raw=raw_fixture();const auto plan=plan_raw_application_update(raw,u);
    check(!plan.blocks.empty() && plan.blocks.back()==8 && raw_squiz_payload(plan.after)==created,"Raw application initialization failed");
    check(std::equal(raw.begin(),raw.begin()+256,plan.after.begin()),"Factory region changed");
    auto simulated=raw;for(const auto n:plan.blocks){check(n>7 && n<255,"Unsafe RF block");std::copy_n(plan.after.begin()+n*32,32,simulated.begin()+n*32);}
    check(simulated==plan.after,"Raw block plan did not reproduce after-image");
    const auto next=plan_raw_application_update(plan.after,u);check(decode_application_data(raw_squiz_payload(next.after)).update_counter==2,"Raw update counter not incremented");
    check(CmDecoder{}.decode(next.after)["tape"]["app"]["squiz"]["updatecounter"]==2,"Raw report omitted Squiz data");
    // Existing LTFS application records and partition selectors remain byte-exact.
    auto ltfs=raw_fixture();word(ltfs,256,0x1200);word(ltfs,262,3616);seal_page(ltfs,256,16);
    word(ltfs,512,0x1200);word(ltfs,514,3104);std::copy_n("MAM002",6,ltfs.begin()+516);
    word(ltfs,522,0x0801);word(ltfs,524,32);std::fill_n(ltfs.begin()+526,32,' ');std::copy_n("LTFS",4,ltfs.begin()+526);
    word(ltfs,558,0x080C);word(ltfs,560,0x1008);std::fill_n(ltfs.begin()+562,8,0x42);
    word(ltfs,570,0x0FFF);seal_page(ltfs,512,3104);
    const auto ltfs_plan=plan_raw_application_update(ltfs,u);
    check(std::equal(ltfs.begin(),ltfs.begin()+570,ltfs_plan.after.begin()),"Existing LTFS record/selector/table changed");
    check(std::equal(ltfs.begin()+3616,ltfs.end(),ltfs_plan.after.begin()+3616),"Unrelated raw CM pages changed");
    check(decode_application_data(raw_squiz_payload(ltfs_plan.after)).update_counter==1,"Squiz record not added beside LTFS data");
    auto foreign=plan.after;foreign[526]='X';seal_page(foreign,512,3104);rejects([&]{plan_raw_application_update(foreign,u);});
    raw[32]=8;rejects([&]{plan_raw_application_update(raw,u);});
    std::cout<<"Squiz application encoding, consent, ownership, CRC, update and raw-plan tests passed.\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
