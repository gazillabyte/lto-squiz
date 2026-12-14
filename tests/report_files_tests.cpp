// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/** @file tests/report_files_tests.cpp
 * @brief Exercise report opening, Unicode IPC and isolated file associations.
 * @details Uses synthetic temporary reports and a test-owned registry subtree;
 * no real file association, reader, CM write, callback or HTTP is exercised.
 */
#include "report_files.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace {
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
template<class F>void rejects(F f){bool failed=false;try{f();}catch(...){failed=true;}check(failed,"Invalid report request accepted");}
std::wstring read(const std::wstring& key){wchar_t text[4096]{};DWORD bytes=sizeof(text);
    check(RegGetValueW(HKEY_CURRENT_USER,key.c_str(),nullptr,RRF_RT_REG_SZ,nullptr,text,&bytes)==ERROR_SUCCESS,"Registry entry missing");return text;}
}
int main(){
    const auto directory=std::filesystem::temp_directory_path()/(L"squiz-report-files-"+std::to_wstring(GetCurrentProcessId()));
    const auto registry=L"Software\\GazillaByte\\LTO Squiz\\Tests\\FileTypes-"+std::to_wstring(GetCurrentProcessId());
    try{
        std::filesystem::create_directories(directory);
        const auto path=directory/L"Synthetic report 日本.SQUIZ";
        const std::string text=R"({"creator":"LTO Squiz","tape":{"serial":"SYNTHETIC"}})";
        {std::ofstream out(path,std::ios::binary);out<<text;}
        check(squiz::load_saved_report(path).json==text,"Report bytes or Unicode path lost");
        const auto encoded=squiz::encode_report_paths({path});
        check(squiz::decode_report_paths(encoded.data(),encoded.size()).at(0)==path,"Unicode IPC roundtrip failed");
        rejects([]{squiz::decode_report_paths(nullptr,0);});
        rejects([]{const std::string bad="[{}]";squiz::decode_report_paths(bad.data(),bad.size());});
        rejects([]{const std::string bad="[\"bad\\u0000name\"]";squiz::decode_report_paths(bad.data(),bad.size());});
        {std::ofstream out(path);out<<"{invalid}";}rejects([&]{squiz::load_saved_report(path);});
        {std::ofstream out(path);out<<R"({"settings":{}})";}rejects([&]{squiz::load_saved_report(path);});
        {std::ofstream out(path);out<<"{\"tape\":"<<std::string(160,'[')<<"0"<<std::string(160,']')<<"}";}rejects([&]{squiz::load_saved_report(path);});
        const auto exe=directory/L"LTO Squiz.exe";
        squiz::register_squiz_handler(exe,registry);
        check(read(registry+L"\\.squiz")==L"GazillaByte.LTOSquiz.Report","Wrong extension handler");
        check(read(registry+L"\\GazillaByte.LTOSquiz.Report\\shell\\open\\command")==L"\""+exe.wstring()+L"\" \"%1\"","Handler path was not quoted");
        HKEY key{};RegOpenKeyExW(HKEY_CURRENT_USER,(registry+L"\\.squiz").c_str(),0,KEY_SET_VALUE,&key);
        const wchar_t other[]=L"Synthetic.OtherApplication";
        RegSetValueExW(key,nullptr,0,REG_SZ,reinterpret_cast<const BYTE*>(other),sizeof(other));RegCloseKey(key);
        squiz::register_squiz_handler(exe,registry);
        check(read(registry+L"\\.squiz")==other,"Existing handler preference was overwritten");
        RegDeleteTreeW(HKEY_CURRENT_USER,registry.c_str());std::filesystem::remove_all(directory);
        std::cout<<"Saved reports, bounded Unicode IPC and isolated file associations passed.\n";return 0;
    }catch(const std::exception& e){RegDeleteTreeW(HKEY_CURRENT_USER,registry.c_str());std::filesystem::remove_all(directory);std::cerr<<e.what()<<'\n';return 1;}
}
