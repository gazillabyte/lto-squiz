// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/tests/report_tests.cpp
 * @brief Validate report tests with isolated fixtures.
 * @details Exercises the public report builder with synthetic MAM attributes, provenance, empty-field omission, LTFS generation rules and malformed/duplicate response rejection. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <squiz/squiz.hpp>
#include <iostream>
#include <stdexcept>

namespace {
using Json = nlohmann::ordered_json;
using Bytes = std::vector<uint8_t>;
squiz::MamAttribute text(const std::string& value, size_t width) {
    Bytes bytes(value.begin(),value.end());
    bytes.resize(width,' ');
    return {1,std::move(bytes)};
}
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
template<class F> void rejects(F operation) {
    bool rejected = false;
    try { operation(); } catch (const std::exception&) { rejected = true; }
    require(rejected,"Invalid input was accepted");
}
Bytes response(const squiz::MamAttributes& attributes) {
    Bytes bytes(4);
    for (const auto& [id,attribute] : attributes) {
        bytes.insert(bytes.end(),{uint8_t(id>>8),uint8_t(id),attribute.format,
            uint8_t(attribute.bytes.size()>>8),uint8_t(attribute.bytes.size())});
        bytes.insert(bytes.end(),attribute.bytes.begin(),attribute.bytes.end());
    }
    const auto length = bytes.size()-4;
    for (size_t i=0;i<4;++i) bytes[i]=uint8_t(length>>(24-8*i));
    return bytes;
}
}
int main() {
    try {
        squiz::MamAttributes attributes = {
            {0x0400,text("TEST",8)}, {0x0401,text("SYNTH",32)},
            {0x0405,{0,{0x5A}}}, {0x0003,{0,{0,0,0,0,0,0,0,5}}},
            {0x0801,text("LTFS",32)}};
        squiz::ReportMetadata metadata;metadata.scanner="Synthetic reader";metadata.schema_version="1.0";
        const squiz::CmDecoder decoder;
        Bytes raw(4096);raw[0]=1;raw[1]=2;raw[2]=3;raw[3]=4;raw[4]=4;raw[5]=4;raw[7]=1;
        const auto report=decoder.parse_json(decoder.create_json(squiz::CmRead{raw,{}},metadata));
        require(report["metadata"]["scantimestamp"].is_number_integer(),"Creation timestamp must be epoch seconds");
        require(report["metadata"]["creator"]=="LTO Squiz","Envelope changed");
        auto invalid=report;
        invalid["tape"].erase("cm");invalid["tape"]["serial"]="01020304";
        rejects([&]{decoder.parse_json(invalid.dump());});
        invalid["tape"]["cm"]=Json::object();
        rejects([&]{decoder.parse_json(invalid.dump());});
        for(const auto& value:Json::array({nullptr,1234,"","0000","ABCD12345","ABCDEF0Z","abcdef01"})){
            invalid["tape"]["cm"]["chipid"]=value;
            rejects([&]{decoder.parse_json(invalid.dump());});
        }
        const auto create=[&](const squiz::MamAttributes& data){return decoder.decode_mam_attributes(data);};
        const auto minimal=create(attributes);
        require(minimal["tape"]["manufacturer"]=="TEST" && minimal["tape"]["usagecount"]=="5","MAM fields lost");
        require(!minimal.contains("source") && !minimal.contains("vendor") && !minimal.contains("barcode"),"External enrichment leaked");
        require(!minimal["tape"].value("cm",Json::object()).contains("chipid"),"SCSI report invented RF identity");
        attributes[0x0806]=text("MAM",32);
        require(create(attributes)["barcode"]["value"]=="MAM","CM barcode lost");
        attributes[0x0405].bytes={0x46};
        require(!create(attributes)["tape"].value("app",Json::object()).contains("ltfs"),"LTFS emitted for LTO-4");
        rejects([&]{decoder.parse_json(minimal.dump());});
        auto malformed=response(attributes);malformed.pop_back();
        rejects([&]{decoder.parse_mam_attributes(malformed);});
        malformed=response(attributes);malformed.insert(malformed.end(),{4,5,0,0,1,0x46});
        const auto length=malformed.size()-4;
        for(size_t i=0;i<4;++i)malformed[i]=uint8_t(length>>(24-8*i));
        rejects([&]{decoder.parse_mam_attributes(malformed);});
        std::cout << "libsquiz report API tests passed (synthetic data only).\n";
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
