// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/** @file libsquiz/tests/mam_fields_tests.cpp
 * @brief Verify named MAM forensic fields with synthetic attribute maps.
 * @details Checks localized labels, valid/invalid dates, units, counters, missing
 * values, coherency disagreements, deduplication and existing Squiz data through
 * the shared report API. No device I/O, CM programming or real captures are used.
 */
#include <squiz/squiz.hpp>
#include <iostream>
#include <limits>
#include <stdexcept>
namespace {
using namespace squiz;
using Bytes=std::vector<uint8_t>;
using Json=nlohmann::ordered_json;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
MamAttribute binary(uint64_t n,size_t width=8){Bytes b(width);for(size_t i=0;i<width;++i)b[width-i-1]=uint8_t(n>>(i*8));return {0,b};}
MamAttribute text(const std::string& s,size_t width,uint8_t format=1){Bytes b(s.begin(),s.end());b.resize(width,format==2?0:' ');return {format,b};}
MamAttributes fixture(){
    return {{0x0400,text("SYNTH",8)},{0x0401,text("SYNTHETIC001",32)},{0x0405,binary(0x58,1)},
        {0x0000,binary(30)},{0x0001,binary(100)},{0x0002,binary(0)},
        {0x0003,binary(12)},{0x0004,binary(1024)},{0x0007,binary(2,2)},
        {0x0220,binary(1234)},{0x0221,binary(456)},{0x0222,binary(0)},{0x0223,binary(8)},
        {0x0402,binary(846,4)},{0x0403,binary(127,4)},{0x0407,binary(16384)},{0x0408,binary(0x80,1)},
        {0x020A,text("IBM     DRIVE001",40)},{0x020C,text("HP      DRIVE003",40)},
        {0x0800,text("SYNTH",8)},{0x0801,text("LTFS",32)},{0x0802,text("2.4.5",8)},
        {0x0803,text("Collection",160,2)},{0x0804,text("202402291230",12)},{0x0805,binary(0,1)},
        {0x0807,text("ARCHIVE-HOST",80,2)},{0x0808,text("Research[project=weather]",160,2)}};
}
Json decode(const MamAttributes& a){return CmDecoder{}.decode_mam_attributes(a);}
}
int main(){try{
    auto a=fixture();auto j=decode(a);
    check(j["tape"]["app"]["ltfs"]["mamwrittendatetime"]=="2024-02-29T12:30","Date/time lost or incorrectly marked UTC");
    check(j["tape"]["app"]["ltfs"]["owninghost"]=="ARCHIVE-HOST" && j["tape"]["app"]["ltfs"]["usermediumtextlabel"]=="Collection","Explicit ASCII localization was ignored");
    check(j["tape"]["app"]["ltfs"]["mediapoolname"]=="Research" && j["tape"]["app"]["ltfs"]["mediapooladditionalinfo"]=="project=weather","Media-pool fields not separated");
    check(!j.contains("application"),"LTFS host fields duplicated in a generic application section");
    check(j["tape"]["capacity"]["maximumbytes"]=="104857600" && j["tape"]["capacity"]["remainingbytes"]=="31457280" && j["tape"]["capacity"]["partition"]==0,"Capacity unit/partition incorrect");
    check(j["tape"]["activity"]["lastmountwrittenbytes"]=="0" && j["tape"]["activity"]["lifetimewrittenbytes"]=="1293942784","Counter conversion or zero preservation failed");
    check(j["tape"]["cm"]["nominalcapacitybytes"]=="16384" && j["tape"]["cm"]["availablebytes"]=="1024","Chip capacity confused with tape capacity");
    check(j["tape"]["mediumtype"]=="worm" && j["tape"]["initializationcount"]==2,"Medium type or initialization count missing");
    check(j["health"]["tapealertclear"]==true && !j["health"].contains("tapealertflagshex"),"Raw or absent alert data leaked");
    check(j["usage"].size()==2 && j["usage"][1]["mountsago"]==2 && j["usage"][0]["drive"]["id"]=="DRIVE001","Drive history gap/identity lost");
    a[0x0002].bytes[0]=0x80;j=decode(a);check(j["health"]["tapealertflags"][0]=="read_warning","TapeAlert bit order or name wrong");
    a[0x0805]=binary(0x81,1);a[0x0803]=text("Archive \xC3\xA9",160,2);j=decode(a);check(j["tape"]["app"]["ltfs"]["usermediumtextlabel"]=="Archive \xC3\xA9","UTF-8 label lost");
    a[0x0805]=binary(0x80,1);Bytes ucs(160);ucs[1]='A';ucs[2]=0x65;ucs[3]=0xE5;a[0x0803]={2,ucs};j=decode(a);check(j["tape"]["app"]["ltfs"]["usermediumtextlabel"]=="A\xE6\x97\xA5","UCS-2BE text was not decoded");
    a[0x0803].bytes[0]=0xD8;j=decode(a);check(!j["tape"]["app"]["ltfs"].contains("usermediumtextlabel"),"Invalid UCS-2 surrogate accepted");
    a=fixture();a[0x0804]=text("202302291230",12);j=decode(a);check(!j["tape"]["app"]["ltfs"].contains("mamwrittendatetime"),"Invalid date emitted");
    a[0x0804]=text("202402292400",12);j=decode(a);check(j["tape"]["app"]["ltfs"]["mamwrittendatetime"]=="2024-02-29T24:00","Valid end-of-day timestamp rejected");
    a[0x0804]=text("202402292430",12);j=decode(a);check(!j["tape"]["app"]["ltfs"].contains("mamwrittendatetime"),"Invalid 24-hour timestamp accepted");
    a[0x0000]=binary(std::numeric_limits<uint64_t>::max());j=decode(a);check(!j["tape"]["capacity"].contains("remainingbytes"),"Unknown/overflowed capacity emitted");
    a=fixture();a[0x0009]=binary(7,4);
    const std::string id="00000000-0000-0000-0000-000000000001";a[0x0820]=text(id,36,0);
    Bytes vci(1+8+18+43);vci[0]=8;vci[8]=7;vci[16]=4;vci[24]=9;vci[26]=43;
    std::copy_n("LTFS",4,vci.begin()+27);std::copy(id.begin(),id.end(),vci.begin()+32);vci.back()=1;a[0x080C]={0,vci};
    j=decode(a);const auto& ci=j["tape"]["app"]["ltfs"]["volumecoherencyinformation"];
    check(ci["changereferencematches"]==true && ci["volumeuuidmatches"]==true && ci["indexgeneration"]=="4","Coherency named fields wrong");
    check(!ci.contains("vcrhex") && !ci.contains("applicationspecifichex") && !ci.contains("ltfsvolumeuuid") && !ci.contains("recordedvolumeuuid"),"Raw or repeated coherency values emitted");
    a[0x080C].bytes[8]=8;a[0x080C].bytes[67]='2';j=decode(a);
    check(j["tape"]["app"]["ltfs"]["volumecoherencyinformation"]["recordedchangereference"]=="8" && j["tape"]["app"]["ltfs"]["volumecoherencyinformation"]["volumeuuidmatches"]==false,"Conflicting forensic values suppressed");
    ApplicationData data;data.barcode="SYNTH001";a[squiz_attribute_id]={0,encode_application_data(data)};j=decode(a);
    check(j["tape"]["app"]["squiz"]["barcode"]=="SYNTH001" && j["tape"]["app"]["ltfs"]["isltfs"]==true,"Existing Squiz/LTFS data lost");
    a[0x0801]=text("Backup",32);j=decode(a);check(!j.value("tape",nlohmann::ordered_json::object()).value("app",nlohmann::ordered_json::object()).contains("ltfs") && j["tape"]["app"]["applicationname"]=="Backup","Non-LTFS application identity lost");
    MamAttributes label_only{{0x0803,text("LTO Squiz test marker",160,2)}};
    auto label=decode(label_only);
    check(label["tape"]["app"]["usermediumtextlabel"]=="LTO Squiz test marker" && !label["tape"]["app"].contains("unknown"),"Standard non-LTFS label incorrectly classified as unknown");
    label_only[0x0803]={2,{255}};
    check(decode(label_only)["tape"]["app"]["unknown"][0]["rawhex"]=="ff","Undecodable label bytes lost");
    a[0x0405]=binary(0x5D,1);check(decode(a)["tape"]["ltogeneration"]==7,"M8 density misidentified as LTO-8");
    a[0x0405]=binary(0x5E,1);check(decode(a)["tape"]["ltogeneration"]==8,"LTO-8 density misidentified as LTO-7");
    a=fixture();auto second=a;second[0x0000]=binary(90);second.erase(0x080C);
    j=CmDecoder{}.decode_mam_partitions({{0,a},{1,second}});
    check(!j["tape"].contains("capacity") && j["tape"]["partitions"].size()==2,"Partition capacities duplicated or lost");
    check(j["tape"]["partitions"][1]["partition"]==1 &&
        j["tape"]["partitions"][1]["capacity"]["usedbytes"]=="10485760","Partition number or capacity mixed up");
    check(!j["tape"]["partitions"][1].contains("volumecoherencyinformation"),"Coherency inherited from another partition");
    a=fixture();a[0x1401]=text("Synthetic backup label",32);a[0x1401].read_only=true;
    a[0x1402]={0,{1,2,3,4}};a[0x1403]={1,{}};a[0x1010]=binary(1,1);a[0x1100]=binary(12345);
    auto decoded_unknown=decode(a);
    auto unknown=decoded_unknown["tape"]["app"]["unknown"];
    check(unknown.size()==2 && unknown[0]["attributeid"]=="0x1401" && unknown[0]["readonly"]==true,"Unknown application metadata lost");
    check(unknown[1]["rawhex"]=="01020304" && unknown[1]["format"]==0 && unknown[1]["bytecount"]==4,"Binary application bytes lost");
    check(!decoded_unknown.contains("vendor"),"Vendor enrichment unexpectedly emitted");
    a[0x1700]={0,{0,255,0,128}};auto invalid=decode(a)["tape"]["app"];
    check(!invalid.contains("squiz") && invalid["unknown"].back()["rawhex"]=="00ff0080","Foreign Squiz record discarded or misidentified");
    a.erase(0x1700);
    j=CmDecoder{}.decode_mam_attributes(a);
    check(!j.contains("source") && !j.contains("vendor"),"Host enrichment emitted");
    a[0x1700]={0,encode_application_data(data)};a[0x1623]=binary(0,1);
    second=a;second[0x1401]=text("Second partition label",32);
    j=CmDecoder{}.decode_mam_partitions({{0,a},{1,second}});
    check(j["tape"]["app"]["unknown"].size()==1 && j["tape"]["app"]["unknown"][0]["attributeid"]=="0x1402","Shared unknown records duplicated or lost");
    check(j["tape"]["partitions"][1]["app"]["unknown"][0]["attributeid"]=="0x1401" && j["tape"]["partitions"][1]["app"]["unknown"][0]["rawhex"]!=j["tape"]["partitions"][0]["app"]["unknown"][0]["rawhex"],"Partition-specific application bytes lost");
    check(!j.contains("vendor"),"Removed vendor section returned");
    std::cout<<"Named MAM fields, dates, localization, vendor extensions, partition separation and Squiz preservation passed.\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
