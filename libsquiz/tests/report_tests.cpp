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
        const squiz::CmCapture capture{"Synthetic reader","synthetic-event","2020-01-01T00:00:00Z",{},0};
        const squiz::ReportBuilder builder;
        const auto minimal = builder.from_mam_attributes(attributes,capture);
        require(minimal["creator"]=="LTO Squiz" && minimal["schemaversion"]=="1.0","Envelope changed");
        require(minimal["tape"]["manufacturer"]=="TEST" && minimal["tape"]["usagecount"]=="5","MAM fields lost");
        require(minimal.contains("ltfs") && !minimal.contains("source") && !minimal.contains("barcode"),"Optional fields changed");
        require(!minimal["tape"]["cm"].contains("chipid"),"SCSI report invented RF chip identity");
        require(Json::parse(squiz::CmDecoder{}.create_mam_json(attributes,capture))==minimal,"Compatibility API diverged");
        squiz::ReportSource source;
        source.device="synthetic-device";
        source.drive={"TEST","MODEL",{},"DRIVE-SYNTH"};
        source.library=squiz::LibrarySource{"synthetic-changer",10,256,11,"SYNTH01"};
        const auto report=builder.from_mam_response(response(attributes),capture,source);
        require(report["source"]["returnelement"]==11 && report["source"]["drive"]["serial"]=="DRIVE-SYNTH","Provenance lost");
        require(!report["source"]["drive"].contains("revision"),"Empty field emitted");
        require(report["barcode"]["value"]=="SYNTH01","Changer label fallback lost");
        attributes[0x0806]=text("MAM",32);
        require(builder.from_mam_attributes(attributes,capture,source)["barcode"]["value"]=="MAM","MAM label overwritten");
        source.library->return_element=10;
        require(!builder.from_mam_attributes(attributes,capture,source)["source"].contains("returnelement"),"Redundant return slot emitted");
        attributes[0x0405].bytes={0x46};
        require(!builder.from_mam_attributes(attributes,capture).contains("ltfs"),"LTFS emitted for LTO-4");
        rejects([&]{builder.from_mam_attributes({},capture);});
        auto invalid=capture;invalid.reader_name.clear();
        rejects([&]{builder.from_mam_attributes(attributes,invalid);});
        auto malformed=response(attributes);malformed.pop_back();
        rejects([&]{builder.from_mam_response(malformed,capture);});
        malformed=response(attributes);malformed.insert(malformed.end(),{4,5,0,0,1,0x46});
        const auto length=malformed.size()-4;
        for(size_t i=0;i<4;++i)malformed[i]=uint8_t(length>>(24-8*i));
        rejects([&]{builder.from_mam_response(malformed,capture);});
        std::cout << "libsquiz report API tests passed (synthetic data only).\n";
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
