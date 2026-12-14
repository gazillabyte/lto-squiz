// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/cm_update_scsi_tests.cpp
 * @brief Validate cm update scsi tests with isolated fixtures.
 * @details Simulates fresh MAM reads and a dedicated Squiz write, preserving LTFS/user-label bytes and rejecting failed commands, read-only data and mismatching verification without retries. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cm_update_scsi.h"
#include <iostream>
#include <stdexcept>
using namespace squiz;
using namespace squiz::scsi;
namespace {
void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
template<class F>void rejects(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}check(failed,"Unsafe SCSI update accepted");}
class FakeDrive:public Device {
public:
    MamAttributes attributes{{0x0400,{1,{'T','E','S','T',' ',' ',' ',' '}}},{0x0401,{1,Bytes(32,'X')}},
        {0x0803,{2,Bytes(160,'L')}}};
    int reads{},writes{};bool failure{},corrupt{};
    Reply execute(const Bytes& cdb,size_t,unsigned) override {
        check(cdb.at(0)==0x8C,"Unexpected SCSI command");++reads;Bytes response(4);
        for(const auto& [id,a]:attributes){
            response.insert(response.end(),{uint8_t(id>>8),uint8_t(id),uint8_t(a.format|(a.read_only?0x80:0)),uint8_t(a.bytes.size()>>8),uint8_t(a.bytes.size())});
            response.insert(response.end(),a.bytes.begin(),a.bytes.end());
        }
        const auto size=response.size()-4;for(size_t i=0;i<4;++i)response[i]=uint8_t(size>>(24-8*i));
        return {response,{},0};
    }
    Reply write_squiz(const Bytes& bytes,unsigned,bool requested) override {
        check(requested,"Consent missing at transport");++writes;
        if(failure)return {{},{0x72,5,0x26,0},2};
        attributes[squiz_attribute_id]={0,bytes};if(corrupt)attributes[squiz_attribute_id].bytes[20]^=1;
        return {};
    }
};
}
int main(){try{
    FakeDrive drive;ApplicationUpdate update;update.last_scan=application_uuid("00112233-4455-4677-8899-aabbccddeeff");update.last_scan_timestamp=1;
    rejects([&]{update_application(drive,drive.attributes,update,60);});check(!drive.reads && !drive.writes,"Default-off path touched SCSI");
    update.requested=true;const auto original=drive.attributes;
    auto result=update_application(drive,original,update,60);
    check(drive.writes==1 && drive.reads==2 && result.at(0x0803).bytes==original.at(0x0803).bytes,"Unrelated MAM or write count changed");
    drive.failure=true;rejects([&]{update_application(drive,result,update,60);});check(drive.writes==2,"Failed command retried");
    drive.failure=false;drive.corrupt=true;rejects([&]{update_application(drive,result,update,60);});check(drive.writes==3,"Corrupt readback retried");
    auto readonly=drive.attributes;readonly[squiz_attribute_id].read_only=true;
    rejects([&]{update_application(drive,readonly,update,60);});check(drive.writes==3,"Read-only data written");
    drive.attributes=readonly;
    const auto decoded=CmDecoder{}.parse_mam_attributes(drive.execute({0x8C},8192,60).data);
    check(decoded.at(squiz_attribute_id).read_only,"SCSI descriptor read-only protection was discarded");
    std::cout<<"SCSI Squiz update adapter passed (synthetic drive only).\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
