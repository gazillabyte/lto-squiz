// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/callback_tests.cpp
 * @brief Validate callback tests with isolated fixtures.
 * @details Loads explicitly built callback fixtures in contained workers to exercise initialization, dummy behavior, replies, failure and timeout cleanup without production vendor DLLs. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "callback_dispatcher.h"
#include <windows.h>
#include <fstream>
#include <iostream>
using namespace squiz;
using namespace std::chrono_literals;
void require(bool okay,const char* message) { if (!okay) throw std::runtime_error(message); }
std::string contents(const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary); return {std::istreambuf_iterator<char>(in),{}};
}
int wmain(int argc,wchar_t** argv) {
    constexpr int modes=11;
    if (argc!=modes+3) return 2;
    const auto directory=std::filesystem::temp_directory_path()/(L"lto-squiz-callback-tests-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    try {
        std::filesystem::create_directories(directory);
        CallbackOptions options; options.initialize_timeout=800ms; options.scan_timeout=800ms; options.shutdown_timeout=800ms;
        const auto dll=directory/L"lto-squiz-callback.dll";
        const std::string json=u8"{\"creator\":\"LTO Squiz\",\"tape\":{\"serial\":\"\u65e5\u672c\u00e9\"}}";
        for (int mode=0;mode<modes;++mode) {
            std::filesystem::copy_file(argv[mode+1],dll,std::filesystem::copy_options::overwrite_existing);
            const auto trace=directory/(std::to_wstring(mode)+L".log");
            SetEnvironmentVariableW(L"LTO_SQUIZ_CALLBACK_TEST_LOG",trace.c_str());
            std::atomic_bool closing{false};
            const auto started=std::chrono::steady_clock::now();
            CallbackDispatcher callback(dll,&closing,{},options);
            const auto state=callback.state();
            require(GetModuleHandleW(L"lto-squiz-callback.dll")==nullptr,"Callback DLL loaded in host process");
            if (mode==1 || mode==2 || mode==6) {
                require(state==(mode==1 ? CallbackState::dummy : CallbackState::unavailable),"Inactive init result was not respected");
                require(!callback.notify(json).called,"Inactive/DUMMY DLL received scan");
            } else {
                require(state==CallbackState::active,"Active callback initialization failed");
                const auto result=callback.notify(json);
                require(result.called && result.success==(mode==0 || mode==5 || mode==8),"Scan status not propagated");
                if (mode==0 || mode==5) require(result.message==u8"Callback completed \u65e5\u672c\u00e9","Unicode reply lost across worker boundary");
                else if (mode==3) require(result.message==u8"Callback rejected \u65e5\u672c","Error callback reply must be retained");
                else require(result.message.empty(),"Empty/invalid/failed callback must not return a message");
                if (mode==0) require(callback.notify(json).success,"Callback state was not retained across scans");
            }
            closing=true; // Normal shutdown must run even after host cancellation.
            callback.close(); callback.close();
            require(!callback.notify(json).called,"Closed callback received another scan");
            const auto log=contents(trace);
            if (mode==1 || mode==2 || mode==6) require(log=="initialize\n","DUMMY/failed init must not receive scan or shutdown");
            else {
                require(log.find("scan:"+std::to_string(json.size())+"\n"+json+"\n")!=std::string::npos,"UTF-8 JSON bytes changed across ABI");
                const auto shutdown=log.find("shutdown\n");
                require((shutdown!=std::string::npos)==(mode==0 || mode==3 || mode==5 || mode>=8),"Shutdown lifecycle incorrect");
                if (shutdown!=std::string::npos) require(log.find("shutdown\n",shutdown+1)==std::string::npos,"Shutdown called twice");
            }
            require(std::chrono::steady_clock::now()-started<5s,"Callback hung host");
            std::cout << "Callback scenario " << mode << " passed.\n";
        }
        SetEnvironmentVariableW(L"LTO_SQUIZ_CALLBACK_TEST_LOG",nullptr);
        std::filesystem::copy_file(argv[modes+1],dll,std::filesystem::copy_options::overwrite_existing);
        { CallbackDispatcher dummy(dll,nullptr,{},options); require(dummy.state()==CallbackState::dummy && !dummy.notify(json).called,"Shipped template must be DUMMY"); dummy.close(); }
        const auto legacy_trace=directory/L"legacy.log";
        SetEnvironmentVariableW(L"LTO_SQUIZ_CALLBACK_TEST_LOG",legacy_trace.c_str());
        std::filesystem::copy_file(argv[modes+2],dll,std::filesystem::copy_options::overwrite_existing);
        { CallbackDispatcher legacy(dll,nullptr,{},options); require(legacy.state()==CallbackState::unavailable && !legacy.notify(json).called,"Legacy scan ABI must not be called"); legacy.close(); }
        require(contents(legacy_trace)=="initialize\nshutdown\n","Old active DLL must be cleaned up without a scan call");
        SetEnvironmentVariableW(L"LTO_SQUIZ_CALLBACK_TEST_LOG",nullptr);
        { CallbackDispatcher missing(directory/L"missing.dll",nullptr,{},options); require(missing.state()==CallbackState::unavailable,"Missing DLL must be optional"); }
        const auto malformed=directory/L"malformed.dll"; std::ofstream(malformed)<<"invalid PE image";
        { CallbackDispatcher bad(malformed,nullptr,{},options); require(bad.state()==CallbackState::unavailable,"Malformed DLL must be optional"); }
        std::filesystem::remove_all(directory);
        std::cout << "Callback template, optional loading, lifecycle and failure isolation passed.\n"; return 0;
    } catch (const std::exception& e) {
        SetEnvironmentVariableW(L"LTO_SQUIZ_CALLBACK_TEST_LOG",nullptr);
        std::cerr << e.what() << '\n'; return 1;
    }
}
