// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/veritape_protocol_tests.cpp
 * @brief Validate veritape protocol tests with isolated fixtures.
 * @details Validates serial frame encoding, CRC-A, block addressing and geometry using constructed responses rather than live COM ports or cartridge captures. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "veritape_protocol.h"
#include <algorithm>
#include <iostream>
#include "cm_page_fixtures.h"
#include <stdexcept>
using squiz::Bytes;
void require(bool condition,const char* message) {if(!condition)throw std::runtime_error(message);}
Bytes hex(const char* text) {Bytes bytes;for(size_t i=0;text[i];i+=2)bytes.push_back(static_cast<uint8_t>(std::stoul(std::string(text+i,2),nullptr,16)));return bytes;}
// Entirely synthetic identities and memory; never embed hardware captures.
const std::array<uint8_t,4> chip{1,2,3,4};
struct Fake {
    Bytes image;
    std::vector<uint8_t> ops;bool extended{},missing{},changed{},bad_crc{},bad_block{},fail_mid{},swap_end{};unsigned block_zero{};
    Bytes operator()(const Bytes& packet) {
        require(packet.size()>=3,"Request missing CRC");const auto op=packet[0];ops.push_back(op);
        if (op==0x81) {auto bytes=squiz::veritape_frame({0x81,1,2,3,4});if(missing)return squiz::veritape_frame({0x81,255,255,255,255});if(changed)return squiz::veritape_frame({0x81,5,6,7,8});if(bad_crc)bytes.back()^=1;return bytes;}
        if(op==0x92)return hex("9265E6");if(op==0x90)return hex("9077C5");
        require(op==0x82 || op==0x83,"A non-read-only command was generated");
        const uint16_t index=static_cast<uint16_t>(packet[1]|(op==0x83?packet[2]<<8:0));extended=extended||op==0x83;
        if(fail_mid && index==2)throw std::runtime_error("Synthetic serial disconnect");
        Bytes response{op,static_cast<uint8_t>(index)};if(op==0x83)response.push_back(static_cast<uint8_t>(index>>8));
        auto data=Bytes(32,static_cast<uint8_t>(index));
        if(index==0) {std::copy(chip.begin(),chip.end(),data.begin());data[4]=1^2^3^4;data[5]=16;data[6]=0;data[7]=3;}
        if(!image.empty()){
            require(index*32u+32<=image.size(),"VeriTape requested excess blocks");
            std::copy_n(image.begin()+index*32,32,data.begin());
        }
        if(index==0){++block_zero;if(swap_end && block_zero>1)data[10]^=1;}
        if(bad_block)response[1]^=1;
        response.insert(response.end(),data.begin(),data.end());return squiz::veritape_frame(response);
    }
};
int main() {
 try {
    require(squiz::veritape_frame({0x81})==hex("817FC4"),"CRC-A command does not match observed VeriTape packet");
    for(unsigned generation:{9u,10u}){
        Fake extended;extended.image=cm_fixture::generation_image(generation);
        const auto result=squiz::read_veritape([&](const auto& p){return extended(p);},chip,true);
        require(result.status==1 && result.memory==extended.image,"Incorrect extended VeriTape read");
    }
    Fake reader;auto probe=squiz::probe_veritape([&](const auto& packet){return reader(packet);});
    require(probe.status==1 && probe.type==3 && probe.serial==chip,"VeriTape identity/header probe failed");
    require(reader.ops==std::vector<uint8_t>({0x81,0x92,0x82,0x90}),"Probe did not explicitly close read session");
    reader={};auto read=squiz::read_veritape([&](const auto& packet){return reader(packet);},chip);
    require(read.status==1 && read.memory.size()==16320 && reader.extended && reader.block_zero==2 && reader.ops.back()==0x90,"Full/extended read or end identity verification failed");
    require(std::equal(chip.begin(),chip.end(),read.memory.begin()) && read.memory[32]==1,"Raw CM data was altered");
    reader={};reader.missing=true;require(squiz::probe_veritape([&](const auto& p){return reader(p);}).status==0 && reader.ops.size()==1,"Absent chip should not open a session");
    reader={};reader.changed=true;require(squiz::read_veritape([&](const auto& p){return reader(p);},chip).status==0 && reader.ops.size()==1,"Replacement chip was read");
    reader={};reader.bad_crc=true;require(squiz::probe_veritape([&](const auto& p){return reader(p);}).status==-1,"Bad response CRC accepted");
    reader={};reader.bad_block=true;require(squiz::probe_veritape([&](const auto& p){return reader(p);}).status==-1 && reader.ops.back()==0x90,"Wrong block accepted or session leaked");
    reader={};reader.fail_mid=true;read=squiz::read_veritape([&](const auto& p){return reader(p);},chip);require(read.status==-1 && read.memory.empty() && reader.ops.back()==0x90,"Partial failed read exposed data/session");
    reader={};reader.swap_end=true;read=squiz::read_veritape([&](const auto& p){return reader(p);},chip);require(read.status==0 && read.memory.empty() && reader.ops.back()==0x90,"End-of-read identity change accepted");
    require(squiz::probe_veritape([](const auto&){return Bytes{0x81};}).status==-1,"Truncated response accepted");
    require(squiz::probe_veritape([](const auto&){return squiz::veritape_frame({0xEE,0x81,1,0x0F});}).status==-1,"Reader error accepted as identity");
    Bytes error_body{0xEE,0x82,31,9};error_body.resize(34,0);
    const auto error=squiz::veritape_frame(error_body);
    require(squiz::veritape_response_size(error)==error.size(),"Synthetic error frame size is incorrect");
    const auto failure=squiz::probe_veritape([&](const auto&){return error;});
    require(failure.status==-1 && failure.details.find(L"code 0x9")!=std::wstring::npos,"Synthetic error frame CRC/diagnostic failed");
    reader={};read=squiz::read_veritape([&](const auto& p){return reader(p);},chip,false);
    require(read.status==-1 && read.memory.empty() && reader.ops==std::vector<uint8_t>({0x81,0x92,0x82,0x90}),"Old firmware attempted unsupported extended memory or leaked session");
    std::cout<<"VeriTape framing, identity, extended reads, CRC and cleanup passed.\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
