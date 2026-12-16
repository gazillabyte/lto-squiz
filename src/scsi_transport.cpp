// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/scsi_transport.cpp
 * @brief Implement native Windows and Linux SCSI pass-through.
 * @details Uses exclusive Windows handles or Linux libsgutils2/advisory locking and rejects opcodes outside the read/positioning allowlist. CM writes require an independently enabled device and a dedicated valid 128-byte Squiz payload for attribute 0x1700; arbitrary Data-Out and tape-data writes remain prohibited. Returned transfer and sense lengths are bounded.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "scsi_device.h"
#include <squiz/application_data.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <winioctl.h>
#include <ntddscsi.h>
#else
#include <cerrno>
#include <scsi/sg_pt.h>
#include <sys/file.h>
#endif
namespace squiz::scsi {
namespace {
void validate(const Bytes& cdb,size_t count,unsigned timeout,bool movement,bool writing=false,bool updates=false){
    if(cdb.empty() || cdb.size()>16 || count>0xFFFFFF || !timeout || timeout>3600)
        throw std::runtime_error("Invalid SCSI transfer parameters");
    if(writing){
        if(cdb==Bytes({0x55,0x10,0,0,0,0,0,0,20,0}) && count==20 && movement)return;
        if(!updates || cdb.size()!=16 || cdb[0]!=0x8D || cdb[1]!=1 || count!=137)throw std::runtime_error("Invalid Squiz write command");return;
    }
    switch(cdb[0]){
    case 0x00:case 0x12:case 0x8C:case 0xB8:case 0x5A:case 0x4D:break;
    case 0x3C: // Only IBM live cartridge memory, data mode, offset zero.
        if(cdb.size()==10 && (cdb[2]==0x05 || cdb[2]==0x20) && count>=32 && count<=32768 &&
            cdb==Bytes({0x3C,2,cdb[2],0,0,0,0,uint8_t(count>>8),uint8_t(count),0}))break;
        throw std::runtime_error("Invalid cartridge memory READ BUFFER command");
    case 0x16:case 0x17:if(movement || updates)break;throw std::runtime_error("SCSI reservation was not enabled");
    case 0x1E:
        if(movement && count==0 && cdb==Bytes({0x1E,0,0,0,0,0}))break;
        throw std::runtime_error("Only ALLOW MEDIUM REMOVAL is permitted with movement access");
    case 0x1B:case 0xA5:if(movement)break;[[fallthrough]];
    default:throw std::runtime_error("SCSI command is outside the read/positioning allowlist");
    }
}
void validate_autoload(const Bytes& p){
    if(p.size()!=20 || std::any_of(p.begin(),p.begin()+8,[](uint8_t b){return b!=0;}) ||
        p[8]!=0x0A || p[9]!=0x0A || (p[13]&7)>1)
        throw std::runtime_error("Invalid MAM-only Control mode page");
}
#ifdef _WIN32
std::wstring wide(const std::string& value){
    const auto size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0);
    if(!size)throw std::runtime_error("Device path is not valid UTF-8");
    std::wstring out(size,0);MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),out.data(),size);return out;
}
class NativeDevice final:public Device {
    HANDLE handle_{INVALID_HANDLE_VALUE};
    SCSI_ADDRESS address_{};
    bool movement_{},updates_{};
public:
    NativeDevice(const std::string& path,bool movement,bool updates):movement_(movement),updates_(updates){
        handle_=CreateFileW(wide(path).c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
        if(handle_==INVALID_HANDLE_VALUE){
            const auto error=GetLastError();
            throw std::runtime_error("Cannot open "+path+" exclusively (Windows error "+std::to_string(error)+")"+
                (error==ERROR_ACCESS_DENIED?"; run from an elevated terminal and check tape-driver access permissions":""));
        }
        address_.Length=sizeof(address_);DWORD returned{};
        if(!DeviceIoControl(handle_,IOCTL_SCSI_GET_ADDRESS,nullptr,0,&address_,sizeof(address_),&returned,nullptr))address_={};
    }
    ~NativeDevice(){CloseHandle(handle_);}
    Reply execute(const Bytes& cdb,size_t allocation,unsigned timeout) override {return transfer(cdb,allocation,timeout,nullptr);}
    Reply select_mam_autoload(const Bytes& parameters,unsigned timeout) override {
        if(!movement_)throw std::runtime_error("MAM-only autoload requires movement permission");
        validate_autoload(parameters);
        return transfer({0x55,0x10,0,0,0,0,0,0,20,0},20,timeout,&parameters);
    }
    Reply write_squiz(const Bytes& payload,unsigned timeout,bool requested) override {
        if(!updates_ || !requested)throw std::runtime_error("CM programming was not explicitly enabled for this device");
        const auto parameters=squiz_write_parameter_list(payload);
        Bytes cdb(16,0);cdb[0]=0x8D;cdb[1]=1;cdb[13]=137;
        return transfer(cdb,parameters.size(),timeout,&parameters);
    }
private:
    Reply transfer(const Bytes& cdb,size_t allocation,unsigned timeout,const Bytes* outgoing) {
        validate(cdb,allocation,timeout,movement_,outgoing!=nullptr,updates_);
        struct Packet {SCSI_PASS_THROUGH_DIRECT pass;ULONG padding{};UCHAR sense[64]{};} packet{};
        auto* memory=allocation?VirtualAlloc(nullptr,allocation,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE):nullptr;
        if(allocation && !memory)throw std::runtime_error("Cannot allocate aligned SCSI transfer buffer");
        struct Release {void* memory;~Release(){if(memory)VirtualFree(memory,0,MEM_RELEASE);}} release{memory};
        packet.pass.Length=sizeof(SCSI_PASS_THROUGH_DIRECT);
        packet.pass.PathId=address_.PathId;packet.pass.TargetId=address_.TargetId;packet.pass.Lun=address_.Lun;
        packet.pass.CdbLength=static_cast<UCHAR>(cdb.size());
        packet.pass.SenseInfoLength=sizeof(packet.sense);
        packet.pass.DataIn=outgoing?SCSI_IOCTL_DATA_OUT:(allocation?SCSI_IOCTL_DATA_IN:SCSI_IOCTL_DATA_UNSPECIFIED);
        if(outgoing)std::memcpy(memory,outgoing->data(),outgoing->size());
        packet.pass.DataTransferLength=static_cast<ULONG>(allocation);
        packet.pass.TimeOutValue=timeout;
        packet.pass.DataBuffer=memory;
        packet.pass.SenseInfoOffset=offsetof(Packet,sense);
        std::copy(cdb.begin(),cdb.end(),packet.pass.Cdb);
        DWORD returned{};
        if(!DeviceIoControl(handle_,IOCTL_SCSI_PASS_THROUGH_DIRECT,&packet,sizeof(packet),&packet,sizeof(packet),&returned,nullptr))
            throw std::runtime_error("SCSI pass-through failed (Windows error "+std::to_string(GetLastError())+")");
        if(packet.pass.DataTransferLength>allocation || packet.pass.SenseInfoLength>sizeof(packet.sense))
            throw std::runtime_error("Driver returned invalid SCSI transfer lengths");
        Reply result;
        if(!outgoing && packet.pass.DataTransferLength){const auto* first=static_cast<const uint8_t*>(memory);result.data.assign(first,first+packet.pass.DataTransferLength);}
        result.sense.assign(packet.sense,packet.sense+packet.pass.SenseInfoLength);
        result.status=packet.pass.ScsiStatus;return result;
    }
};
#else
class NativeDevice final:public Device {
    int fd_{-1};
    bool movement_{},updates_{};
public:
    NativeDevice(const std::string& path,bool movement,bool updates):movement_(movement),updates_(updates){
        fd_=scsi_pt_open_device(path.c_str(),false,0);
        if(fd_<0)throw std::runtime_error("Cannot open SCSI device: "+std::string(std::strerror(-fd_)));
        if(flock(fd_,LOCK_EX|LOCK_NB)!=0){scsi_pt_close_device(fd_);fd_=-1;throw std::runtime_error("SCSI device is locked by another cooperating process");}
    }
    ~NativeDevice(){if(fd_>=0){flock(fd_,LOCK_UN);scsi_pt_close_device(fd_);}}
    Reply execute(const Bytes& cdb,size_t allocation,unsigned timeout) override {return transfer(cdb,allocation,timeout,nullptr);}
    Reply select_mam_autoload(const Bytes& parameters,unsigned timeout) override {
        if(!movement_)throw std::runtime_error("MAM-only autoload requires movement permission");
        validate_autoload(parameters);
        return transfer({0x55,0x10,0,0,0,0,0,0,20,0},20,timeout,&parameters);
    }
    Reply write_squiz(const Bytes& payload,unsigned timeout,bool requested) override {
        if(!updates_ || !requested)throw std::runtime_error("CM programming was not explicitly enabled for this device");
        const auto parameters=squiz_write_parameter_list(payload);
        Bytes cdb(16,0);cdb[0]=0x8D;cdb[1]=1;cdb[13]=137;
        return transfer(cdb,parameters.size(),timeout,&parameters);
    }
private:
    Reply transfer(const Bytes& cdb,size_t allocation,unsigned timeout,const Bytes* outgoing) {
        validate(cdb,allocation,timeout,movement_,outgoing!=nullptr,updates_);
        std::unique_ptr<sg_pt_base,decltype(&destruct_scsi_pt_obj)> pt(construct_scsi_pt_obj(),destruct_scsi_pt_obj);
        if(!pt)throw std::runtime_error("libsgutils2 could not allocate a command object");
        Reply result;result.data.resize(allocation);result.sense.resize(64);
        set_scsi_pt_cdb(pt.get(),cdb.data(),static_cast<int>(cdb.size()));
        set_scsi_pt_sense(pt.get(),result.sense.data(),static_cast<int>(result.sense.size()));
        if(outgoing)set_scsi_pt_data_out(pt.get(),outgoing->data(),static_cast<int>(outgoing->size()));
        else if(allocation)set_scsi_pt_data_in(pt.get(),result.data.data(),static_cast<int>(allocation));
        const auto rc=do_scsi_pt(pt.get(),fd_,static_cast<int>(timeout),0);
        if(rc || get_scsi_pt_os_err(pt.get()) || get_scsi_pt_transport_err(pt.get()))
            throw std::runtime_error("libsgutils2 SCSI transfer failed; inspect device permissions, connection and timeout");
        const auto residual=get_scsi_pt_resid(pt.get()),sense=get_scsi_pt_sense_len(pt.get());
        if(residual<0 || size_t(residual)>allocation || sense<0 || size_t(sense)>result.sense.size())
            throw std::runtime_error("libsgutils2 returned invalid transfer lengths");
        result.data.resize(outgoing?0:allocation-size_t(residual));result.sense.resize(size_t(sense));
        result.status=static_cast<uint8_t>(get_scsi_pt_status_response(pt.get()));return result;
    }
};
#endif
}
std::unique_ptr<Device> open_device(const std::string& path,bool allow_movement,bool allow_cm_updates){
    if(path.empty())throw std::runtime_error("Device path is required");
    return std::make_unique<NativeDevice>(path,allow_movement,allow_cm_updates);
}
}
