// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/worker_process.cpp
 * @brief Contain reader/callback processes with bounded Windows IPC.
 * @details Owns process handles, shared mappings, request/response events and a kill-on-close job. Calls are serialized and checked for timeout, cancellation and child exit. Failed or timed-out programming requests are not replayed; a child lifetime boundary cannot provide atomic EEPROM rollback.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "worker_process.h"
#include "reader_worker_protocol.h"
#include <mutex>
namespace squiz {
using namespace worker_protocol;
struct WorkerProcess::Impl {
    Handle job, process, mapping, request_ready, response_ready;
    ChannelView channel;
    const std::atomic_bool* closing;
    std::wstring label;
    std::mutex mutex;
    bool dead{};
    Impl(const std::filesystem::path& executable,const std::atomic_bool* cancel,std::wstring name):closing(cancel),label(std::move(name)) {
        SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};
        mapping.value=CreateFileMappingW(INVALID_HANDLE_VALUE,&security,PAGE_READWRITE,0,sizeof(Channel),nullptr);
        request_ready.value=CreateEventW(&security,FALSE,FALSE,nullptr);
        response_ready.value=CreateEventW(&security,FALSE,FALSE,nullptr);
        if (!mapping.value || !request_ready.value || !response_ready.value) throw std::runtime_error("Cannot create reader worker channel");
        channel.value=static_cast<Channel*>(MapViewOfFile(mapping.value,FILE_MAP_ALL_ACCESS,0,0,sizeof(Channel)));
        if (!channel.value) throw std::runtime_error("Cannot map reader worker channel");
        job.value=CreateJobObjectW(nullptr,nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job.value || !SetInformationJobObject(job.value,JobObjectExtendedLimitInformation,&limits,sizeof(limits)))
            throw std::runtime_error("Cannot create reader worker job");
        SIZE_T size{};
        InitializeProcThreadAttributeList(nullptr,1,0,&size);
        std::vector<uint8_t> storage(size);
        auto attributes=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(attributes,1,0,&size)) throw std::runtime_error("Cannot initialize worker handles");
        struct Attributes { LPPROC_THREAD_ATTRIBUTE_LIST value; ~Attributes(){DeleteProcThreadAttributeList(value);} } cleanup{attributes};
        HANDLE inherited[]={mapping.value,request_ready.value,response_ready.value};
        if (!UpdateProcThreadAttribute(attributes,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherited,sizeof(inherited),nullptr,nullptr))
            throw std::runtime_error("Cannot restrict worker handles");
        auto command=L"\""+executable.wstring()+L"\" "+std::to_wstring(reinterpret_cast<uintptr_t>(mapping.value))+L" "+
            std::to_wstring(reinterpret_cast<uintptr_t>(request_ready.value))+L" "+std::to_wstring(reinterpret_cast<uintptr_t>(response_ready.value));
        STARTUPINFOEXW startup{}; startup.StartupInfo.cb=sizeof(startup); startup.lpAttributeList=attributes;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(executable.c_str(),command.data(),nullptr,nullptr,TRUE,
            CREATE_NO_WINDOW|CREATE_SUSPENDED|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&startup.StartupInfo,&pi))
            throw std::runtime_error("Cannot start worker executable");
        process.value=pi.hProcess;
        Handle thread(pi.hThread);
        if (!AssignProcessToJobObject(job.value,process.value) || ResumeThread(thread.value)==DWORD(-1)) {
            TerminateProcess(process.value,1); WaitForSingleObject(process.value,2000);
            throw std::runtime_error("Cannot contain reader worker process");
        }
    }
    void stop(bool graceful=false) noexcept {
        if (dead) return;
        dead=true;
        if (!process.value) return;
        if (graceful && WaitForSingleObject(process.value,0)==WAIT_TIMEOUT) {
            try { put(channel.value->request,{{"protocol",1},{"op","quit"}}); SetEvent(request_ready.value); } catch (...) {}
            if (WaitForSingleObject(process.value,200)==WAIT_OBJECT_0) return;
        }
        // Closing the job also handles a parent crash. Never terminate a DLL
        // thread in the tray process or wait indefinitely for driver cleanup.
        TerminateJobObject(job.value,1);
        WaitForSingleObject(process.value,2000);
    }
    ~Impl() { stop(true); }
    Json call(Json request, std::chrono::milliseconds timeout, const DiagnosticSink& sink,bool during_shutdown) {
        std::lock_guard<std::mutex> lock(mutex);
        const auto op=request.at("op").get<std::string>();
        try {
            if (dead) throw std::runtime_error("Reader worker has stopped");
            if (!during_shutdown && closing && closing->load()) throw std::runtime_error("Reader work cancelled during shutdown");
            request["protocol"]=1;
            // The private mapping and events avoid synchronous pipe writes:
            // even a worker that never reads requests cannot block this host.
            put(channel.value->request,request);
            if (!SetEvent(request_ready.value)) throw std::runtime_error("Reader worker request failed");
            if (sink) sink(label+L" PID "+std::to_wstring(GetProcessId(process.value))+L": "+wide(op)+L" started; timeout "+std::to_wstring(timeout.count())+L" ms.");
            const auto started=std::chrono::steady_clock::now();
            HANDLE waits[]={response_ready.value,process.value};
            for (;;) {
                if (!during_shutdown && closing && closing->load()) throw std::runtime_error("Reader work cancelled during shutdown");
                if (std::chrono::steady_clock::now()-started>=timeout) throw std::runtime_error("Reader worker timed out during "+op);
                const auto ready=WaitForMultipleObjects(2,waits,FALSE,20);
                if (ready==WAIT_OBJECT_0) {
                    auto result=get(channel.value->response);
                    if (result.at("protocol")!=1) throw std::runtime_error("Reader worker protocol mismatch");
                    if (sink) sink(label+L" "+wide(op)+L" completed.");
                    return result;
                }
                if (ready==WAIT_OBJECT_0+1) throw std::runtime_error("Reader worker exited unexpectedly");
                if (ready==WAIT_FAILED) throw std::runtime_error("Reader worker wait failed");
            }
        } catch (const std::exception& e) {
            stop();
            if (sink) sink(wide(e.what())+L"; worker stopped, result discarded.");
            throw;
        }
    }
};
WorkerProcess::WorkerProcess(const std::filesystem::path& executable,const std::atomic_bool* closing,std::wstring label):impl_(std::make_unique<Impl>(executable,closing,std::move(label))) {}
WorkerProcess::~WorkerProcess()=default;
Json WorkerProcess::call(Json request,std::chrono::milliseconds timeout,const DiagnosticSink& sink,bool during_shutdown) { return impl_->call(std::move(request),timeout,sink,during_shutdown); }
}
