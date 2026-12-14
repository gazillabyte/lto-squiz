// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/reader_worker_protocol.h
 * @brief Define bounded shared-memory messages and reader serialization.
 * @details Uses versioned JSON envelopes inside fixed-size request/response slots and validates message lengths before parsing/copying. Handle/view wrappers release Windows resources. This internal IPC protocol is distinct from the public reader DLL C ABI and the on-cartridge Squiz schema.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "discovery.h"
#include <windows.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>
namespace squiz::worker_protocol {
using Json=nlohmann::json;
constexpr size_t maximum_message=512*1024;
struct Message { uint32_t length; char bytes[maximum_message]; };
struct Channel { Message request, response; };
struct ChannelView {
    Channel* value{};
    ~ChannelView() { if (value) UnmapViewOfFile(value); }
};
inline void put(Message& message,const Json& json) {
    const auto bytes=json.dump();
    if (bytes.size()>maximum_message) throw std::runtime_error("Reader worker message is too large");
    std::memcpy(message.bytes,bytes.data(),bytes.size());
    message.length=static_cast<uint32_t>(bytes.size());
}
inline Json get(const Message& message) {
    if (!message.length || message.length>maximum_message) throw std::runtime_error("Invalid reader worker message length");
    return Json::parse(message.bytes,message.bytes+message.length);
}
struct Handle {
    HANDLE value{};
    Handle()=default;
    explicit Handle(HANDLE h):value(h) {}
    ~Handle() { if (value && value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
};
inline std::string utf8(const std::wstring& value) {
    if (value.empty()) return {};
    const int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0,nullptr,nullptr);
    if (!n) throw std::runtime_error("Invalid UTF-16 worker string");
    std::string out(n,0);
    WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),out.data(),n,nullptr,nullptr);
    return out;
}
inline std::wstring wide(const std::string& value) {
    if (value.empty()) return {};
    const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0);
    if (!n) throw std::runtime_error("Invalid UTF-8 worker string");
    std::wstring out(n,0);
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),out.data(),n);
    return out;
}
inline Json discovery_json(const Discovery& d) {
    Json j={{"reader",utf8(d.reader)},{"status",static_cast<int>(d.cm_status)},{"details",utf8(d.cm_details)},{"diagnostics",Json::array()}};
    for (const auto& line:d.diagnostics) j["diagnostics"].push_back(utf8(line));
    if (d.cm_info) j["info"]={{"type",d.cm_info->type},{"serial",std::vector<uint8_t>(d.cm_info->serial,d.cm_info->serial+4)}};
    return j;
}
inline Discovery discovery_from_json(const Json& j, const DiagnosticSink& sink) {
    Discovery d;
    d.reader=wide(j.at("reader").get<std::string>());
    const int status=j.at("status").get<int>();
    if (status<0 || status>static_cast<int>(CmStatus::unsupported)) throw std::runtime_error("Invalid worker CM status");
    d.cm_status=static_cast<CmStatus>(status);
    d.cm_details=wide(j.at("details").get<std::string>());
    if (j.contains("info")) {
        lto_squiz_cm_info info{}; info.struct_size=sizeof(info);
        info.type=j["info"].at("type").get<uint16_t>();
        const auto serial=j["info"].at("serial").get<std::vector<uint8_t>>();
        if (serial.size()!=4 || info.type<1 || info.type>3) throw std::runtime_error("Invalid worker CM identity");
        std::copy(serial.begin(),serial.end(),info.serial); d.cm_info=info;
    }
    for (const auto& line:j.at("diagnostics")) {
        d.diagnostics.push_back(wide(line.get<std::string>()));
        if (sink) sink(d.diagnostics.back());
    }
    return d;
}
}
