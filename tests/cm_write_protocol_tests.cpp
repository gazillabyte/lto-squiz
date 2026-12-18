// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/cm_write_protocol_tests.cpp
 * @brief Validate cm write protocol tests with isolated fixtures.
 * @details Simulates PN532 registers, RF selection, EEPROM halves, ACK failures and complete readback. No PC/SC or physical reader is opened, including failure and protected-block scenarios. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
// Synthetic PN532/CM only; this test never opens a physical reader.
#include "../src/cm_protocol.cpp"
#include <iostream>
#include "cm_page_fixtures.h"
#include <map>
namespace {
using squiz::Bytes;
void check(bool v,const char* message){if(!v)throw std::runtime_error(message);}
struct FakeReader {
    std::map<uint16_t,uint8_t> registers;
    Bytes memory=Bytes(16320),half;
    uint8_t polling=0x7F;int write_messages{},stage{},fail_stage{},block{},read_block{};
    bool corrupt{},wrong_bits{};
    FakeReader(){
        for(const auto reg:squiz::registers)registers[reg]=0;
        registers[0x633C]=0x10;registers[0x6304]=3;
        memory[0]=1;memory[1]=2;memory[2]=3;memory[3]=4;memory[4]=4;memory[5]=16;memory[7]=3;memory[32]=7;
    }
    Bytes exchange(const Bytes& request){
        if(request==Bytes{0xFF,0,0x50,0,0})return {0x90,polling};
        if(request.size()==5 && request[2]==0x51){polling=request[3];return {0x90,polling};}
        check(request.size()>=7,"Invalid APDU");const auto command=request[6];Bytes result{0xD5,uint8_t(command+1)};
        if(command==0x06){for(size_t i=7;i<request.size();i+=2)result.push_back(registers.at(uint16_t((request[i]<<8)|request[i+1])));}
        else if(command==0x08){for(size_t i=7;i<request.size();i+=3)registers[uint16_t((request[i]<<8)|request[i+1])]=request[i+2];}
        else if(command==0x32){}
        else if(command==0x42){
            Bytes rf(request.begin()+7,request.end());registers[0x633C]&=0xF8;
            if(stage || rf[0]==0xA0){
                ++write_messages;const auto phase=stage+1;
                if(!stage){check(rf.size()==4,"Invalid WRITE address frame");block=rf[1];stage=1;}
                else if(stage==1){check(rf.size()==18,"Invalid first half");half.assign(rf.begin(),rf.begin()+16);stage=2;}
                else{check(rf.size()==18,"Invalid second half");std::copy(half.begin(),half.end(),memory.begin()+block*32);
                    std::copy_n(rf.begin(),16,memory.begin()+block*32+16);stage=0;}
                registers[0x633C]|=wrong_bits?0:4;result.insert(result.end(),{0,uint8_t(phase==fail_stage?0:0x0A)});
            }else if(rf==Bytes{0x45} || rf==Bytes{0x4A})result.insert(result.end(),{0,0,3});
            else if(rf==Bytes{0x93,0x20})result.insert(result.end(),{0,memory[0],memory[1],memory[2],memory[3],uint8_t(memory[0]^memory[1]^memory[2]^memory[3])});
            else if(rf[0]==0x93){registers[0x633C]|=4;result.insert(result.end(),{0,0x0A});}
            else{
                bool second=rf==Bytes{0x80};
                if(!second){check(rf[0]==0x30 || rf[0]==0x21,"Unexpected RF opcode");read_block=rf[1]+(rf[0]==0x21?(int(rf[2])<<8):0);}
                const auto start=read_block*32+(second?16:0);Bytes data(memory.begin()+start,memory.begin()+start+16);
                if(corrupt && write_messages==3 && read_block==block)data[0]^=1;
                const auto framed=squiz::with_crc(data);result.push_back(0);result.insert(result.end(),framed.begin(),framed.end());
            }
        }else throw std::runtime_error("Unexpected PN532 command");
        result.insert(result.end(),{0x90,0});return result;
    }
};
}
int main(){try{
    FakeReader base;auto after=base.memory;after[256]=0x42;const std::array<uint8_t,4> chip{1,2,3,4};
    for(unsigned generation:{9u,10u}){
        FakeReader reader;reader.memory=cm_fixture::generation_image(generation);
        const auto read=squiz::read_raw_cm([&](const auto& bytes){return reader.exchange(bytes);},chip);
        check(read.status==1 && read.memory==reader.memory && !reader.write_messages,"Incorrect extended RF read");
    }
    for(int failure=0;failure<=3;++failure){
        FakeReader reader;reader.fail_stage=failure;const auto original=reader.registers;
        const auto result=squiz::write_raw_cm([&](const auto& bytes){return reader.exchange(bytes);},chip,base.memory,after,{8});
        check(result.status==(failure?-1:1),"Programming result incorrect");
        check(reader.write_messages==(failure?failure:3),"Failed RF write was retried");
        check(reader.registers==original && reader.polling==0x7F,"Reader registers not restored");
        if(!failure)check(result.memory==after && reader.memory==after,"Complete programming verification failed");
    }
    for(int failure=0;failure<4;++failure){FakeReader reader;
        if(failure==0)reader.memory[9000]=1;
        if(failure==1)reader.memory[0]=5;
        reader.corrupt=failure==2;reader.wrong_bits=failure==3;
        const auto result=squiz::write_raw_cm([&](const auto& bytes){return reader.exchange(bytes);},chip,base.memory,after,{8});
        check(result.status==-1 && reader.write_messages==(failure<2?0:failure==2?3:1),"Stale/changed/corrupt/ACK error not stopped");
    }
    int calls{};const auto invalid=squiz::write_raw_cm([&](const auto&){++calls;return Bytes{};},chip,base.memory,after,{7});
    check(invalid.status==-1 && !calls,"Protected block plan reached the reader");
    std::cout<<"CM programming, ACK failures, identity, readback and restoration passed (simulated RF).\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
