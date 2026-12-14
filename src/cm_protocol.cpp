// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cm_protocol.cpp
 * @brief Exchange LTO-CM frames through a PN532-compatible reader.
 * @details Identification and reads remain non-programming operations. The separate raw writer accepts a bounded type-3 before/after/block plan, compares the complete baseline and selected chip, checks RF ACKs and block/full readback, and never retries uncertain programming. Reader polling, RF registers and programming timing are restored before returning.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cm_protocol.h"
#include <array>
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <boost/crc.hpp>

namespace squiz {
namespace {
std::wstring hex(const Bytes& data) {
    std::wostringstream out;
    out << std::hex << std::uppercase << std::setfill(L'0');
    for (const auto byte : data) out << std::setw(2) << static_cast<unsigned>(byte) << L' ';
    auto value = out.str();
    if (!value.empty()) value.pop_back();
    return value;
}
class ProtocolError : public std::exception {
public:
    std::wstring detail;
    explicit ProtocolError(std::wstring value) : detail(std::move(value)) {}
};
class Pn532 {
    const Acr122Exchange& exchange_;
public:
    explicit Pn532(const Acr122Exchange& exchange) : exchange_(exchange) {}
    Bytes apdu(const Bytes& input) const { return exchange_(input); }
    Bytes command(const Bytes& payload) const {
        Bytes request{0xFF, 0, 0, 0, static_cast<uint8_t>(payload.size() + 1), 0xD4};
        request.insert(request.end(), payload.begin(), payload.end());
        auto response = apdu(request);
        if (response.size() == 2 && response[0] == 0x61)
            response = apdu({0xFF, 0xC0, 0, 0, response[1]});
        if (response.size() < 4 || response[response.size()-2] != 0x90 || response.back() != 0)
            throw ProtocolError(L"ACR122 direct command failed; response: " + hex(response));
        response.resize(response.size()-2);
        if (response[0] != 0xD5 || response[1] != static_cast<uint8_t>(payload[0] + 1))
            throw ProtocolError(L"Unexpected PN532 response: " + hex(response));
        return Bytes(response.begin()+2, response.end());
    }
    uint8_t polling() const {
        const auto response = apdu({0xFF, 0, 0x50, 0, 0});
        if (response.size() != 2 || response[0] != 0x90)
            throw ProtocolError(L"Cannot read ACR122 polling configuration: " + hex(response));
        return response[1];
    }
    void polling(uint8_t value) const {
        const auto response = apdu({0xFF, 0, 0x51, value, 0});
        if (response != Bytes({0x90, value}))
            throw ProtocolError(L"Cannot set/restore ACR122 polling configuration: " + hex(response));
    }
    Bytes read(const std::vector<uint16_t>& addresses) const {
        Bytes payload{0x06};
        for (auto address : addresses) { payload.push_back(static_cast<uint8_t>(address >> 8)); payload.push_back(static_cast<uint8_t>(address)); }
        auto values = command(payload);
        if (values.size() != addresses.size()) throw ProtocolError(L"Incomplete PN532 register response: " + hex(values));
        return values;
    }
    void write(const std::vector<uint16_t>& addresses, const Bytes& values) const {
        Bytes payload{0x08};
        for (size_t i = 0; i < addresses.size(); ++i) {
            payload.push_back(static_cast<uint8_t>(addresses[i] >> 8));
            payload.push_back(static_cast<uint8_t>(addresses[i]));
            payload.push_back(values.at(i));
        }
        if (!command(payload).empty()) throw ProtocolError(L"Unexpected PN532 register write response.");
    }
};
// TxMode, RxMode, TxControl, TxAuto, ManualRCV, Control, BitFraming.
const std::vector<uint16_t> registers{0x6302, 0x6303, 0x6304, 0x6305, 0x630D, 0x633C, 0x633D,
    0x6316, 0x6317, 0x6318, 0x6319, 0x6309, 0x6308, 0x6313, 0x6314, 0x630C, 0x6315};
class ReaderState {
    const Pn532& pn_;
    uint8_t polling_{};
    Bytes saved_;
    bool active_{};
public:
    explicit ReaderState(const Pn532& pn) : pn_(pn) {}
    ~ReaderState() { restore(); }
    void prepare() {
        polling_ = pn_.polling();
        active_ = true;
        if (polling_ & 0x80) pn_.polling(polling_ & 0x7F);
        saved_ = pn_.read(registers);
        auto configured = saved_;
        configured[0] = 0; // 106 kbit/s Type A, no automatic CRC on these identification frames.
        configured[1] = 0;
        configured[2] &= 0xFC; // Field off for at least 10 ms puts a CM into INIT.
        configured[3] |= 0x40; // Force 100% ASK while preserving the reader's RF startup settings.
        configured[4] &= 0xEF; // Hardware handles odd parity.
        configured[5] |= 0x10; // Reader/initiator mode.
        configured[6] = 7; // Seven transmitted bits for REQUEST STANDARD.
        // The ACR122's automatic poll can leave the analog receiver in FeliCa
        // mode. Apply NXP's documented 106-kbit/s Type A values (UM0701-02,
        // table 19), and restore the original analog registers after the probe.
        const Bytes analog{0x59,0xF4,0x3F,0x11,0x4D,0x85,0x6F,0x26,0x62,0x87};
        std::copy(analog.begin(), analog.end(), configured.begin()+7);
        pn_.write(registers, configured);
        std::this_thread::sleep_for(std::chrono::milliseconds(12));
        pn_.write({0x6304}, {static_cast<uint8_t>(saved_[2] | 3)});
        std::this_thread::sleep_for(std::chrono::milliseconds(12));
    }
    bool restore() noexcept {
        if (!active_) return true;
        bool okay = true;
        if (!saved_.empty()) { try { pn_.write(registers, saved_); } catch (...) { okay = false; } }
        if (polling_ & 0x80) { try { pn_.polling(polling_); } catch (...) { okay = false; } }
        active_ = false;
        return okay;
    }
};
CmProbeResult identify(const Pn532& pn) {
    auto response = pn.command({0x42, 0x45}); // ECMA-319 REQUEST STANDARD, seven bits.
    if (response == Bytes{1}) response = pn.command({0x42, 0x4A}); // REQUEST ALL also wakes a halted CM.
    if (response == Bytes{1}) return {0, L"No CM chip detected (both LTO-CM requests timed out). Registers: " + hex(pn.read(registers))};
    if (response.empty() || response[0] != 0)
        throw ProtocolError(L"LTO-CM request failed; PN532 status/data: " + hex(response));
    if (response.size() != 3) throw ProtocolError(L"Invalid LTO-CM type response: " + hex(response));
    if ((pn.read({0x633C})[0] & 7) != 0) throw ProtocolError(L"Incomplete final byte in LTO-CM type response.");
    const auto type = static_cast<uint16_t>((response[1] << 8) | response[2]);
    if (type < 1 || type > 3) return {0, L"RF response is not a supported LTO-CM type: " + hex({response[1], response[2]})};
    pn.write({0x633D}, {0}); // Subsequent serial-number request uses complete bytes.
    const auto serial = pn.command({0x42, 0x93, 0x20});
    if (serial.size() != 6 || serial[0] != 0)
        throw ProtocolError(L"Cannot confirm LTO-CM serial number; PN532 status/data: " + hex(serial));
    if ((pn.read({0x633C})[0] & 7) != 0) throw ProtocolError(L"Incomplete final byte in LTO-CM serial-number response.");
    if ((serial[1] ^ serial[2] ^ serial[3] ^ serial[4]) != serial[5])
        throw ProtocolError(L"LTO-CM serial-number check byte is invalid: " + hex(serial));
    return {1, L"CM chip detected; type " + hex({response[1], response[2]}) + L"; serial " + hex(Bytes(serial.begin()+1, serial.begin()+5)) + L".",
        type, {serial[1], serial[2], serial[3], serial[4]}};
}
uint16_t crc_a(const Bytes& bytes) {
    // ISO/IEC 14443-A CRC, catalogued CRC-16/ISO-IEC-14443-3-A.
    boost::crc_optimal<16, 0x1021, 0xC6C6, 0, true, true> crc;
    crc.process_bytes(bytes.data(), bytes.size());
    return crc.checksum();
}
Bytes with_crc(Bytes command) {
    const auto crc = crc_a(command);
    command.push_back(static_cast<uint8_t>(crc));
    command.push_back(static_cast<uint8_t>(crc >> 8));
    return command;
}
Bytes radio(const Pn532& pn, const Bytes& command) {
    Bytes frame{0x42};
    frame.insert(frame.end(), command.begin(), command.end());
    const auto response = pn.command(frame);
    if (response.empty() || response[0] != 0) throw ProtocolError(L"Raw CM RF exchange failed: " + hex(response));
    return Bytes(response.begin()+1, response.end());
}
Bytes read_half(const Pn532& pn, const Bytes& command) {
    const auto response = radio(pn, command);
    if (response.size() != 18 || (pn.read({0x633C})[0]&7) != 0)
        throw ProtocolError(L"Incomplete CM memory response: " + hex(response));
    Bytes data(response.begin(), response.begin()+16);
    const auto crc = crc_a(data);
    if (response[16] != static_cast<uint8_t>(crc) || response[17] != static_cast<uint8_t>(crc >> 8))
        throw ProtocolError(L"CM memory RF CRC is invalid.");
    return data;
}
Bytes read_block(const Pn532& pn, uint16_t block) {
    Bytes command = block < 255 ? Bytes{0x30, static_cast<uint8_t>(block)}
        : Bytes{0x21, static_cast<uint8_t>(block), static_cast<uint8_t>(block >> 8)};
    Bytes first;
    try { first = read_half(pn, with_crc(command)); }
    catch (const ProtocolError&) {
        if (block != 255) throw;
        first = read_half(pn, with_crc({0x30, 0xFF}));
    }
    const auto second = read_half(pn, {0x80});
    first.insert(first.end(), second.begin(), second.end());
    return first;
}
}
void begin_cm_session(const Acr122Exchange& exchange,Bytes& saved) {
    Pn532 pn(exchange);
    const auto polling=pn.polling();
    saved={polling};
    if (polling & 0x80) {
        pn.polling(polling & 0x7F);
        // Allow one previously active firmware poll interval to finish before
        // raw-register access (ACS bit 5 selects 250 ms or 500 ms).
        std::this_thread::sleep_for(std::chrono::milliseconds((polling & 0x20) ? 270 : 520));
    }
}
void end_cm_session(const Acr122Exchange& exchange,const Bytes& saved) {
    if (saved.size()!=1) throw std::runtime_error("Missing saved reader polling configuration");
    Pn532(exchange).polling(saved[0]);
}
CmProbeResult probe_cm(const Acr122Exchange& exchange) {
    Pn532 pn(exchange);
    ReaderState state(pn);
    CmProbeResult result{-1, L"CM detection failed."};
    try { state.prepare(); result = identify(pn); }
    catch (const ProtocolError& error) { result = {-1, error.detail}; }
    catch (const std::exception& error) {
        const std::string text = error.what();
        result = {-1, L"Reader transport error: " + std::wstring(text.begin(), text.end())};
    }
    catch (...) { result = {-1, L"Unexpected CM detection error."}; }
    if (!state.restore()) { result.status = -1; result.details += L" Failed to restore reader configuration."; }
    return result;
}
RawCmResult read_raw_cm(const Acr122Exchange& exchange, const std::array<uint8_t,4>& expected) {
    Pn532 pn(exchange);
    ReaderState state(pn);
    RawCmResult result{-1, L"Raw CM read failed.", {}};
    try {
        state.prepare();
        const auto identity = identify(pn);
        if (identity.status != 1) result = {identity.status, identity.details, {}};
        else if (identity.serial != expected) result = {0, L"CM chip changed before the memory read; no data returned.", {}};
        else {
            Bytes select{0x93,0x70};
            select.insert(select.end(), expected.begin(), expected.end());
            select.push_back(expected[0]^expected[1]^expected[2]^expected[3]);
            const auto ack = radio(pn, with_crc(select));
            if (ack != Bytes{0x0A} || (pn.read({0x633C})[0]&7) != 4)
                throw ProtocolError(L"CM select did not return the expected ACK.");
            auto memory = read_block(pn, 0);
            if (!std::equal(expected.begin(), expected.end(), memory.begin())) throw ProtocolError(L"CM block zero has a different chip ID.");
            // The transport reads exactly the capacity declared by the chip.
            // Content/page/MAM interpretation is performed only by the EXE.
            const auto nominal = static_cast<size_t>(memory[5]) * 1024;
            if (nominal != 4096 && nominal != 8192 && nominal != 16384 && nominal != 32768)
                throw ProtocolError(L"CM declares an unsupported memory capacity.");
            // Transport geometry: later CM devices expose 255 usable blocks
            // per nominal 8 KiB (IBM LTO-CM capacities: 8160/16320/32640).
            const auto size = nominal == 4096 ? nominal : nominal/8192*8160;
            memory.reserve(size);
            for (uint16_t block = 1; memory.size() < size; ++block) {
                Bytes data;
                try { data = read_block(pn, block); }
                catch (const ProtocolError& error) { throw ProtocolError(L"CM block " + std::to_wstring(block) + L" of " + std::to_wstring(size/32) + L": " + error.detail); }
                memory.insert(memory.end(), data.begin(), data.end());
            }
            result = {1, L"Raw CM read complete; " + std::to_wstring(memory.size()) + L" bytes.", std::move(memory)};
        }
    } catch (const ProtocolError& error) { result = {-1, error.detail, {}}; }
    catch (...) { result = {-1, L"Reader transport failed during raw CM read.", {}}; }
    if (!state.restore()) { result.status = -1; result.memory.clear(); result.details += L" Reader restoration failed."; }
    return result;
}
RawCmResult write_raw_cm(const Acr122Exchange& exchange,const std::array<uint8_t,4>& expected,
    const Bytes& before,const Bytes& after,const std::vector<uint16_t>& blocks){
    if(before.size()!=16320 || after.size()!=before.size() || blocks.empty() || blocks.size()>247 ||
        before[32]!=7 || before[33]!=0 || before[6]!=0 || before[7]!=3 ||
        !std::equal(before.begin(),before.begin()+256,after.begin()) ||
        !std::equal(expected.begin(),expected.end(),before.begin()))
        return {-1,L"Unsupported or invalid raw CM programming plan.",{}};
    std::vector<bool> planned(before.size()/32,false);
    for(const auto n:blocks){
        if(n<=7 || n>=255 || planned[n])return {-1,L"Protected, extended or repeated write block refused.",{}};
        planned[n]=true;
    }
    for(size_t n=0;n<planned.size();++n)
        if(!planned[n] && !std::equal(before.begin()+n*32,before.begin()+(n+1)*32,after.begin()+n*32))
            return {-1,L"Changed block missing from write plan.",{}};
    Pn532 pn(exchange);ReaderState state(pn);RawCmResult result{-1,L"CM programming failed; inspect cartridge before retrying.",{}};
    bool rf_configured=false;
    try{
        state.prepare();
        rf_configured=true;
        if(!pn.command({0x32,0x04,0}).empty() || !pn.command({0x32,0x02,0,0x0B,0x0B}).empty())
            throw ProtocolError(L"Cannot configure bounded CM programming timing");
        const auto identity=identify(pn);
        if(identity.status!=1 || identity.serial!=expected || identity.type!=3)throw ProtocolError(L"CM identity changed; no writes issued.");
        const auto ack=[&](const Bytes& frame){
            if(radio(pn,with_crc(frame))!=Bytes{0x0A} || (pn.read({0x633C})[0]&7)!=4)
                throw ProtocolError(L"CM write/select acknowledgement failed; no retry attempted.");
        };
        Bytes select{0x93,0x70};select.insert(select.end(),expected.begin(),expected.end());
        select.push_back(expected[0]^expected[1]^expected[2]^expected[3]);ack(select);
        const auto read_all=[&]{Bytes value;value.reserve(before.size());
            for(uint16_t n=0;value.size()<before.size();++n){const auto data=read_block(pn,n);value.insert(value.end(),data.begin(),data.end());}
            return value;
        };
        if(read_all()!=before)throw ProtocolError(L"CM changed since the scan; no writes issued.");
        auto current=before;
        for(const auto n:blocks){
            if(read_block(pn,0)!=Bytes(before.begin(),before.begin()+32) ||
                read_block(pn,n)!=Bytes(current.begin()+n*32,current.begin()+(n+1)*32))
                throw ProtocolError(L"CM identity or target block changed during programming");
            ack({0xA0,uint8_t(n)});
            ack(Bytes(after.begin()+n*32,after.begin()+n*32+16));
            ack(Bytes(after.begin()+n*32+16,after.begin()+(n+1)*32));
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            if(read_block(pn,n)!=Bytes(after.begin()+n*32,after.begin()+(n+1)*32))throw ProtocolError(L"CM block programming readback mismatch.");
            std::copy_n(after.begin()+n*32,32,current.begin()+n*32);
        }
        auto verified=read_all();if(verified!=after)throw ProtocolError(L"Full CM programming readback mismatch.");
        result={1,L"Squiz CM update verified by complete readback.",std::move(verified)};
    }catch(const ProtocolError& e){result.details=e.detail;}
    catch(...){result.details=L"CM programming transport failure; outcome uncertain, no retry attempted.";}
    if(rf_configured){try{
        if(!pn.command({0x32,0x02,0,0x0B,0x0A}).empty())throw ProtocolError(L"RF timing restoration failed");
    }catch(...){result.status=-1;result.memory.clear();result.details+=L" RF timing restoration failed.";}}
    if(!state.restore()){result.status=-1;result.memory.clear();result.details+=L" Reader restoration failed.";}
    return result;
}

}
