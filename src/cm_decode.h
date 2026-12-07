// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
namespace squiz {
struct MamAttribute { uint8_t format{}; std::vector<uint8_t> bytes; };
using MamAttributes = std::map<uint16_t, MamAttribute>;
struct CmCapture {
    std::string reader_name;
    std::string event_id;
    std::string captured_at;
    std::string expected_chip_id;
    uint16_t expected_type{};
};
// EXE-only, stateless and reusable across readers. The DLL transports bytes;
// this class interprets them and creates the full UTF-8 JSON document.
class CmDecoder final {
public:
    std::string create_json(const std::vector<uint8_t>& memory, const CmCapture& capture,
        const MamAttributes& attributes = {}) const;
    nlohmann::ordered_json decode(const std::vector<uint8_t>& memory, const MamAttributes& attributes = {}) const;
    MamAttributes parse_mam_attributes(const std::vector<uint8_t>& read_attribute_response) const;
    nlohmann::ordered_json decode_ltfs(const MamAttributes& attributes, int lto_generation) const;
private:
    MamAttributes decode_mam_pages(const std::vector<uint8_t>& memory) const;
    nlohmann::ordered_json decode_pages(const std::vector<uint8_t>& memory) const;
};
}
