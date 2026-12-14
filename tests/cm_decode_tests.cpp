// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/cm_decode_tests.cpp
 * @brief Validate cm decode tests with isolated fixtures.
 * @details Exercises synthetic golden manufacturer/status/usage and MAM pages, integrity failures, LTFS eligibility, capture identity and JSON schema preservation. Optional local diagnostic input is distinct from committed synthetic fixtures. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <squiz/decoder.hpp>
#include "cm_page_fixtures.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
using Bytes=std::vector<uint8_t>;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
void require_lowercase_keys(const nlohmann::ordered_json& value) {
    if (value.is_object()) for (const auto& [key,field]:value.items()) {
        require(key.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ")==std::string::npos,"JSON keys must be lowercase at every depth");
        require_lowercase_keys(field);
    }
    else if (value.is_array()) for (const auto& field:value) require_lowercase_keys(field);
}
Bytes unhex(const std::string& text) {
    Bytes b;
    for (size_t p=0;p<text.size();p+=2) b.push_back(static_cast<uint8_t>(std::stoul(text.substr(p,2),nullptr,16)));
    return b;
}
void place(Bytes& memory,size_t at,const char* text) {
    const auto bytes=unhex(text); std::copy(bytes.begin(),bytes.end(),memory.begin()+at);
}
Bytes fixture(bool modern) {
    Bytes b(modern?16320:4096);
    b[0]=1;b[1]=2;b[2]=3;b[3]=4;b[4]=4;b[5]=modern?16:4;b[7]=modern?3:1;
    place(b,36,modern?modern_protected_table:legacy_protected_table);
    place(b,64,modern?modern_manufacturer:legacy_manufacturer);
    place(b,128,modern?modern_unprotected_table:legacy_unprotected_table);
    place(b,160,modern?modern_status:legacy_status);
    place(b,modern?256:192,modern?modern_usage:legacy_usage);
    return b;
}
int main(int argc,char** argv) {
    try {
        if (argc==2) {
            std::ifstream input(argv[1],std::ios::binary);
            if (!input) throw std::runtime_error("Cannot open CM sample");
            Bytes b(std::istreambuf_iterator<char>(input),{});
            std::cout << squiz::CmDecoder{}.decode(b).dump(2) << '\n';
            return 0;
        }
        for (bool modern:{false,true}) {
            auto memory=fixture(modern);
            auto result=squiz::CmDecoder{}.decode(memory);
            require_lowercase_keys(result);
            require(result["tape"]["cm"]["type"].is_number_integer() && result["tape"]["cm"]["type"]==(modern?3:1),"CM type must be an unpadded JSON number");
            require(result["tape"]["manufacturer"].is_string() && result["tape"]["manufacturer"]=="TESTCO","Manufacturer must be a tape-level string");
            require(!result["tape"]["cm"].contains("cartridgetypecode"),"The raw cartridge type code must stay internal");
            require(result["tape"]["ltogeneration"]==(modern?6:1),"Generation decode failed");
            require(result["tape"]["serial"]=="TEST000001" && result["tape"]["manufacturedat"]=="20201231","Identity fields failed");
            require(result["tape"]["usagecount"]==(modern?"5":"7"),"Status thread count failed");
            require(!result["tape"]["cm"].contains("ltogeneration") && !result["tape"]["cm"].contains("manufacturedat") && !result["tape"]["cm"].contains("usagecount"),"Tape fields must not remain duplicated inside cm");
            if (!modern) {
                require(result["health"]["tapealertflags"]==nlohmann::ordered_json::array({"read_warning"}),"TapeAlert bit order failed");
                require(result["health"]["unloadstatus"]=="normal","Zero unload status must be preserved");
            } else require(!result.contains("health"),"Unverified modern health fields must be omitted");
            require(!result["usage"][0].contains("slot"),"Internal snapshot slots must not be serialized");
            require(!result["usage"][0].contains("threadcount") && result["usage"][0]["stats"]["threadcount"]==(modern?5:7),"Usage counters must be grouped under stats");
            require(result["usage"][0]["stats"]["datasetswritten"]=="9007199254740993","64-bit counters lost precision");
            require(result["usage"][0]["drive"]["id"]==(modern?"DRIVE12345678901":"DRV0000001"),"Version-specific drive ID length failed");
            require(result["usage"][0]["drive"]["manufacturer"]=="DRIVEINC" && !result["usage"][0].contains("driveid") && !result["usage"][0].contains("drivemanufacturer"),"Drive details must be grouped under drive");
            require(result["usage"][0]["stats"]["writeretries"]==3 && result["usage"][0]["stats"]["readretries"]==4,"Version-specific counter offsets failed");
            require(!result["tape"]["cm"].contains("rawmemoryhex") && !result.contains("ltfs"),"Unavailable/raw fields must be omitted");
            const squiz::CmDecoder decoder;
            squiz::CmCapture capture{"Fixture reader \xC3\xA9","02bc88f0-b401-4639-a520-bf6df87583cd","2026-12-06T00:00:00.000Z","01020304",static_cast<uint16_t>(modern?3:1)};
            const auto document=nlohmann::ordered_json::parse(decoder.create_json(memory,capture));
            require_lowercase_keys(document);
            require(document["creator"]=="LTO Squiz" && document["tape"]==result["tape"] && document["eventid"]==capture.event_id && document["reader"]==capture.reader_name,"Decoder must create the complete UTF-8 JSON report");
            squiz::MamAttributes mam{{0x0801,{1,Bytes(32,' ')}},{0x080B,{1,Bytes(16,' ')}},{0x0009,{0,{0,0,0,0}}}};
            std::copy_n("LTFS",4,mam[0x0801].bytes.begin());
            const auto with_mam=nlohmann::ordered_json::parse(decoder.create_json(memory,capture,mam));
            require_lowercase_keys(with_mam);
            require(!with_mam.contains("mam"),"Raw MAM section must not be serialized");
            if (modern) require(with_mam["ltfs"]["applicationname"]=="LTFS","Lowercasing keys must not change field values");
            auto invalid_capture=capture;invalid_capture.expected_chip_id="FFFFFFFF";
            bool identity_rejected=false;
            try { decoder.create_json(memory,invalid_capture); } catch (const std::exception&) { identity_rejected=true; }
            require(identity_rejected,"JSON creation must reject a replacement chip");
            invalid_capture=capture;invalid_capture.event_id.clear();
            bool metadata_rejected=false;
            try { decoder.create_json(memory,invalid_capture); } catch (const std::exception&) { metadata_rejected=true; }
            require(metadata_rejected,"JSON creation must require capture metadata");
            auto corrupt=memory;corrupt[68]^=1;
            result=squiz::CmDecoder{}.decode(corrupt);
            require(!result["tape"].contains("manufacturer") && !result["tape"].contains("ltogeneration"),"Bad page check bytes must reject manufacturer fields");
            corrupt=memory;corrupt[60]^=1;
            result=squiz::CmDecoder{}.decode(corrupt);
            require(!result["tape"].contains("manufacturer") && !result.contains("usage"),"Bad protected table must prevent following pointers");
            corrupt=memory;corrupt[156]^=1;
            result=squiz::CmDecoder{}.decode(corrupt);
            require(result["tape"].contains("manufacturer") && !result.contains("usage") && !result["tape"].contains("usagecount"),"Bad unprotected table must preserve trusted identity only");
            corrupt=memory;corrupt[(modern?256:192)+36]^=1;
            result=squiz::CmDecoder{}.decode(corrupt);
            require(!result.contains("usage"),"Bad usage checksum must reject its counters");
            if (modern) require(!result["tape"].contains("usagecount"),"Modern status must be corroborated by a checked usage snapshot");
        }
        auto mam_memory=fixture(true);
        place(mam_memory,128,mam_unprotected_table);place(mam_memory,160,ring_status);
        place(mam_memory,352,ring_second_usage);place(mam_memory,512,mam002_page);
        const squiz::CmDecoder mam_decoder;
        const auto decoded_mam=mam_decoder.decode(mam_memory);
        require(!decoded_mam.contains("mam"),"Raw MAM section leaked from physical application page");
        require(decoded_mam["ltfs"]["isltfs"]==true && decoded_mam["ltfs"]["applicationvendor"]=="TESTVEND","Raw MAM002 LTFS marker not decoded");
        require(decoded_mam["ltfs"]["applicationversion"]=="1.2.3" && decoded_mam["ltfs"]["applicationformatversion"]=="2.4.0","LTFS versions missing");
        require(decoded_mam["ltfs"]["usermediumtextlabel"]=="TEST-LABEL" && decoded_mam["ltfs"]["volumeuuid"]=="00000000-0000-0000-0000-000000000001","LTFS ASCII label/UUID missing");
        require(decoded_mam["ltfs"]["volumecoherencyinformation"]["indexgeneration"]=="4" && decoded_mam["ltfs"]["volumecoherencyinformation"]["indexblock"]=="9","VCI not decoded");
        require(decoded_mam["ltfs"]["volumelockstate"]["code"]==0,"Zero LTFS lock state lost");
        require(decoded_mam["tape"]["usagecount"]=="6" && decoded_mam["usage"][0]["stats"]["threadcount"]==6 && decoded_mam["usage"][1]["stats"]["threadcount"]==5,"Ring history/latest status correlation failed");
        for (const auto* page:{mam_unknown_signature,mam_bad_length,mam_no_terminator,mam_duplicate_attribute,mam_non_ltfs}) {
            auto invalid=mam_memory; place(invalid,512,page);
            require(!mam_decoder.decode(invalid).contains("ltfs"),"Invalid/non-LTFS raw MAM page reported LTFS");
        }
        auto invalid_mam=mam_memory;invalid_mam[540]^=1;
        require(!mam_decoder.decode(invalid_mam).contains("ltfs"),"Bad MAM page check bytes accepted");
        auto unused=mam_memory;place(unused,352,ring_unused_usage);
        require(mam_decoder.decode(unused)["usage"].size()==1,"Unused history slot was emitted as a mount");
        auto unknown=fixture(true);
        place(unknown,36,unknown_manufacturer_table);place(unknown,64,unknown_manufacturer_page);
        auto skipped=squiz::CmDecoder{}.decode(unknown);
        require(!skipped["tape"].contains("manufacturer") && !skipped["tape"].contains("ltogeneration"),"Unknown manufacturer versions must be omitted even with valid checksums");
        unknown=fixture(true);place(unknown,128,unknown_usage_table);place(unknown,256,unknown_usage_page);
        skipped=squiz::CmDecoder{}.decode(unknown);
        require(!skipped.contains("usage") && !skipped["tape"].contains("usagecount"),"Unknown usage versions must not reuse a known layout");
        // Malformed pointer/header data must be bounded even before checksum validation.
        auto malformed=fixture(true);malformed[38]=0xFF;malformed[39]=0xFF;
        require(!squiz::CmDecoder{}.decode(malformed)["tape"].contains("manufacturer"),"Out-of-range table pointer was followed");
        for (size_t length:{size_t(0),size_t(31),size_t(4095)}) {
            bool rejected=false;
            try { squiz::CmDecoder{}.decode(Bytes(length)); } catch (const std::exception&) { rejected=true; }
            require(rejected,"Truncated CM was accepted");
        }
        std::cout << "Legacy and modern page layouts, identity, counters, checksums and bounds passed.\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
