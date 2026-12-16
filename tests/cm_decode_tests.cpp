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
#include <regex>
#include <iostream>
#include <stdexcept>
using Bytes=std::vector<uint8_t>;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
void require_lowercase_keys(const nlohmann::ordered_json& value) {
    if (value.is_object()) for (const auto& [key,field]:value.items()) {
        require(key!="capturedat" && key!="manufacturedat" && key!="mamwrittenat","Legacy date/time key emitted in new JSON");
        require(key.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ")==std::string::npos,"JSON keys must be lowercase at every depth");
        require_lowercase_keys(field);
    }
    else if (value.is_array()) for (const auto& field:value) require_lowercase_keys(field);
}
using namespace cm_fixture;
int main(int argc,char** argv) {
    try {
        if (argc==2 || argc==4 || (argc==6 && std::string(argv[2])=="--rfid-sample")) {
            std::ifstream input(argv[1],std::ios::binary);
            if (!input) throw std::runtime_error("Cannot open CM sample");
            Bytes b(std::istreambuf_iterator<char>(input),{});
            if(argc==4 && std::string(argv[2])=="--replay-scsi"){
                // Reinterpret a local read-only capture without a new mount or event.
                std::ifstream prior(argv[3],std::ios::binary);
                const std::string previous(std::istreambuf_iterator<char>(prior),{});
                const squiz::CmDecoder decoder;
                const auto info=decoder.parse_json(previous).at("metadata");
                require(info.at("transport")=="scsi" && info.at("cmupdated")==false &&
                    info.at("readstatus")=="complete","Expected a complete read-only SCSI report");
                squiz::ReportMetadata metadata;
                metadata.scanner=info.at("scanner").get<std::string>();
                metadata.schema_version=info.at("schemaversion").get<std::string>();
                metadata.software_version=info.at("softwareversion").get<std::string>();
                metadata.transport=squiz::ScanTransport::Scsi;metadata.read_status=squiz::ReadStatus::Complete;
                metadata.cm_updated=squiz::TruthValue::False;
                metadata.leader_loaded=info.at("leaderloaded")==true?squiz::TruthValue::True:
                    info.at("leaderloaded")==false?squiz::TruthValue::False:squiz::TruthValue::Unknown;
                std::cout<<decoder.create_json(squiz::CmRead{b,previous},metadata);return 0;
            }
            if(argc==6){
                squiz::ReportMetadata metadata;metadata.scanner=argv[3];metadata.schema_version=argv[4];
                metadata.software_version=argv[5];
                metadata.transport=squiz::ScanTransport::Rfid;metadata.read_status=squiz::ReadStatus::Complete;
                metadata.cm_updated=squiz::TruthValue::False;metadata.leader_loaded=squiz::TruthValue::Inapplicable;
                std::cout<<squiz::CmDecoder{}.create_json(b,metadata);return 0;
            }
            std::cout << (argc==4 ? squiz::CmDecoder{}.create_json(b,argv[2],argv[3]) : squiz::CmDecoder{}.create_json(b));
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
            require(result["tape"]["serial"]=="TEST000001" && result["tape"]["manufacturedate"]=="20201231","Identity fields failed");
            require(result["tape"]["usagecount"]==(modern?"5":"7"),"Status thread count failed");
            require(!result["tape"]["cm"].contains("ltogeneration") && !result["tape"]["cm"].contains("manufacturedate") && !result["tape"]["cm"].contains("usagecount"),"Tape fields must not remain duplicated inside cm");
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
            require(!result["tape"]["cm"].contains("rawmemoryhex") && !result.value("tape",nlohmann::ordered_json::object()).value("app",nlohmann::ordered_json::object()).contains("ltfs"),"Unavailable/raw fields must be omitted");
            const squiz::CmDecoder decoder;
            const auto pure=decoder.create_json(memory);
            require(pure==decoder.create_json(memory) && pure==squiz::CmDecoder{}.create_json(memory),"Raw CM JSON depends on instance/state/time");
            const auto cm_only=nlohmann::ordered_json::parse(pure);
            require(cm_only==result && cm_only["tape"]["cm"]["chipid"]=="01020304","CM-only conversion changed decoded fields or CMID byte order");
            require(!cm_only.contains("scantimestamp") && !cm_only.contains("eventid") && !cm_only.contains("reader") && !cm_only.contains("source"),"External metadata leaked into CM-only conversion");
            require(cm_only["usage"][0]["stats"]==result["usage"][0]["stats"] && cm_only["usage"][0]["stats"].size()==10,"CM-only conversion lost mount statistics");
            for(const char* key:{"suspendedwritesatappend","threadcount","datasetswritten","datasetsread","writeretries","readretries","unrecoveredwriteerrors","unrecoveredreaderrors","suspendedwrites","fatalsuspendedwrites"})
                require(cm_only["usage"][0]["stats"].contains(key),"Required decoded raw mount statistic disappeared");
            const auto labelled=decoder.create_json(memory,"Kmoon ACR122","1.0");

            auto scanner_document=nlohmann::ordered_json::parse(labelled);
            require(scanner_document.begin().key()=="metadata" && scanner_document["metadata"]["scanner"]=="Kmoon ACR122" && scanner_document["metadata"]["schemaversion"]=="1.0","Scanner/schema metadata was misplaced or changed");
            scanner_document.erase("metadata");require(scanner_document==cm_only,"Scanner metadata changed decoded CM fields or mount stats");
            auto other=nlohmann::ordered_json::parse(decoder.create_json(memory,"VeriTape CMR","1.1"));
            require(other["metadata"]["scanner"]=="VeriTape CMR" && other["metadata"]["schemaversion"]=="1.1","Caller scanner/schema values ignored");
            other.erase("metadata");require(other==cm_only,"Same raw CM changed interpretation for another scanner");
            for(const auto& blank:std::vector<std::string>{""," \t"}){
                bool rejected=false;try{decoder.create_json(memory,blank,"1.0");}catch(const std::invalid_argument&){rejected=true;}
                require(rejected,"Blank scanner accepted");
                rejected=false;try{decoder.create_json(memory,"Kmoon ACR122",blank);}catch(const std::invalid_argument&){rejected=true;}
                require(rejected,"Blank schema accepted");
            }
            const auto unicode=nlohmann::ordered_json::parse(decoder.create_json(memory,u8"Kmoon 日本","1.0"));
            require(unicode["metadata"]["scanner"]==u8"Kmoon 日本","Scanner metadata lost UTF-8");
            squiz::ReportMetadata metadata;metadata.scanner="Kmoon ACR122";metadata.schema_version="1.0";
            metadata.software_version="synthetic-build";
            metadata.transport=squiz::ScanTransport::Rfid;metadata.read_status=squiz::ReadStatus::Complete;
            metadata.cm_updated=squiz::TruthValue::False;metadata.leader_loaded=squiz::TruthValue::Inapplicable;
            auto observed=nlohmann::ordered_json::parse(decoder.create_json(memory,metadata));
            auto info=observed["metadata"];
            require(info["scantimestamp"].is_number_integer() && info["scantimestamp"].get<int64_t>()>0,"Creator did not generate epoch seconds");
            require(std::regex_match(info["eventid"].get<std::string>(),std::regex("[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}")),"Creator did not generate a v4 UUID");
            require(info["eventid"]!=nlohmann::ordered_json::parse(decoder.create_json(memory,metadata))["metadata"]["eventid"],"UUID reused between reports");
            require(info["cmupdated"]==false && info["leaderloaded"]=="inapplicable" && info["transport"]=="rfid" && info["readstatus"]=="complete","Actual scan metadata lost");
            observed.erase("metadata");require(observed==cm_only,"Operational metadata changed CM fields");
            const auto unknown=nlohmann::ordered_json::parse(labelled)["metadata"];
            require(unknown["cmupdated"]=="unknown" && unknown["leaderloaded"]=="unknown","Unknown states lost");
            for(auto state:{squiz::TruthValue::False,squiz::TruthValue::True,squiz::TruthValue::Unknown,squiz::TruthValue::Inapplicable}) {
                metadata.cm_updated=state;metadata.leader_loaded=state;
                const auto values=nlohmann::ordered_json::parse(decoder.create_json(memory,metadata))["metadata"];
                const nlohmann::ordered_json expected=state==squiz::TruthValue::False?nlohmann::ordered_json(false):state==squiz::TruthValue::True?nlohmann::ordered_json(true):nlohmann::ordered_json(state==squiz::TruthValue::Unknown?"unknown":"inapplicable");
                require(values["cmupdated"]==expected && values["leaderloaded"]==expected,"Four-state enum serialization failed");
            }
            metadata.cm_updated=static_cast<squiz::TruthValue>(99);
            bool enum_rejected=false;try{decoder.create_json(memory,metadata);}catch(const std::invalid_argument&){enum_rejected=true;}require(enum_rejected,"Unknown enum value accepted");
            metadata.cm_updated=squiz::TruthValue::False;
            const auto common=decoder.create_json(squiz::CmRead{memory,{}},metadata);
            const auto parsed_report=decoder.parse_json(common);
            auto shared_fields=parsed_report;shared_fields.erase("metadata");
            require(shared_fields==cm_only,"Common creator changed decoded CM fields or mount statistics");
            auto reordered=nlohmann::ordered_json{{"tape",parsed_report["tape"]},{"metadata",parsed_report["metadata"]}};
            reordered["tape"]["futurefield"]="accepted";
            require(decoder.parse_json(reordered.dump())["tape"]["futurefield"]=="accepted","Parser depends on field order or checks every field");
            for(const auto* section:{"metadata","tape"}) {
                auto invalid=parsed_report;invalid.erase(section);bool rejected=false;
                try{decoder.parse_json(invalid.dump());}catch(const std::exception&){rejected=true;}
                require(rejected,"Parser accepted missing structural landmark");
            }
            for(const auto* section:{"usage","source","vendor"}) {
                auto invalid=parsed_report;invalid[section]="bad shape";bool rejected=false;
                try{decoder.parse_json(invalid.dump());}catch(const std::exception&){rejected=true;}
                require(rejected,"Parser accepted a malformed or forbidden section");
            }
            metadata.cm_updated=squiz::TruthValue::True;
            const auto refreshed=decoder.parse_json(decoder.create_json(squiz::CmRead{memory,common},metadata));
            require(refreshed["metadata"]["eventid"]==parsed_report["metadata"]["eventid"] && refreshed["metadata"]["scantimestamp"]==parsed_report["metadata"]["scantimestamp"] && refreshed["metadata"]["cmupdated"]==true,"Common update refresh lost scan identity or verified status");
            squiz::MamAttributes mam{{0x0801,{1,Bytes(32,' ')}},{0x080B,{1,Bytes(16,' ')}},{0x0009,{0,{0,0,0,0}}}};
            std::copy_n("LTFS",4,mam[0x0801].bytes.begin());
            const auto with_mam=decoder.decode(memory,mam);
            require_lowercase_keys(with_mam);
            if(modern)require(with_mam["tape"]["app"]["ltfs"]["applicationname"]=="LTFS","Supplemental MAM interpretation failed");
            auto mismatched=parsed_report;mismatched["metadata"]["scanner"]="Different scanner";
            bool rejected_refresh=false;
            try{decoder.create_json(squiz::CmRead{memory,mismatched.dump()},metadata);}catch(const std::exception&){rejected_refresh=true;}
            require(rejected_refresh,"Creator accepted a refresh for another scanner");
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
        // Synthetic LTO-5 status v3, usage v1 and checked MAM001 barcode.
        auto gen5=fixture(true);gen5.resize(8160);gen5[5]=8;gen5[7]=2;
        place(gen5,128,gen5_table);place(gen5,160,gen5_status);place(gen5,224,gen5_usage);
        place(gen5,320,"020004204D414D3030310806002054455354202020202020202020202020202020202020202020202020202020200FFF0000");
        place(gen5,1372,"D0DD2EE1");
        const auto decoded=squiz::CmDecoder{}.decode(gen5);
        require(decoded.at("tape").at("usagecount")=="35" && decoded.at("usage")[0]["pageversion"]==1 &&
                decoded.at("usage")[0]["stats"]["threadcount"]==35 && decoded.at("barcode").at("value")=="TEST",
                "LTO-5 status, history or MAM001 barcode missing");
        gen5[256]^=1;gen5[335]^=1;
        const auto damaged=squiz::CmDecoder{}.decode(gen5);
        require(!damaged.contains("usage") && !damaged["tape"].contains("usagecount") && !damaged.contains("barcode"),
                "Damaged LTO-5 pages were trusted");
        auto mam_memory=fixture(true);
        place(mam_memory,128,mam_unprotected_table);place(mam_memory,160,ring_status);
        place(mam_memory,352,ring_second_usage);place(mam_memory,512,mam002_page);
        const squiz::CmDecoder mam_decoder;
        const auto decoded_mam=mam_decoder.decode(mam_memory);
        require(!decoded_mam.contains("mam"),"Raw MAM section leaked from physical application page");
        require(decoded_mam["tape"]["app"]["ltfs"]["isltfs"]==true && decoded_mam["tape"]["app"]["ltfs"]["applicationvendor"]=="TESTVEND","Raw MAM002 LTFS marker not decoded");
        require(decoded_mam["tape"]["app"]["ltfs"]["applicationversion"]=="1.2.3" && decoded_mam["tape"]["app"]["ltfs"]["applicationformatversion"]=="2.4.0","LTFS versions missing");
        require(decoded_mam["tape"]["app"]["ltfs"]["usermediumtextlabel"]=="TEST-LABEL" && decoded_mam["tape"]["app"]["ltfs"]["volumeuuid"]=="00000000-0000-0000-0000-000000000001","LTFS ASCII label/UUID missing");
        require(decoded_mam["tape"]["app"]["ltfs"]["volumecoherencyinformation"]["indexgeneration"]=="4" && decoded_mam["tape"]["app"]["ltfs"]["volumecoherencyinformation"]["indexblock"]=="9","VCI not decoded");
        require(decoded_mam["tape"]["app"]["ltfs"]["volumelockstate"]["code"]==0,"Zero LTFS lock state lost");
        require(decoded_mam["tape"]["usagecount"]=="6" && decoded_mam["usage"][0]["stats"]["threadcount"]==6 && decoded_mam["usage"][1]["stats"]["threadcount"]==5,"Ring history/latest status correlation failed");
        for (const auto* page:{mam_unknown_signature,mam_bad_length,mam_no_terminator,mam_duplicate_attribute,mam_non_ltfs}) {
            auto invalid=mam_memory; place(invalid,512,page);
            require(!mam_decoder.decode(invalid).value("tape",nlohmann::ordered_json::object()).value("app",nlohmann::ordered_json::object()).contains("ltfs"),"Invalid/non-LTFS raw MAM page reported LTFS");
        }
        auto invalid_mam=mam_memory;invalid_mam[540]^=1;
        require(!mam_decoder.decode(invalid_mam).value("tape",nlohmann::ordered_json::object()).value("app",nlohmann::ordered_json::object()).contains("ltfs"),"Bad MAM page check bytes accepted");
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
