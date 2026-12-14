// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/cm_protocol_tests.cpp
 * @brief Validate cm protocol tests with isolated fixtures.
 * @details Models PN532 identification, absent/ordinary chips, malformed serial responses, old firmware transport and polling/register restoration using injected exchanges. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cm_protocol.h"
#include <iostream>
#include <map>
#include <stdexcept>

using squiz::Bytes;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
enum class Scenario { detected, request_all, absent, ordinary_tag, bad_serial, rf_error, transport_error, bad_apdu, failed_snapshot, failed_restore };
struct Reader {
    std::map<int, int> registers{{0x6302,0x80},{0x6303,0x80},{0x6304,0x83},
        {0x6305,0x07},{0x630D,0},{0x633C,0x10},{0x633D,0},
        {0x6316,0x69},{0x6317,0xFF},{0x6318,0x3F},{0x6319,0x11},{0x6309,0x41},
        {0x6308,0x85},{0x6313,0x6F},{0x6314,0x26},{0x630C,0x62},{0x6315,0x87}};
    const std::map<int, int> original = registers;
    uint8_t polling = 0xFF;
    Scenario scenario;
    bool requested = false;
    bool serial_requested = false;
    bool get_response = false;
    Bytes pending;
    Bytes polling_changes;
    explicit Reader(Scenario value) : scenario(value) {}
    Bytes exchange(const Bytes& request) {
        if (request == Bytes{0xFF,0,0x50,0,0}) return {0x90,polling};
        if (request.size() == 5 && request[2] == 0x51) { polling = request[3]; polling_changes.push_back(polling); return {0x90,polling}; }
        if (request.size() == 5 && request[1] == 0xC0) { auto value = pending; pending.clear(); return value; }
        require(request.size() >= 7 && request[0] == 0xFF && request[5] == 0xD4 && request[4] == request.size()-5,
            "Invalid direct-transmit APDU");
        const auto command = request[6];
        Bytes output{0xD5, static_cast<uint8_t>(command+1)};
        if (command == 0x06) {
            if (scenario == Scenario::failed_snapshot) throw std::runtime_error("snapshot failed");
            for (size_t i = 7; i < request.size(); i += 2) output.push_back(static_cast<uint8_t>(registers.at((request[i]<<8)|request[i+1])));
        } else if (command == 0x08) {
            if (scenario == Scenario::failed_restore && requested && request.size() > 10) throw std::runtime_error("restore failed");
            for (size_t i = 7; i < request.size(); i += 3)
                registers.at(static_cast<uint16_t>((request[i]<<8)|request[i+1])) = request[i+2];
        } else if (command == 0x42) {
            require(polling == 0x7F && registers.at(0x6302) == 0 && registers.at(0x6303) == 0 &&
                (registers.at(0x6304)&3) == 3 && registers.at(0x6305) == 0x47 &&
                registers.at(0x6316) == 0x59 && registers.at(0x6317) == 0xF4 && registers.at(0x6309) == 0x4D,
                "Raw CM request must disable polling/CRC, enable RF, and preserve RF startup settings");
            if (request[7] == 0x45 || request[7] == 0x4A) {
                require(request.size() == 8 && registers.at(0x633D) == 7, "REQUEST STANDARD must be seven bits");
                requested = true;
                if (scenario == Scenario::transport_error) throw std::runtime_error("control transfer failed");
                if (scenario == Scenario::bad_apdu) return {0x63,0};
                if (scenario == Scenario::absent || (scenario == Scenario::request_all && request[7] == 0x45)) output.push_back(1);
                else if (scenario == Scenario::rf_error) output.push_back(6); // Collision is not a clean no-chip result.
                else if (scenario == Scenario::ordinary_tag) output.insert(output.end(), {0,0,4});
                else output.insert(output.end(), {0,0,1});
            } else {
                require(request.size() == 9 && request[7] == 0x93 && request[8] == 0x20 && registers.at(0x633D) == 0,
                    "Only the byte-framed serial-number request is permitted after CM type identification");
                serial_requested = true;
                output.insert(output.end(), {0,1,2,3,4,static_cast<uint8_t>(scenario == Scenario::bad_serial ? 0 : 4)});
            }
        } else throw std::runtime_error("Unexpected command; detector must never read/write cartridge memory");
        output.insert(output.end(), {0x90,0});
        if (get_response) { pending = output; return {0x61,static_cast<uint8_t>(output.size())}; }
        return output;
    }
};
int main() {
    try {
        for (auto scenario : {Scenario::detected, Scenario::request_all, Scenario::absent, Scenario::ordinary_tag, Scenario::bad_serial,
             Scenario::rf_error, Scenario::transport_error, Scenario::bad_apdu, Scenario::failed_snapshot, Scenario::failed_restore}) {
            Reader reader(scenario);
            const auto result = squiz::probe_cm([&](const Bytes& request) { return reader.exchange(request); });
            const auto expected = scenario == Scenario::detected || scenario == Scenario::request_all ? 1 :
                scenario == Scenario::absent || scenario == Scenario::ordinary_tag ? 0 : -1;
            require(result.status == expected, "CM detection status is incorrect");
            require(reader.polling == 0xFF, "Reader polling must be restored even after failure");
            if (scenario != Scenario::failed_restore) require(reader.registers == reader.original, "Reader registers must be restored");
            if (scenario == Scenario::detected) require(reader.serial_requested && result.details.find(L"01 02 03 04") != std::wstring::npos,
                "CM detection requires the serial-number response and a valid check byte");
            if (scenario == Scenario::absent || scenario == Scenario::ordinary_tag)
                require(!reader.serial_requested, "Absent/ordinary tags must not be queried as CM chips");
        }
        Reader session(Scenario::detected);
        const auto session_exchange=[&](const Bytes& request) {return session.exchange(request);};
        Bytes saved;
        squiz::begin_cm_session(session_exchange,saved);
        require(session.polling==0x7F,"Session must suspend firmware polling");
        for(int i=0;i<3;++i) require(squiz::probe_cm(session_exchange).status==1,"Session probe failed");
        require(session.polling_changes==Bytes{0x7F},"Probes must not resume/restart firmware polling between operations");
        require(session.registers==session.original,"Probes must still restore RF registers");
        squiz::end_cm_session(session_exchange,saved);
        require(session.polling_changes==Bytes({0x7F,0xFF}),"Original polling must be restored exactly once at session close");
        Reader old_firmware(Scenario::detected);
        old_firmware.get_response = true;
        require(squiz::probe_cm([&](const Bytes& request) { return old_firmware.exchange(request); }).status == 1,
            "ACR122 GET RESPONSE transport must be supported");
        require(old_firmware.registers == old_firmware.original && old_firmware.polling == 0xFF, "Old firmware state must be restored");
        std::cout << "Read-only CM protocol, classification, transport and restoration checks passed.\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
