// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/veritape_reader_backend.cpp
 * @brief Discover and operate VeriTape-compatible serial readers.
 * @details Enumerates candidate COM devices, performs bounded protocol identification and retains the matched session. Full reads use the shared VeriTape frame decoder and recheck identity; reader close releases the port. Cartridge programming is unsupported by this backend and must not be inferred from successful reads.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <initguid.h>
#include "reader_backend.h"
#include "veritape_protocol.h"
#include <windows.h>
#include <setupapi.h>
#include <devguid.h>
#include <devpkey.h>
#include <algorithm>
#include <regex>
#include <stdexcept>
#include <sstream>
#include <iomanip>
namespace squiz {
namespace {
std::wstring diagnostic(const std::exception& e) { const std::string text=e.what();return {text.begin(),text.end()}; }
std::runtime_error serial_error(const char* operation) { return std::runtime_error(std::string(operation)+"; Windows error "+std::to_string(GetLastError())); }
std::wstring upper(std::wstring text) { for (auto& c:text) if (c>=L'a' && c<=L'z') c-=L'a'-L'A';return text; }
std::vector<std::wstring> ports() {
    const auto devices=SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS,nullptr,nullptr,DIGCF_PRESENT);
    if (devices==INVALID_HANDLE_VALUE) throw serial_error("Cannot enumerate serial devices");
    struct Release { HDEVINFO value; ~Release(){SetupDiDestroyDeviceInfoList(value);} } release{devices};
    std::vector<std::wstring> result;
    for (DWORD i=0;;++i) {
        SP_DEVINFO_DATA device{};device.cbSize=sizeof(device);
        if (!SetupDiEnumDeviceInfo(devices,i,&device)) {if(GetLastError()==ERROR_NO_MORE_ITEMS)break;throw serial_error("Cannot enumerate serial port");}
        wchar_t instance[4096]{};
        if (!SetupDiGetDeviceInstanceIdW(devices,&device,instance,4096,nullptr)) continue;
        if (upper(instance).find(L"VID_04D8&PID_000A")==std::wstring::npos) continue;
        wchar_t description[512]{};DEVPROPTYPE type{};
        if (!SetupDiGetDevicePropertyW(devices,&device,&DEVPKEY_Device_BusReportedDeviceDesc,&type,reinterpret_cast<PBYTE>(description),sizeof(description),nullptr,0) || type!=DEVPROP_TYPE_STRING) continue;
        if (upper(description).find(L"VERITAPE")==std::wstring::npos) continue;
        const auto key=SetupDiOpenDevRegKey(devices,&device,DICS_FLAG_GLOBAL,0,DIREG_DEV,KEY_READ);
        if (key==INVALID_HANDLE_VALUE) continue;
        wchar_t name[64]{};DWORD bytes=sizeof(name),reg_type{};
        const auto status=RegQueryValueExW(key,L"PortName",nullptr,&reg_type,reinterpret_cast<LPBYTE>(name),&bytes);RegCloseKey(key);
        if (status==ERROR_SUCCESS && reg_type==REG_SZ && std::regex_match(name,std::wregex(L"COM[1-9][0-9]{0,8}"))) result.emplace_back(name);
    }
    std::sort(result.begin(),result.end());return result;
}
class Serial {
    HANDLE handle_=INVALID_HANDLE_VALUE;
    std::wstring port_;
    bool extended_supported_{};
    [[noreturn]] void fail(const char* text) { const auto error=serial_error(text); close();throw error; }
    void write(const Bytes& request) {
        DWORD count{};
        if (!WriteFile(handle_,request.data(),static_cast<DWORD>(request.size()),&count,nullptr) || count!=request.size()) fail("VeriTape serial write failed");
    }
    void read_to(Bytes& bytes,size_t count,ULONGLONG deadline) {
        while (bytes.size()<count) {
            if (GetTickCount64()>=deadline) { close();throw std::runtime_error("VeriTape serial response timed out"); }
            uint8_t buffer[260]{};DWORD received{};
            const auto remaining=static_cast<DWORD>(std::min<size_t>(sizeof(buffer),count-bytes.size()));
            if (!ReadFile(handle_,buffer,remaining,&received,nullptr)) fail("VeriTape serial read failed");
            bytes.insert(bytes.end(),buffer,buffer+received);
        }
    }
public:
    // Resources are explicitly released by close_reader(), outside loader lock.
    bool open() const {return handle_!=INVALID_HANDLE_VALUE;}
    void close() {if(open()){CloseHandle(handle_);handle_=INVALID_HANDLE_VALUE;}port_.clear();}
    void connect(const std::wstring& port) {
        close();handle_=CreateFileW((LR"(\\.\)"+port).c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
        if (!open()) throw serial_error("Cannot open VeriTape COM port");
        DCB dcb{};dcb.DCBlength=sizeof(dcb);
        if (!GetCommState(handle_,&dcb)) fail("Cannot get VeriTape serial settings");
        dcb.BaudRate=4800;dcb.ByteSize=8;dcb.Parity=NOPARITY;dcb.StopBits=ONESTOPBIT;dcb.fBinary=TRUE;dcb.fParity=FALSE;
        dcb.fOutxCtsFlow=FALSE;dcb.fOutxDsrFlow=FALSE;dcb.fDtrControl=DTR_CONTROL_DISABLE;dcb.fRtsControl=RTS_CONTROL_DISABLE;dcb.fOutX=FALSE;dcb.fInX=FALSE;dcb.fAbortOnError=FALSE;
        if (!SetCommState(handle_,&dcb)) fail("Cannot set VeriTape serial settings");
        COMMTIMEOUTS timeouts{};timeouts.ReadIntervalTimeout=MAXDWORD;timeouts.ReadTotalTimeoutConstant=200;timeouts.WriteTotalTimeoutConstant=500;
        if (!SetCommTimeouts(handle_,&timeouts)) fail("Cannot set VeriTape serial timeouts");
        PurgeComm(handle_,PURGE_RXCLEAR|PURGE_TXCLEAR);port_=port;
    }
    std::wstring identify() {
        write({0x1B});Bytes response;const auto deadline=GetTickCount64()+1200;
        while(response.size()<128 && (response.empty() || response.back()!=0)) read_to(response,response.size()+1,deadline);
        const std::string text(response.begin(),response.end());std::smatch match;
        if (!std::regex_search(text,match,std::regex("^CMR Version (7\\.[0-9]{1,2}\\.[0-9]{1,3})[\\r\\n]"))) throw std::runtime_error("Not a supported VeriTape CMR 7.x identification response");
        const auto version=match[1].str();
        extended_supported_=std::stoi(version.substr(2))>=7;
        return {version.begin(),version.end()};
    }
    bool extended_supported() const {return extended_supported_;}
    Bytes exchange(const Bytes& request,Log& log) {
        if (!open()) throw std::runtime_error("VeriTape port is closed");
        const auto op=request.empty()?0:request[0];
        const bool allowed=((op==0x81 || op==0x90 || op==0x92) && request.size()==3) || (op==0x82 && request.size()==4) || (op==0x83 && request.size()==5);
        if (!allowed) throw std::runtime_error("VeriTape command is outside the read-only allowlist");
        try {
            const auto start=GetTickCount64(),deadline=start+2000;write(request);
            Bytes response;read_to(response,1,deadline);read_to(response,veritape_response_size(response),deadline);
            if (response[0]==0xEE) read_to(response,veritape_response_size(response),deadline);
            std::wostringstream line;line<<L"VeriTape "<<port_<<L" command 0x"<<std::hex<<unsigned(op)<<std::dec;
            if(op==0x82 || op==0x83) line<<L"; block "<<unsigned(request[1]|(op==0x83?request[2]<<8:0));
            line<<L"; received "<<response.size()<<L" bytes; "<<GetTickCount64()-start<<L" ms";log.write(line.str());
            return response;
        } catch (...) {close();throw;}
    }
};
class VeritapeBackend final : public ReaderBackend {
    Serial serial_;
    std::wstring name_,port_;
    void ensure(const std::wstring& name,Log& log) {
        if (name!=name_ || port_.empty()) throw std::runtime_error("Unknown selected VeriTape reader");
        if (serial_.open()) return;
        const auto candidates=ports();if (std::find(candidates.begin(),candidates.end(),port_)==candidates.end()) throw std::runtime_error("Selected VeriTape COM port is no longer present");
        try {serial_.connect(port_);const auto version=serial_.identify();log.write(L"Opened VeriTape "+port_+L"; CMR "+version);}catch(...){serial_.close();throw;}
    }
public:
    ReaderMatch find(Log& log) override {
        close(log);bool failed=false;const auto deadline=GetTickCount64()+7500;
        for (const auto& port:ports()) {
            if (GetTickCount64()>deadline) break;
            log.write(L"Checking VeriTape USB candidate "+port);
            Serial candidate;struct Close {Serial& serial;~Close(){serial.close();}} cleanup{candidate};
            try {
                candidate.connect(port);const auto version=candidate.identify();
                port_=port;name_=L"VeriTape "+port+L" (CMR "+version+L")";
                log.write(L"VeriTape firmware handshake confirmed: "+name_);return {1,name_};
            } catch(const std::exception& e) {failed=true;log.write(L"VeriTape candidate "+port+L": "+diagnostic(e));}
        }
        return {failed?-1:0,{}};
    }
    CmProbeResult probe(const std::wstring& name,Log& log) override {
        try {ensure(name,log);auto result=probe_veritape([&](const auto& request){return serial_.exchange(request,log);});if(result.status<0)serial_.close();return result;}
        catch(const std::exception& e){serial_.close();return {-1,diagnostic(e)};}
    }
    RawCmResult read(const std::wstring& name,const std::array<uint8_t,4>& expected,Log& log) override {
        try {ensure(name,log);auto result=read_veritape([&](const auto& request){return serial_.exchange(request,log);},expected,serial_.extended_supported());if(result.status<0)serial_.close();return result;}
        catch(const std::exception& e){serial_.close();return {-1,diagnostic(e),{}};}
    }
    void close(Log&) override {serial_.close();name_.clear();port_.clear();}
};
}
ReaderBackend& reader_backend() { static VeritapeBackend backend;return backend; }
}
