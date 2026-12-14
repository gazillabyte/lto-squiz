// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/veritape_protocol.cpp
 * @brief Encode and validate the VeriTape serial reader protocol.
 * @details Checks frame structure, echoed block identity, CRC-A and bounded chip geometry for identification and complete raw reads. Extended addressing is modeled explicitly instead of truncating block numbers. This protocol layer does not interpret MAM/application data or issue cartridge programming commands.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "veritape_protocol.h"
#include <boost/crc.hpp>
#include <algorithm>
#include <stdexcept>
#include <sstream>
#include <iomanip>
namespace squiz {
namespace {
uint16_t crc(const Bytes& bytes) {
    boost::crc_optimal<16,0x1021,0xC6C6,0,true,true> value;
    value.process_bytes(bytes.data(),bytes.size()); return value.checksum();
}
Bytes command(const VeritapeExchange& exchange,Bytes payload) {
    const auto response=exchange(veritape_frame(payload));
    if (response.size()<3 || response.size()!=veritape_response_size(response)) throw std::runtime_error("Incomplete VeriTape response");
    Bytes body(response.begin(),response.end()-2); const auto check=crc(body);
    if (response[response.size()-2]!=static_cast<uint8_t>(check) || response.back()!=static_cast<uint8_t>(check>>8)) throw std::runtime_error("VeriTape response CRC mismatch");
    if (response[0]==0xEE) {
        std::ostringstream error; error<<"VeriTape error response for command 0x"<<std::hex<<unsigned(payload[0]);
        if (response.size()>5) error<<"; code 0x"<<unsigned(response[3]);
        throw std::runtime_error(error.str());
    }
    if (response[0]!=payload[0]) throw std::runtime_error("Unexpected VeriTape response opcode");
    return body;
}
std::array<uint8_t,4> identity(const VeritapeExchange& exchange) {
    const auto response=command(exchange,{0x81});
    return {response[1],response[2],response[3],response[4]};
}
bool absent(const std::array<uint8_t,4>& chip) { return std::all_of(chip.begin(),chip.end(),[](auto byte) { return byte==0xFF; }); }
struct Session {
    const VeritapeExchange& exchange; bool active=true;
    explicit Session(const VeritapeExchange& api):exchange(api) { try { command(exchange,{0x92}); } catch (...) { try {command(exchange,{0x90});}catch(...){} active=false;throw; } }
    void close() { command(exchange,{0x90}); active=false; }
    ~Session() { if (active) try { command(exchange,{0x90}); } catch (...) {} }
};
Bytes block(const VeritapeExchange& exchange,uint16_t index) {
    const auto request=index<256?Bytes{0x82,static_cast<uint8_t>(index)}:Bytes{0x83,static_cast<uint8_t>(index),static_cast<uint8_t>(index>>8)};
    const auto response=command(exchange,request);
    const size_t header=index<256?2:3;
    if (response[1]!=static_cast<uint8_t>(index) || (header==3 && response[2]!=static_cast<uint8_t>(index>>8))) throw std::runtime_error("VeriTape returned the wrong CM block");
    return Bytes(response.begin()+header,response.end());
}
std::pair<uint16_t,size_t> geometry(const Bytes& header,const std::array<uint8_t,4>& expected) {
    if (header.size()!=32 || !std::equal(expected.begin(),expected.end(),header.begin())) throw std::runtime_error("VeriTape CM header identity changed");
    if ((header[0]^header[1]^header[2]^header[3])!=header[4]) throw std::runtime_error("Invalid CM chip ID check byte");
    const uint16_t type=static_cast<uint16_t>((header[6]<<8)|header[7]);
    const size_t nominal=size_t(header[5])*1024;
    if (type<1 || type>3 || (nominal!=4096 && nominal!=8192 && nominal!=16384 && nominal!=32768)) throw std::runtime_error("Unsupported VeriTape CM type/capacity");
    return {type,nominal==4096?nominal:nominal/8192*8160};
}
std::wstring message(const std::exception& error) { const std::string text=error.what();return std::wstring(text.begin(),text.end()); }
}
Bytes veritape_frame(Bytes payload) { const auto value=crc(payload); payload.push_back(static_cast<uint8_t>(value));payload.push_back(static_cast<uint8_t>(value>>8));return payload; }
size_t veritape_response_size(const Bytes& prefix) {
    if (prefix.empty()) return 1;
    switch(prefix[0]) {
    case 0x81:return 7;
    case 0x82:return 36;
    case 0x83:return 37;
    case 0x90:case 0x92:return 3;
    case 0xEE:
        if (prefix.size()<3) return 3;
        if (prefix[2]<1) throw std::runtime_error("Invalid VeriTape error length");
        return size_t(5)+prefix[2];
    default:throw std::runtime_error("Unknown VeriTape response opcode");
    }
}
CmProbeResult probe_veritape(const VeritapeExchange& exchange) {
    try {
        const auto chip=identity(exchange); if (absent(chip)) return {0,L"No CM chip detected on VeriTape."};
        Session session(exchange); const auto header=block(exchange,0);const auto [type,size]=geometry(header,chip);(void)size;session.close();
        return {1,L"CM chip detected on VeriTape.",type,chip};
    } catch (const std::exception& error) { return {-1,message(error)}; }
}
RawCmResult read_veritape(const VeritapeExchange& exchange,const std::array<uint8_t,4>& expected,bool extended_supported) {
    try {
        const auto chip=identity(exchange);if (absent(chip) || chip!=expected) return {0,L"CM chip absent or changed on VeriTape.",{}};
        Session session(exchange);auto memory=block(exchange,0);const auto first=memory;const auto [type,size]=geometry(memory,expected);(void)type;
        if (size>8160 && !extended_supported) throw std::runtime_error("This VeriTape firmware cannot read the complete CM. LTO-6 requires CMR 7.7.0 or later; contact VeriTape about a hardware upgrade. No JSON was produced.");
        for (uint16_t index=1;memory.size()<size;++index) { const auto part=block(exchange,index);memory.insert(memory.end(),part.begin(),part.end()); }
        if (block(exchange,0)!=first) return {0,L"CM chip changed during the VeriTape read.",{}};
        session.close();return {1,L"Raw VeriTape CM read complete; "+std::to_wstring(memory.size())+L" bytes.",std::move(memory)};
    } catch (const std::exception& error) { return {-1,message(error),{}}; }
}
}
