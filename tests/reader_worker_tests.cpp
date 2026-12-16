// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/reader_worker_tests.cpp
 * @brief Validate reader worker tests with isolated fixtures.
 * @details Runs synthetic DLL modes inside private workers to test timeouts, crashes, abandonment and cleanup; all test modules and IPC handles are isolated from physical readers. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "reader_worker.h"
#include "reader_worker_protocol.h"
#include <fstream>
#include <future>
#include <iostream>
#include <thread>
using namespace squiz;
using squiz::worker_protocol::Handle;
using namespace std::chrono_literals;
void require(bool okay,const char* message) { if (!okay) throw std::runtime_error(message); }
DWORD worker_pid(const std::wstring& line) {
    const std::wstring prefix=L"Reader worker PID ";
    return line.rfind(prefix,0)==0 ? std::stoul(line.substr(prefix.size())) : 0;
}
void require_dead(DWORD pid) {
    require(pid!=0,"Worker PID missing");
    Handle process(OpenProcess(SYNCHRONIZE,FALSE,pid));
    require(!process.value || WaitForSingleObject(process.value,2000)==WAIT_OBJECT_0,"Reader worker survived shutdown/timeout");
}
int wmain(int argc,wchar_t** argv) {
    if (argc==4 && wcscmp(argv[1],L"--abandon-worker")==0) {
        discover_isolated(argv[2],[&](const auto& line) {
            if (const auto pid=worker_pid(line)) {
                { std::ofstream out(argv[3]); out << pid; }
                ExitProcess(0); // No C++ destructors: job must still kill child.
            }
        });
        return 3;
    }
    if (argc!=7) return 2;
    const auto directory=std::filesystem::temp_directory_path()/
        (L"lto-squiz-worker-tests-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    try {
        std::filesystem::create_directories(directory);
        const auto module=directory/L"lto-squiz-fixture.dll";
        ReaderWorkerOptions options; options.probe_timeout=800ms; options.read_timeout=800ms;
        auto absent=discover_isolated(directory);
        require(absent.reader.empty() && !absent.reader_worker,"Empty discovery retained a worker");
        for (int mode=0;mode<6;++mode) {
            std::filesystem::copy_file(argv[mode+1],module,std::filesystem::copy_options::overwrite_existing);
            const auto name=L"Local\\LTOSquiz.WorkerTest."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(mode);
            Handle lock(CreateMutexW(nullptr,FALSE,name.c_str()));
            SetEnvironmentVariableW(L"LTO_SQUIZ_TEST_LOCK",name.c_str());
            DWORD pid{};
            const auto sink=[&](const auto& line) { if (const auto value=worker_pid(line)) pid=value; };
            const auto started=std::chrono::steady_clock::now();
            auto selected=discover_isolated(directory,sink,options);
            require(GetModuleHandleW(L"lto-squiz-fixture.dll")==nullptr,"Reader DLL loaded into host process");
            if (mode==1 || mode==2 || mode==5) {
                require(selected.cm_status==CmStatus::error && !selected.reader_worker,"Blocked/crashed discovery was accepted");
                require_dead(pid);
            } else {
                require(selected.reader==L"Worker fixture reader \u65e5\u672c" && selected.cm_info && selected.cm_info->type==1,"Worker discovery/Unicode identity failed");
                require(WaitForSingleObject(lock.value,0)==WAIT_TIMEOUT,"Fixture did not own its simulated reader resource");
                auto polled=poll_reader(selected,sink);
                if (mode==3) {
                    require(polled.cm_status==CmStatus::error && !polled.reader_worker,"Hung poll was accepted");
                    require_dead(pid);
                } else if (mode==4) {
                    bool failed=false;
                    try { read_raw_memory(polled,sink); } catch (...) { failed=true; }
                    require(failed,"Hung raw read was accepted"); require_dead(pid);
                } else {
                    require(polled.cm_status==CmStatus::detected,"Worker did not retain selected DLL between calls");
                    const auto memory=read_raw_memory(polled,sink);
                    require(memory.size()==4096 && memory[0]==1 && memory[3]==4,"Raw memory IPC failed");
                }
                polled={}; selected={}; require_dead(pid);
            }
            require(std::chrono::steady_clock::now()-started<5s,"Worker failure was not bounded");
            const auto acquired=WaitForSingleObject(lock.value,0);
            require(acquired==WAIT_OBJECT_0 || acquired==WAIT_ABANDONED,"Worker left simulated reader resource owned");
            ReleaseMutex(lock.value);
            std::cout << "Worker scenario " << mode << " passed.\n";
        }
        SetEnvironmentVariableW(L"LTO_SQUIZ_TEST_LOCK",nullptr);
        // Shutdown interrupts a long configured timeout promptly.
        std::filesystem::copy_file(argv[2],module,std::filesystem::copy_options::overwrite_existing);
        std::atomic_bool closing{false}, started{false}; DWORD pid{};
        options.probe_timeout=30s; options.closing=&closing;
        auto future=std::async(std::launch::async,[&] {
            return discover_isolated(directory,[&](const auto& line) { if (const auto value=worker_pid(line)) {pid=value;started=true;} },options);
        });
        const auto deadline=std::chrono::steady_clock::now()+5s;
        while (!started && std::chrono::steady_clock::now()<deadline) std::this_thread::sleep_for(5ms);
        closing=true;
        require(future.wait_for(3s)==std::future_status::ready,"Shutdown did not interrupt blocked discovery");
        require(future.get().cm_status==CmStatus::error,"Cancelled discovery was accepted"); require_dead(pid);
        // Abrupt parent death must not leave a reader worker behind.
        const auto pid_file=directory/L"worker.pid";
        auto command=L"\""+std::filesystem::absolute(argv[0]).wstring()+L"\" --abandon-worker \""+directory.wstring()+L"\" \""+pid_file.wstring()+L"\"";
        STARTUPINFOW startup{};startup.cb=sizeof(startup); PROCESS_INFORMATION pi{};
        require(CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&pi)!=FALSE,"Cannot start parent-death test");
        Handle owner(pi.hProcess), thread(pi.hThread);
        require(WaitForSingleObject(owner.value,5000)==WAIT_OBJECT_0,"Test owner failed to exit");
        DWORD abandoned_pid{}; std::ifstream(pid_file)>>abandoned_pid; require_dead(abandoned_pid);
        // A new session works after all the deliberately failed sessions.
        std::filesystem::copy_file(argv[1],module,std::filesystem::copy_options::overwrite_existing);
        auto recovered=discover_isolated(directory);
        require(recovered.cm_status==CmStatus::detected && read_raw_memory(recovered).size()==4096,"Fresh worker did not recover after failures");
        recovered={};
        std::cout << "Cancellation, parent-death cleanup and fresh-session recovery passed.\n";
        std::filesystem::remove_all(directory); return 0;
    } catch (const std::exception& e) {
        SetEnvironmentVariableW(L"LTO_SQUIZ_TEST_LOCK",nullptr);
        std::cerr << e.what() << '\n';
        std::error_code ignored; std::filesystem::remove_all(directory,ignored); return 1;
    }
}
