// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/** @file src/report_files.cpp
 * @brief Validate saved reports, bound file-open IPC, and register a ProgID.
 * @details Uses nlohmann/json for document and IPC parsing, standard filesystem
 * paths for Unicode filenames, and Win32 per-user association APIs. No data read
 * here can trigger scanning, application callbacks, CM programming or HTTP.
 */
#include "report_files.h"
#include "app_service.h"
#include <nlohmann/json.hpp>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cwctype>
#include <fstream>
#include <memory>
#include <stdexcept>
namespace squiz {
namespace {
constexpr size_t maximum_file=16*1024*1024,maximum_ipc=128*1024;
void value(const std::wstring& path,const wchar_t* name,const std::wstring& text){
    HKEY key{};
    if(RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)
        throw std::runtime_error("Cannot register the Squiz file handler");
    const auto result=RegSetValueExW(key,name,0,REG_SZ,reinterpret_cast<const BYTE*>(text.c_str()),static_cast<DWORD>((text.size()+1)*sizeof(wchar_t)));
    RegCloseKey(key);
    if(result!=ERROR_SUCCESS)throw std::runtime_error("Cannot save the Squiz file association");
}
}
SavedReport load_saved_report(const std::filesystem::path& path){
    auto extension=path.extension().wstring();
    std::transform(extension.begin(),extension.end(),extension.begin(),[](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});
    if(extension!=L".squiz" && extension!=L".json")throw std::runtime_error("Select a .squiz report file");
    if(!std::filesystem::is_regular_file(path))throw std::runtime_error("The report is not a regular file");
    const auto length=std::filesystem::file_size(path);
    if(!length || length>maximum_file)throw std::runtime_error("Squiz reports must be between 1 byte and 16 MiB");
    std::ifstream input(path,std::ios::binary);std::string text(static_cast<size_t>(length),'\0');
    if(!input.read(text.data(),static_cast<std::streamsize>(text.size())) || input.peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("The report could not be read completely or changed while opening");
    const auto document=nlohmann::ordered_json::parse(text,[](int depth,nlohmann::ordered_json::parse_event_t,nlohmann::ordered_json&){
        if(depth>128)throw std::runtime_error("Report nesting exceeds the supported limit");return true;
    });
    if(!document.is_object() || !document.contains("tape") || !document["tape"].is_object())
        throw std::runtime_error("This file does not contain a Squiz tape report");
    return {std::filesystem::absolute(path),std::move(text)};
}
void register_squiz_handler(const std::filesystem::path& exe,const std::wstring& classes){
    const auto application=std::filesystem::absolute(exe).wstring();
    if(application.find(L'"')!=std::wstring::npos)throw std::runtime_error("Invalid executable path");
    constexpr auto prog=L"GazillaByte.LTOSquiz.Report";
    const auto base=classes+L"\\"+prog;
    value(base,nullptr,L"LTO Squiz cartridge report");
    value(base+L"\\DefaultIcon",nullptr,L"\""+application+L"\",0");
    const auto command=L"\""+application+L"\" \"%1\"";
    value(base+L"\\shell\\open\\command",nullptr,command);
    const auto ext=classes+L"\\.squiz";
    wchar_t existing[256]{};DWORD bytes=sizeof(existing);
    const auto found=RegGetValueW(HKEY_CURRENT_USER,ext.c_str(),nullptr,RRF_RT_REG_SZ,nullptr,existing,&bytes);
    if(found==ERROR_FILE_NOT_FOUND || (found==ERROR_SUCCESS && (!existing[0] || std::wstring(existing)==prog)))value(ext,nullptr,prog);
    value(ext,L"Content Type",L"application/json");
    value(ext+L"\\OpenWithProgids",prog,L"");
    value(classes+L"\\Applications\\lto-squiz.exe\\shell\\open\\command",nullptr,command);
    value(classes+L"\\Applications\\lto-squiz.exe\\SupportedTypes",L".squiz",L"");
    if(classes==L"Software\\Classes")SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,nullptr,nullptr);
}
std::string encode_report_paths(const std::vector<std::filesystem::path>& paths){
    if(paths.empty() || paths.size()>32)throw std::runtime_error("Open between 1 and 32 reports at a time");
    auto data=nlohmann::ordered_json::array();
    for(const auto& path:paths)data.push_back(utf8(std::filesystem::absolute(path).wstring()));
    auto text=data.dump();if(text.size()>maximum_ipc)throw std::runtime_error("Report path list is too long");return text;
}
std::vector<std::filesystem::path> decode_report_paths(const void* data,size_t size){
    if(!data || !size || size>maximum_ipc)throw std::runtime_error("Invalid file-open request length");
    const auto* first=static_cast<const char*>(data);
    // The IPC encoder only emits a flat string array: reject containers/deep input
    // before a potentially recursive JSON parser sees untrusted cross-process data.
    const auto list=nlohmann::ordered_json::parse(first,first+size,[](int depth,nlohmann::ordered_json::parse_event_t,nlohmann::ordered_json&){
        if(depth>2)throw std::runtime_error("Invalid file-open request nesting");return true;
    });
    if(!list.is_array() || list.empty() || list.size()>32)throw std::runtime_error("Invalid report path list");
    std::vector<std::filesystem::path> paths;
    for(const auto& entry:list){
        if(!entry.is_string())throw std::runtime_error("Invalid report path");
        const auto& text=entry.get_ref<const std::string&>();
        if(text.empty() || text.find('\0')!=std::string::npos)throw std::runtime_error("Invalid report path text");
        paths.emplace_back(wide(text));
    }
    return paths;
}
}
