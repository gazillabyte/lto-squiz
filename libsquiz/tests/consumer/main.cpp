// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/tests/consumer/main.cpp
 * @brief Validate main with isolated fixtures.
 * @details Links an independent consumer against the installed libsquiz SDK to verify exported include paths, transitive JSON dependency and report construction without source-tree headers. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <squiz/squiz.hpp>
#include <exception>
int main() {
    const squiz::MamAttributes attributes{{0x0400,{1,{'T','E','S','T',' ',' ',' ',' '}}}};
    try {
        std::vector<uint8_t> raw(4096);raw[0]=1;raw[1]=2;raw[2]=3;raw[3]=4;raw[4]=4;raw[5]=4;raw[7]=1;
        const auto pure=squiz::CmDecoder{}.create_json(raw);
        const auto fields=nlohmann::ordered_json::parse(pure);
        if(fields.at("tape").at("cm").at("chipid")!="01020304" || fields.contains("scantimestamp") || pure!=squiz::CmDecoder{}.create_json(raw))return 1;
        const auto identified=nlohmann::ordered_json::parse(squiz::CmDecoder{}.create_json(raw,"Kmoon ACR122","1.0"));
        if(identified.begin().key()!="metadata" || identified.at("metadata").at("scanner")!="Kmoon ACR122" || identified.at("metadata").at("schemaversion")!="1.0")return 1;
        squiz::ReportMetadata metadata;metadata.scanner="Synthetic RFID";metadata.schema_version="1.0";
        metadata.cm_updated=squiz::TruthValue::True;metadata.leader_loaded=squiz::TruthValue::Inapplicable;
        const auto generated=nlohmann::ordered_json::parse(squiz::CmDecoder{}.create_json(raw,metadata));
        if(generated["metadata"]["cmupdated"]!=true || generated["metadata"]["leaderloaded"]!="inapplicable" ||
            !generated["metadata"]["scantimestamp"].is_number_integer() || generated["metadata"]["eventid"].get<std::string>().size()!=36)return 1;
        const auto report = squiz::CmDecoder{}.parse_json(squiz::CmDecoder{}.create_json(
            squiz::CmRead{raw,{}},metadata));
        return report.at("tape").at("cm").at("chipid")=="01020304" &&
            squiz::CmDecoder{}.decode_mam_attributes(attributes)["tape"]["manufacturer"]=="TEST" &&
            report.at("metadata").at("creator")=="LTO Squiz" ? 0 : 1;
    } catch(const std::exception&) { return 1; }
}
