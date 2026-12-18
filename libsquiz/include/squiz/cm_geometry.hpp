// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/** @file cm_geometry.hpp
 *  @brief Shared, read-only transfer sizing for RFID and SCSI readers.
 *  @details Only checked manufacturer data can extend a nominal 32 KiB read.
 *  No JSON, hardware dependencies or write permissions are needed here.
 */
// Layout adaptation from LTO-CM-Analyzer, Copyright (c) 2019 Kevin (MIT).
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <vector>

namespace squiz::geometry {
using Bytes=std::vector<uint8_t>;
inline uint16_t be16(const Bytes& b, size_t p) { return static_cast<uint16_t>((b.at(p)<<8)|b.at(p+1)); }
inline uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t result{};
    while (b) { if (b&1) result^=a; a=static_cast<uint8_t>((a<<1)^((a&128)?0x11D:0)); b>>=1; }
    return result;
}
inline uint8_t alpha(unsigned power) { uint8_t value=1; while (power--) value=gf_mul(value,2); return value; }
inline bool check_bytes(const Bytes& b, size_t p, size_t size) {
    if (size<4 || p>b.size() || size>b.size()-p) return false;
    static const auto a201=alpha(201), a246=alpha(246);
    std::array<uint8_t,4> r{};
    for (size_t i=p;i<p+size-4;++i) {
        const auto f=static_cast<uint8_t>(b[i]^r[0]);
        r={static_cast<uint8_t>(r[1]^gf_mul(f,a201)),static_cast<uint8_t>(r[2]^gf_mul(f,a246)),
            static_cast<uint8_t>(r[3]^gf_mul(f,a201)),f};
    }
    return std::equal(r.begin(),r.end(),b.begin()+p+size-4);
}
struct Page { uint16_t id; unsigned version; size_t address; size_t size; };
struct Table { bool valid{}; size_t next{}; std::vector<Page> pages; };
inline Table read_table(const Bytes& b, size_t start, bool allow_padding) {
    Table result;
    if (start>b.size() || b.size()-start<12) return result;
    // Observed unprotected tables have one leading zero-version PAD descriptor.
    // It precedes the checked table, rather than participating in its checksum.
    if (allow_padding && be16(b,start)==0x0FFC) start+=4;
    if (b.size()-start<12) return result;
    const size_t first_page=be16(b,start+2);
    if (first_page<start+12 || first_page>b.size()) return result;
    std::set<uint16_t> ids;
    size_t previous=first_page;
    for (size_t p=start;p+8<=first_page;p+=4) {
        const auto word=be16(b,p);
        const auto id=static_cast<uint16_t>(word&0xFFF);
        const size_t address=be16(b,p+2);
        if (address<previous || address>b.size()) return {};
        previous=address;
        if (id==0xFFF) {
            if ((word>>12)!=0 || !check_bytes(b,start,p+8-start)) return {};
            result.valid=true; result.next=address; return result;
        }
        if (id>=0xFFC) continue;
        const size_t next=be16(b,p+6);
        if (address<first_page || next<address || next>b.size() || next-address<8 || !ids.insert(id).second) return {};
        const size_t length=be16(b,address+2);
        if (length<8 || length>next-address || be16(b,address)!=word) return {};
        result.pages.push_back({id,static_cast<unsigned>(word>>12),address,length});
    }
    return {};
}

/** @brief Initial transfer size from the capacity byte, before media identification. */
inline size_t initial_size(uint8_t kib) {
    switch(kib) {
    case 4:return 4096;
    case 8:return 8160;
    case 16:return 16320;
    case 32:return 32640;
    default:throw std::runtime_error("Unknown CM size");
    }
}

/** @brief Resolve LTO-9 versus LTO-10 from a checked protected manufacturer page.
 *  @details The public Generation 10 capacity is 32,736 bytes. Request three
 *  further blocks only for the known one-hot generation encoding. A prefix
 *  alone is insufficient to infer the generation from the nominal capacity.
 */
inline size_t read_size(const Bytes& image) {
    const auto initial=initial_size(image.at(5));
    if(initial!=32640 || image.size()<initial) return initial;
    const auto table=read_table(image,36,false);
    if(table.valid) for(const auto& page:table.pages) {
        if(page.id!=1 || page.version>2 || page.size!=64 || !check_bytes(image,page.address,64)) continue;
        const auto type=be16(image,page.address+22)&0x3FFF;
        if(type==0x0200) return 32736;
        if(type==0x0100) return 32640;
    }
    throw std::runtime_error("Cannot verify generation for 32 KiB CM, transfer size uncertain");
}
}
