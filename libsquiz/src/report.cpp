// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/src/report.cpp
 * @brief Build shared reports from cartridge data.
 * @details Decodes partition-specific cartridge fields without creating an alternate report envelope. MAM reports omit unavailable RF-only fields. External device paths, library identities and barcode enrichment are not accepted.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <squiz/report.hpp>
#include <stdexcept>
#include <algorithm>

namespace squiz {
using Json=nlohmann::ordered_json;
Json CmDecoder::decode_mam_partitions(const std::map<uint8_t,MamAttributes>& partitions) const {
    if(partitions.empty())throw std::runtime_error("No MAM partitions supplied");
    for(const auto& [number,attributes]:partitions)if(attributes.empty())throw std::runtime_error("Empty MAM partition supplied");
    const auto& base=partitions.begin()->second;
    auto report=decode_mam_attributes(base);
    report["tape"].erase("capacity");
    if(report.value("tape",nlohmann::ordered_json::object()).value("app",nlohmann::ordered_json::object()).contains("ltfs"))report["tape"]["app"]["ltfs"].erase("volumecoherencyinformation");
    // Keep shared unknown application records once, and differing records by partition.
    Json shared_unknown=report.value("tape",Json::object()).value("app",Json::object()).value("unknown",Json::array());
    for(const auto& [number,attributes]:partitions) {
        const auto decoded=CmDecoder{}.decode_mam_attributes(attributes);
        const auto records=decoded.value("tape",Json::object()).value("app",Json::object()).value("unknown",Json::array());
        Json common=Json::array();
        for(const auto& record:shared_unknown)if(std::find(records.begin(),records.end(),record)!=records.end())common.push_back(record);
        shared_unknown=std::move(common);
    }
    if(report["tape"].contains("app")) {
        report["tape"]["app"].erase("unknown");
        if(!shared_unknown.empty())report["tape"]["app"]["unknown"]=shared_unknown;
        if(report["tape"]["app"].empty())report["tape"].erase("app");
    }
    Json entries=Json::array();
    for(const auto& [number,attributes]:partitions){
        if(attributes.empty())throw std::runtime_error("Empty MAM partition supplied");
        auto merged=base;
        for(const auto id:{0x0000,0x0001,0x080C})merged.erase(static_cast<uint16_t>(id));
        for(const auto& [id,value]:attributes)merged[id]=value;
        const auto decoded=CmDecoder{}.decode_mam_attributes(merged);
        Json entry={{"partition",number}};
        const auto records=decoded.value("tape",Json::object()).value("app",Json::object()).value("unknown",Json::array());
        for(const auto& record:records)
            if(std::find(shared_unknown.begin(),shared_unknown.end(),record)==shared_unknown.end())entry["app"]["unknown"].push_back(record);

        if(decoded.contains("tape") && decoded["tape"].contains("capacity")){
            entry["capacity"]=decoded["tape"]["capacity"];
            entry["capacity"].erase("partition");
        }
        if(decoded.value("tape",nlohmann::ordered_json::object()).value("app",nlohmann::ordered_json::object()).contains("ltfs") && decoded["tape"]["app"]["ltfs"].contains("volumecoherencyinformation"))
            entry["volumecoherencyinformation"]=decoded["tape"]["app"]["ltfs"]["volumecoherencyinformation"];
        entries.push_back(std::move(entry));
    }
    report["tape"]["partitions"]=std::move(entries);
    return report;
}
}
