// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/device_discovery.cpp
 * @brief Enumerate candidate tape drives and medium changers for setup.
 * @details Uses native Windows device discovery or Linux SCSI nodes, then obtains inquiry identity through the transport. Discovery does not load, move or program cartridges; individual access/identification errors are retained for the questionnaire rather than silently treating inaccessible devices as absent.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cli_config.h"
#include <algorithm>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#endif
namespace squiz::cli {
std::vector<DiscoveredDevice> discover_devices(){
    std::vector<std::pair<std::string,int>> paths;
#ifdef _WIN32
    std::vector<wchar_t> names(65536);
    if(!QueryDosDeviceW(nullptr,names.data(),static_cast<DWORD>(names.size())))throw std::runtime_error("Cannot enumerate Windows device names");
    for(const wchar_t* name=names.data();*name;name+=wcslen(name)+1){
        std::wstring value(name);const auto type=value.rfind(L"Tape",0)==0?1:(value.rfind(L"Changer",0)==0?8:-1);
        const size_t prefix=type==1?4:7;
        if(type<0 || value.size()<=prefix || !std::all_of(value.begin()+prefix,value.end(),[](wchar_t c){return c>=L'0' && c<=L'9';}))continue;
        std::string narrow;for(auto c:value)narrow.push_back(static_cast<char>(c));
        paths.push_back({"\\\\.\\"+narrow,type});
    }
#else
    const std::filesystem::path base("/sys/class/scsi_generic");
    if(std::filesystem::exists(base))for(const auto& entry:std::filesystem::directory_iterator(base)){
        std::ifstream input(entry.path()/"device/type");int type=-1;input>>type;
        if(type==1 || type==8)paths.push_back({"/dev/"+entry.path().filename().string(),type});
    }
#endif
    std::sort(paths.begin(),paths.end());std::vector<DiscoveredDevice> found;
    for(const auto& entry:paths){
        DiscoveredDevice d;d.path=entry.first;d.info.type=static_cast<uint8_t>(entry.second);
        try{auto device=scsi::open_device(d.path);d.info=scsi::inquiry(*device);}
        catch(const std::exception& e){d.error=e.what();}
        found.push_back(std::move(d));
    }
    return found;
}
}
