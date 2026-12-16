// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/cm_registry_tests.cpp
 * @brief Validate cm registry tests with isolated fixtures.
 * @details Checks missing/false/true/invalid registry consent using an isolated per-process test key; the real desktop preference is never modified. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "app_service.h"
#include <windows.h>
#include <iostream>
#include <fstream>
#include <stdexcept>
int main(){
    // Never read or modify the real application preference during tests.
    const auto key=L"Software\\GazillaByte\\LTO Squiz Tests\\CMUpdate-"+std::to_wstring(GetCurrentProcessId());
    struct Cleanup{std::wstring key;~Cleanup(){RegDeleteKeyW(HKEY_CURRENT_USER,key.c_str());}} cleanup{key};
    try{
        const auto require=[](bool value){if(!value)throw std::runtime_error("CM registry consent test failed");};
        require(!squiz::load_cm_updates_enabled(key.c_str()));
        const auto dir=std::filesystem::temp_directory_path()/("squiz-poll-"+std::to_string(GetCurrentProcessId()));
        require(std::filesystem::create_directory(dir));
        const auto file=dir/L"settings.json";
        require(squiz::load_poll_interval(dir,key.c_str())==5);
        std::ofstream(file)<<R"({"pollSeconds":20})";
        require(squiz::load_poll_interval(dir,key.c_str())==20 && !std::filesystem::exists(file));
        squiz::save_poll_interval(30,key.c_str());
        std::ofstream(file)<<R"({"pollSeconds":10,"other":1})";
        require(squiz::load_poll_interval(dir,key.c_str())==30 && std::filesystem::exists(file));
        std::filesystem::remove(file);std::filesystem::remove(dir);
        squiz::save_cm_updates_enabled(true,key.c_str());require(squiz::load_cm_updates_enabled(key.c_str()));
        squiz::save_cm_updates_enabled(false,key.c_str());require(!squiz::load_cm_updates_enabled(key.c_str()));
        HKEY handle{};require(RegOpenKeyExW(HKEY_CURRENT_USER,key.c_str(),0,KEY_SET_VALUE,&handle)==ERROR_SUCCESS);
        DWORD invalid=2;require(RegSetValueExW(handle,L"CMUpdatesEnabled",0,REG_DWORD,reinterpret_cast<const BYTE*>(&invalid),sizeof(invalid))==ERROR_SUCCESS);
        RegCloseKey(handle);require(!squiz::load_cm_updates_enabled(key.c_str()));
        std::cout<<"CM update registry defaults and persistence passed (isolated test key).\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
