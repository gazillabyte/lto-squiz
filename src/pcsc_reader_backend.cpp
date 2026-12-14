// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/pcsc_reader_backend.cpp
 * @brief Provide the common exclusive PC/SC reader backend.
 * @details Finds accepted readers and retains/restores a connection through the shared connection state machine. Driver callbacks handle raw RF operations; failures invalidate a faulted connection. Explicit programming remains a separate optional driver operation with diagnostics and no page/JSON interpretation in the DLL.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "reader_backend.h"
#include "reader_framework.h"
#include "reader_connection.h"
#include "cm_protocol.h"
#include "logging.h"
#include <winscard.h>
#include <algorithm>
#include <string>
#include <vector>
#include <array>
#include <sstream>
#include <stdexcept>
#include <iomanip>
#include <mutex>
namespace {
std::wstring connection_error(LONG status) {
    if (status == SCARD_E_SHARING_VIOLATION)
        return L"Reader access is busy or unavailable (SCARD_E_SHARING_VIOLATION, 0x8010000B). Another smart-card client or the reader driver may be holding access. Polling will retry automatically.";
    std::wostringstream message;
    message << L"Cannot open selected reader in direct mode: 0x" << std::hex << std::uppercase << static_cast<uint32_t>(status);
    return message.str();
}
template<class Call> LONG pcsc_call(squiz::Log& log, const wchar_t* name, Call call) {
    const auto started=GetTickCount64();
    const auto thread=std::to_wstring(GetCurrentThreadId());
    log.write(std::wstring(L"PC/SC begin ")+name+L"; thread "+thread);
    const LONG status=call();
    std::wostringstream result;
    result << L"PC/SC end " << name << L"; thread " << thread << L"; status 0x"
        << std::hex << std::uppercase << static_cast<uint32_t>(status) << std::dec
        << L"; elapsed " << GetTickCount64()-started << L" ms";
    log.write(result.str());
    return status;
}
squiz::ReaderConnection connection;
bool transport_faulted{};
squiz::Bytes exchange(SCARDHANDLE handle,const squiz::Bytes& request,squiz::Log& log,bool verbose) {
    if (transport_faulted) throw std::runtime_error("Reader transport already failed; no more commands sent");
    std::wostringstream label;
    label << L"SCardControl(session; handle 0x" << std::hex << handle << L"; command" << std::uppercase << std::setfill(L'0');
    for (size_t i=0;i<std::min<size_t>(request.size(),7);++i) label << L' ' << std::setw(2) << unsigned(request[i]);
    label << L"; bytes " << std::dec << request.size() << L")";
    const auto name=label.str();
    std::array<uint8_t,300> response{}; DWORD count{};
    const auto status=pcsc_call(log,name.c_str(),[&] { return SCardControl(handle,SCARD_CTL_CODE(3500),
        request.data(),static_cast<DWORD>(request.size()),response.data(),static_cast<DWORD>(response.size()),&count); });
    if (status!=SCARD_S_SUCCESS || !count || count>response.size()) {
        transport_faulted=true; connection.invalidate();
        log.write(L"Reader transport failed or returned an empty/invalid response; suppressing further commands on this handle.");
        throw std::runtime_error("Reader control transfer failed; connection invalidated");
    }
    squiz::Bytes bytes(response.begin(),response.begin()+count);
    if (verbose) {
        const auto hex=[](const squiz::Bytes& data) {
            std::wostringstream out; out << std::hex << std::uppercase << std::setfill(L'0');
            for (auto byte:data) out << std::setw(2) << unsigned(byte) << L' '; return out.str();
        };
        log.write(L"CM APDU TX: "+hex(request)+L" RX: "+hex(bytes));
    }
    return bytes;
}
squiz::ReaderConnectionApi connection_api(squiz::Log& log,bool verbose=false) {
    squiz::ReaderConnectionApi api;
    api.establish=[&log](SCARDCONTEXT* context) {
        return pcsc_call(log,L"SCardEstablishContext(session)",[&] { return SCardEstablishContext(SCARD_SCOPE_USER,nullptr,nullptr,context); });
    };
    api.identity=[&log](SCARDCONTEXT context,const std::wstring& reader,std::wstring& instance) {
        DWORD size{};
        auto status=pcsc_call(log,L"SCardGetReaderDeviceInstanceId(session,size)",[&] {return SCardGetReaderDeviceInstanceIdW(context,reader.c_str(),nullptr,&size);});
        if (status!=SCARD_S_SUCCESS) return status;
        if (!size || size>32768) return LONG(SCARD_E_READER_UNAVAILABLE);
        std::vector<wchar_t> value(size);
        status=pcsc_call(log,L"SCardGetReaderDeviceInstanceId(session,data)",[&] {return SCardGetReaderDeviceInstanceIdW(context,reader.c_str(),value.data(),&size);});
        if (status==SCARD_S_SUCCESS) {
            const auto end=std::find(value.begin(),value.end(),L'\0');
            if (end==value.end()) return LONG(SCARD_E_READER_UNAVAILABLE);
            instance.assign(value.begin(),end);
        }
        return status;
    };
    api.accepts=[](const std::wstring& instance) { return squiz::reader_driver().accepts(instance); };
    api.connect=[&log](SCARDCONTEXT context,const std::wstring& reader,SCARDHANDLE* handle) {
        DWORD protocol{};
        const auto status=pcsc_call(log,L"SCardConnect(session,DIRECT)",[&] {return SCardConnectW(context,reader.c_str(),SCARD_SHARE_DIRECT,0,handle,&protocol);});
        if (status==SCARD_S_SUCCESS) {
            transport_faulted=false;
            log.write(L"Opened retained PC/SC reader session for "+reader+L"; it will be explicitly released before DLL unload.");
        }
        return status;
    };
    api.prepare=[&log,verbose](SCARDHANDLE handle,squiz::Bytes& saved) {
        if (const auto begin=squiz::reader_driver().begin_session) {
            log.write(L"Suspending firmware auto polling for this reader session.");
            begin([&](const auto& request) {return exchange(handle,request,log,verbose);},saved);
        }
    };
    api.restore=[&log](SCARDHANDLE handle,const squiz::Bytes& saved) {
        if (const auto end=squiz::reader_driver().end_session) {
            log.write(L"Restoring firmware auto polling before releasing reader session.");
            try { end([&](const auto& request) {return exchange(handle,request,log,false);},saved); }
            catch (...) { log.write(L"Failed to restore reader firmware polling; closing PC/SC handles anyway."); throw; }
        }
    };
    api.disconnect=[&log](SCARDHANDLE handle) { pcsc_call(log,L"SCardDisconnect(session)",[&] {return SCardDisconnect(handle,SCARD_LEAVE_CARD);}); };
    api.release=[&log](SCARDCONTEXT context) { pcsc_call(log,L"SCardReleaseContext(session)",[&] {return SCardReleaseContext(context);}); };
    return api;
}
}
namespace squiz {
namespace {
class PcscBackend final : public ReaderBackend {
public:
    ReaderMatch find(Log& log) override {
        SCARDCONTEXT context{};
        const auto established=pcsc_call(log,L"SCardEstablishContext(check)",[&] { return SCardEstablishContext(SCARD_SCOPE_USER,nullptr,nullptr,&context); });
        if (established!=SCARD_S_SUCCESS) return {established==SCARD_E_NO_SERVICE?0:-1,{}};
        struct Release { SCARDCONTEXT context; ~Release() { SCardReleaseContext(context); } } release{context};
        DWORD count{}; auto status=SCardListReadersW(context,nullptr,nullptr,&count);
        if (status==SCARD_E_NO_READERS_AVAILABLE) return {};
        if (status!=SCARD_S_SUCCESS || count>65536) return {-1,{}};
        std::vector<wchar_t> readers(count);
        if (SCardListReadersW(context,nullptr,readers.data(),&count)!=SCARD_S_SUCCESS) return {-1,{}};
        for (const auto* reader=readers.data();*reader;reader+=wcslen(reader)+1) {
            DWORD size{};
            if (SCardGetReaderDeviceInstanceIdW(context,reader,nullptr,&size)!=SCARD_S_SUCCESS || size>32768) continue;
            std::vector<wchar_t> id(size);
            if (SCardGetReaderDeviceInstanceIdW(context,reader,id.data(),&size)==SCARD_S_SUCCESS && reader_driver().accepts(id.data())) return {1,reader};
        }
        return {};
    }
    CmProbeResult probe(const std::wstring& reader,Log& log) override {
        const auto api=connection_api(log,true);
        try {
            const auto status=connection.ensure(reader,api);
            if (status!=SCARD_S_SUCCESS) return {-1,connection_error(status)};
            const auto result=reader_driver().probe([&](const auto& request) { return exchange(connection.handle(),request,log,true); });
            if (transport_faulted) connection.close(api);
            return result;
        } catch (...) { connection.close(api); throw; }
    }
    RawCmResult read(const std::wstring& reader,const std::array<uint8_t,4>& expected,Log& log) override {
        const auto api=connection_api(log);
        try {
            const auto status=connection.ensure(reader,api);
            if (status!=SCARD_S_SUCCESS) return {-1,connection_error(status),{}};
            const auto result=reader_driver().read([&](const auto& request) { return exchange(connection.handle(),request,log,false); },expected);
            if (transport_faulted) connection.close(api);
            return result;
        } catch (...) { connection.close(api); throw; }
    }
    RawCmResult write(const std::wstring& reader,const std::array<uint8_t,4>& expected,
        const Bytes& before,const Bytes& after,const std::vector<uint16_t>& blocks,Log& log) override {
        if(!reader_driver().write)return {-1,L"This reader does not support CM programming.",{}};
        const auto api=connection_api(log);
        try {
            const auto status=connection.ensure(reader,api);
            if(status!=SCARD_S_SUCCESS)return {-1,connection_error(status),{}};
            const auto result=reader_driver().write([&](const auto& request){return exchange(connection.handle(),request,log,false);},expected,before,after,blocks);
            if(transport_faulted)connection.close(api);
            return result;
        } catch(...) {connection.close(api);throw;}
    }
    void close(Log& log) override { connection.close(connection_api(log)); }
};
}
ReaderBackend& reader_backend() { static PcscBackend backend; return backend; }
}
