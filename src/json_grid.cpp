// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/json_grid.cpp
 * @brief Convert report JSON into display-only property-grid nodes.
 * @details Preserves the report schema while deriving human-readable values, numeric grouping, mount labels and LTFS indicators. JSON traversal does not access devices or alter cartridge data; UI controls consume the resulting tree and resource-backed labels/descriptions.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "json_grid.h"
#include <nlohmann/json.hpp>
#include <charconv>
#include <ctime>
#include <limits>
namespace squiz {
namespace {
using Json=nlohmann::ordered_json;
JsonGridNode node(const std::string& name,const Json& value,const std::string& path) {
    JsonGridNode result{name,{},"JSON path: "+path+"\nType: "+value.type_name(),{}};
    if (value.is_object() && !value.empty()) {
        for (const auto& [key,child]:value.items()) result.children.push_back(node(key,child,path+"["+Json(key).dump()+"]"));
    } else if (value.is_array() && !value.empty()) {
        for (size_t i=0;i<value.size();++i) {
            const auto index="["+std::to_string(i)+"]";
            result.children.push_back(node(index,value[i],path+index));
        }
    } else result.value=value.is_string() ? value.get<std::string>() : value.dump();
    result.boolean=value.is_boolean();
    result.numeric=value.is_number() || (value.is_string() &&
        (name=="usagecount" || name=="datasetswritten" || name=="datasetsread" || name=="indexgeneration" || name=="indexblock" ||
         (name.size()>=5 && name.compare(name.size()-5,5,"bytes")==0)));
    return result;
}
}
unsigned json_grid_generation(const std::vector<JsonGridNode>& nodes) {
    unsigned generation=0;
    for (const auto& section:nodes) {
        if (section.name=="tape") for (const auto& field:section.children)
            if (field.name=="ltogeneration" && field.numeric) {
                const auto parsed=std::from_chars(field.value.data(),field.value.data()+field.value.size(),generation);
                if (parsed.ec!=std::errc{} || parsed.ptr!=field.value.data()+field.value.size()) generation=0;
            }
    }
    return generation;
}
bool json_grid_is_ltfs(const std::vector<JsonGridNode>& nodes) {
    bool marker=false;
    // Current reports nest applications under tape; retain old saved-file badges.
    for(const auto& section:nodes) if(section.name=="tape")
        for(const auto& app:section.children) if(app.name=="app")
            for(const auto& format:app.children) if(format.name=="ltfs")
                for(const auto& field:format.children)
                    if(field.name=="isltfs" && field.boolean && field.value=="true")marker=true;

    for (const auto& section:nodes) {
        if (section.name=="ltfs") for (const auto& field:section.children)
            if (field.name=="isltfs" && field.boolean && field.value=="true") marker=true;
    }
    return marker && json_grid_generation(nodes)>=5;
}
std::string json_grid_display_value(const JsonGridNode& node) {
    auto value=node.value;
    const bool epoch=node.name=="scantimestamp" || node.name=="lastscantimestamp" || node.name=="dispatchtimestamp";
    if(epoch && node.numeric) {
        int64_t seconds{};
        const auto parsed=std::from_chars(value.data(),value.data()+value.size(),seconds);
        if(parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size() || seconds<0 ||
            (seconds==0 && node.name!="scantimestamp"))return value;
        // Convert at display time using the operating system's local timezone/DST.
        const auto timestamp=static_cast<std::time_t>(seconds);
        if(static_cast<int64_t>(timestamp)!=seconds)return value;
        std::tm local{};
#ifdef _WIN32
        if(localtime_s(&local,&timestamp)!=0)return value;
#else
        if(!localtime_r(&timestamp,&local))return value;
#endif
        char text[96]{};
        if(std::strftime(text,sizeof(text),"%Y-%m-%d %H:%M:%S %z",&local))return text;
        return value;
    }
    if (!node.numeric || value.empty()) return value;
    const size_t start=(value[0]=='-' || value[0]=='+')?1:0;
    const size_t end=value.find_first_of(".eE");
    const size_t digits=end==std::string::npos?value.size():end;
    if (digits<=start || value.find_first_not_of("0123456789",start)<digits) return value;
    for (size_t position=digits;position-start>3;) { position-=3; value.insert(position,","); }
    return value;
}
std::vector<JsonGridNode> json_grid_nodes(const std::string& json) {
    const auto document=Json::parse(json);
    std::vector<JsonGridNode> result;
    if (document.is_object() && !document.empty()) {
        for (const auto& [key,value]:document.items()) result.push_back(node(key,value,"$["+Json(key).dump()+"]"));
    } else result.push_back(node("value",document,"$"));
    if (document.is_object() && document.contains("tape") && document["tape"].is_object() && document["tape"].contains("usagecount")) {
        const auto& count=document["tape"]["usagecount"];
        const auto text=count.is_string()?count.get<std::string>():count.dump();
        uint64_t total{};
        const auto parsed=std::from_chars(text.data(),text.data()+text.size(),total);
        if (!text.empty() && parsed.ec==std::errc{} && parsed.ptr==text.data()+text.size())
            for (auto& section:result) if (section.name=="usage")
                for (size_t i=0;i<section.children.size();++i){
                    uint64_t offset=i;
                    bool valid_offset=true;
                    for(const auto& field:section.children[i].children)if(field.name=="mountsago"){
                        const auto parsed_offset=std::from_chars(field.value.data(),field.value.data()+field.value.size(),offset);
                        valid_offset=parsed_offset.ec==std::errc{} && parsed_offset.ptr==field.value.data()+field.value.size();
                    }
                    if(valid_offset && offset<=total)section.children[i].mount_number=total-offset;
                }
    }
    // Prefer the counter actually recorded in a mount snapshot over an assumed
    // consecutive position. Ring-buffer entries may have gaps.
    for (auto& section:result) if (section.name=="usage")
        for (auto& mount:section.children) for (const auto& field:mount.children) if (field.name=="stats")
            for (const auto& stat:field.children) if (stat.name=="threadcount") {
                uint64_t count{}; const auto parsed=std::from_chars(stat.value.data(),stat.value.data()+stat.value.size(),count);
                if (!stat.value.empty() && parsed.ec==std::errc{} && parsed.ptr==stat.value.data()+stat.value.size()) mount.mount_number=count;
            }
    return result;
}
}
