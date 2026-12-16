// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/scsi_device.cpp
 * @brief Define and implement injectable SCSI identification and library workflows.
 * @details Parses bounded inquiry, element-status and MAM responses, maintains owned reservations and validates changer/drive mappings. Movement rechecks occupancy and barcode identity, waits for asynchronous unload, and returns an owned cartridge before report delivery. An optional in-drive callback supports CM updates before unloading; uncertain movement is never blindly retried.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "scsi_device.h"
#include <algorithm>
#include <array>
#include <iomanip>
#include <set>
#include <sstream>
#include <thread>
#ifdef SQUIZ_SYSTEM_FNMATCH
#include <fnmatch.h>
#else
#include <glob.hpp>
#endif
namespace squiz::scsi {
namespace {
bool label_match(const std::string& barcode,const std::string& pattern){
#ifdef SQUIZ_SYSTEM_FNMATCH
    return ::fnmatch(pattern.c_str(),barcode.c_str(),0)==0;
#else
    return glob::fnmatch(barcode,pattern);
#endif
}
uint16_t u16(const Bytes& b,size_t p){return uint16_t((b.at(p)<<8)|b.at(p+1));}
uint32_t u24(const Bytes& b,size_t p){return (uint32_t(b.at(p))<<16)|(uint32_t(b.at(p+1))<<8)|b.at(p+2);}
uint32_t u32(const Bytes& b,size_t p){return (uint32_t(b.at(p))<<24)|u24(b,p+1);}
void put16(Bytes& b,size_t p,uint16_t v){b.at(p)=uint8_t(v>>8);b.at(p+1)=uint8_t(v);}
void put32(Bytes& b,size_t p,uint32_t v){for(size_t i=0;i<4;++i)b.at(p+i)=uint8_t(v>>(24-i*8));}
std::string ascii(const Bytes& b,size_t p,size_t n){
    if(p>b.size() || n>b.size()-p)throw std::runtime_error("Truncated SCSI text field");
    std::string s(b.begin()+p,b.begin()+p+n);
    while(!s.empty() && (s.back()==' ' || s.back()==0))s.pop_back();
    if(std::any_of(s.begin(),s.end(),[](unsigned char c){return c<32 || c>126;}))return {};
    return s;
}
Bytes request(Device& d,const Bytes& cdb,size_t count,unsigned timeout,bool retry_attention=true){
    for(int attempt=0;;++attempt){
        auto r=d.execute(cdb,count,timeout);
        if(r.status==0)return r.data;
        if(r.status==0x18)throw Error("SCSI reservation conflict: device is reserved by another initiator",decode_sense(r.sense));
        if(r.status==0x08)throw Error("SCSI device is busy; operation refused",decode_sense(r.sense));
        const auto sense=decode_sense(r.sense);
        if(retry_attention && sense.key==6 && attempt<2)continue;
        std::ostringstream message;
        message<<"SCSI opcode 0x"<<std::hex<<unsigned(cdb.at(0))<<" failed: status 0x"<<unsigned(r.status)
            <<", sense 0x"<<unsigned(sense.key)<<"/0x"<<unsigned(sense.asc)<<"/0x"<<unsigned(sense.ascq);
        throw Error(message.str(),sense);
    }
}
std::vector<Identifier> identifiers(const Bytes& b,size_t start,size_t end){
    std::vector<Identifier> ids;
    while(start<end){
        if(end-start<4)throw std::runtime_error("Truncated device identifier descriptor");
        const size_t n=b.at(start+3);
        if(n>end-start-4)throw std::runtime_error("Invalid device identifier length");
        if(n)ids.push_back({uint8_t(b[start]&15),uint8_t(b[start+1]&15),Bytes(b.begin()+start+4,b.begin()+start+4+n)});
        start+=4+n;
    }
    return ids;
}
const Element& element(const std::vector<Element>& items,uint16_t address,uint8_t type){
    const auto it=std::find_if(items.begin(),items.end(),[&](const auto& e){return e.address==address && e.type==type;});
    if(it==items.end())throw std::runtime_error("Requested library element was not reported");
    if(it->exception)throw std::runtime_error("Library element reports an exception");
    return *it;
}
void check_barcode(const Element& expected,const Element& actual){
    if(!expected.barcode.empty() && !actual.barcode.empty() && expected.barcode!=actual.barcode)
        throw std::runtime_error("Library barcode changed during operation; refusing further movement");
}
uint16_t return_slot(const std::vector<Element>& items,int preferred){
    const auto usable=[](const auto& e){return e.type==2 && !e.full && !e.exception && e.accessible;};
    const auto original=std::find_if(items.begin(),items.end(),[&](const auto& e){return e.address==preferred && usable(e);});
    if(original!=items.end())return original->address;
    const Element* free=nullptr;for(const auto& e:items)if(usable(e) && (!free || e.address<free->address))free=&e;
    if(!free)throw std::runtime_error("No empty accessible storage slot is available; no return move issued");
    return free->address;
}
}
Sense decode_sense(const Bytes& b){
    if(b.empty())return {};
    switch(b[0]&0x7F){
    case 0x70:case 0x71:if(b.size()>=14)return {uint8_t(b[2]&15),b[12],b[13]};break;
    case 0x72:case 0x73:if(b.size()>=4)return {uint8_t(b[1]&15),b[2],b[3]};break;
    }
    return {};
}
Inquiry inquiry(Device& device){
    auto data=request(device,{0x12,0,0,0,96,0},96,30);
    if(data.size()<36 || (data[0]&0xE0)!=0)throw std::runtime_error("Device did not return a connected SCSI peripheral");
    Inquiry result{ascii(data,8,8),ascii(data,16,16),ascii(data,32,4),{},uint8_t(data[0]&31),{}};
    for(uint8_t page:{uint8_t(0x80),uint8_t(0x83)}){
        try {
            auto header=request(device,{0x12,1,page,0,4,0},4,30);
            if(header.size()<4 || header[1]!=page)throw std::runtime_error("Invalid VPD header");
            const auto size=4+u16(header,2);
            if(size>255)continue; // Six-byte INQUIRY profile; no speculative truncation.
            auto value=request(device,{0x12,1,page,0,uint8_t(size),0},size,30);
            if(value.size()<size || value[1]!=page)throw std::runtime_error("Truncated VPD response");
            if(page==0x80)result.serial=ascii(value,4,size-4);
            else result.identifiers=identifiers(value,4,size);
        } catch(const Error& e){if(e.sense.key!=5)throw;}
    }
    return result;
}
void require_type(const Inquiry& info,uint8_t type){
    if(info.type!=type)throw std::runtime_error(type==1?"Device is not a sequential-access tape drive":"Device is not a medium changer");
}
void wait_ready(Device& device,unsigned timeout,const Cancelled& cancelled,const Pause& pause,bool library_insertion){
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(timeout);
    bool load_requested=false;
    for(;;){
        if(cancelled && cancelled())throw std::runtime_error("Scan cancelled");
        try{request(device,Bytes(6),0,10);return;}
        catch(const Error& e){
            if((e.sense.key!=2 && e.sense.key!=6) || (e.sense.key==2 && e.sense.asc==0x3A && !library_insertion))throw;
            if(library_insertion && !load_requested && e.sense.key==2 && e.sense.asc==4 && e.sense.ascq==2){
                load_requested=true;
                try{load(device,true,timeout);}
                catch(const Error& loading){if(loading.sense.key!=2 || loading.sense.asc!=0x3A)throw;}
            }
        }
        if(std::chrono::steady_clock::now()>=until)throw std::runtime_error(library_insertion?"Timed out waiting for library insertion/readiness; verify drive bay mapping and drive state":"Timed out waiting for tape drive readiness");
        if(pause)pause();else std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}
void load(Device& device,bool loading,unsigned timeout,const std::function<void(const std::string&)>& log){
    const Bytes command{0x1B,0,0,0,uint8_t(loading?1:0),0};
    try{request(device,command,0,timeout);return;}
    catch(const Error& e){if(loading || e.sense.key!=5 || e.sense.asc!=0x53 || e.sense.ascq!=2)throw;}
    if(log)log("Unload blocked: medium removal prevented (5/53/02); allowing removal on this host connection, then retrying unload once");
    // PREVENT=0 affects this I_T nexus only. Other initiators' locks remain effective.
    try{request(device,{0x1E,0,0,0,0,0},0,30,false);}
    catch(const Error& e){throw Error(std::string("Cannot allow medium removal; no return move issued: ")+e.what(),e.sense);}
    try{request(device,command,0,timeout,false);}
    catch(const Error& e){
        if(e.sense.key==5 && e.sense.asc==0x53 && e.sense.ascq==2)
            throw Error("Medium removal remains prevented after host unlock; another initiator may hold a lock. No return move issued",e.sense);
        throw;
    }
    if(log)log("Unload accepted after allowing medium removal; waiting for robot accessibility");
}
Bytes read_cm_buffer(Device& device,uint8_t id,size_t allocation){
    if((id!=5 && id!=0x20) || allocation<32 || allocation>32768)
        throw std::invalid_argument("Invalid IBM CM buffer or length");
    const Bytes cdb{0x3C,2,id,0,0,0,0,uint8_t(allocation>>8),uint8_t(allocation),0};
    // A unit attention may signal a media change between the prefix and image.
    auto bytes=request(device,cdb,allocation,60,false);
    if(bytes.size()!=allocation)throw std::runtime_error("Truncated IBM cartridge memory buffer");
    return bytes;
}
Bytes read_attributes(Device& device,uint8_t partition){
    // Some targets return an empty list for a header-only allocation. Start with
    // the conventional sg_read_attr buffer, then grow only if the header needs it.
    constexpr size_t initial_allocation=8192;
    Bytes cdb(16);cdb[0]=0x8C;cdb[7]=partition;put32(cdb,10,initial_allocation);
    auto data=request(device,cdb,initial_allocation,60);
    if(data.size()<4)throw std::runtime_error("Truncated READ ATTRIBUTE header");
    const auto bytes=u32(data,0);
    if(bytes>1024*1024-4)throw std::runtime_error("MAM response exceeds the supported allocation limit");
    if(data.size()<size_t(bytes)+4){
        put32(cdb,10,bytes+4);
        data=request(device,cdb,bytes+4,60);
    }
    if(data.size()<4 || u32(data,0)>bytes || data.size()<size_t(u32(data,0))+4)
        throw std::runtime_error("Truncated or changed READ ATTRIBUTE response");
    data.resize(size_t(u32(data,0))+4);return data;
}
std::vector<uint8_t> mam_partitions(Device& device){
    Bytes cdb(16);cdb[0]=0x8C;cdb[1]=3;put32(cdb,10,4);
    Bytes data;
    try{data=request(device,cdb,4,60);}
    catch(const Error& e){if(e.sense.key==5 && (e.sense.asc==0x20 || e.sense.asc==0x24))return {0};throw;}
    if(data.size()<4 || data[0]!=0 || data[1]!=2 || !data[3] || unsigned(data[2])+unsigned(data[3])>256)
        throw std::runtime_error("Invalid MAM partition list");
    std::vector<uint8_t> result;
    for(unsigned i=0;i<data[3];++i)result.push_back(static_cast<uint8_t>(unsigned(data[2])+i));
    return result;
}
Bytes read_attributes_for_scan(Device& device,unsigned timeout,const Log& log,const Cancelled& cancelled,bool library_insertion,const CartridgeReader& reader){
    try{wait_ready(device,timeout,cancelled,{},library_insertion);}
    catch(const Error& e){
        if(e.sense.key!=3)throw;
        if(log)log(std::string("Drive reports a medium error; attempting read-only MAM access: ")+e.what());
    }
    if(cancelled && cancelled())throw std::runtime_error("Scan cancelled before MAM read");
    report_header_load(device,log);
    return reader?reader(device):read_attributes(device);
}
TapeStatus tape_status(Device& device){
    const auto data=request(device,{0x4D,0,0x51,0,0,0,0,0x10,0,0},4096,30);
    if(data.size()<4 || data[0]!=0x11 || data[1]!=0 || size_t(u16(data,2))+4>data.size())
        throw std::runtime_error("Invalid DT device-status log page");
    const size_t end=size_t(u16(data,2))+4;
    for(size_t p=4;p<end;){
        if(end-p<4 || data[p+3]>end-p-4)throw std::runtime_error("Truncated DT status parameter");
        const size_t length=data[p+3];
        if(u16(data,p)==0){
            if(length!=4)throw std::runtime_error("Invalid VHF status descriptor");
            const auto a=data[p+4],b=data[p+5];
            return {bool(a&1),bool(b&0x80),bool(b&0x10),bool(b&4),bool(b&2),bool(a&0x20)};
        }
        p+=4+length;
    }
    throw std::runtime_error("Drive does not report VHF threading status");
}
void report_header_load(Device& device,const Log& log){
    if(!log)return;
    try{
        const auto s=tape_status(device);
        if(!s.valid || s.transition)log("Header load: unknown (drive status is not stable/valid)");
        else if(s.threaded)log("Header load: full load/threading observed; internal header reads are not separately observable");
        else log("Header load: unknown for prior activity; tape is currently unthreaded");
    }catch(const std::exception& e){log(std::string("Header load: unknown (status unavailable: ")+e.what()+")");}
}
namespace { class CmOnlyAccessUnavailable:public std::runtime_error {using std::runtime_error::runtime_error;}; }
Bytes read_attributes_cm_only(Device& device,unsigned timeout,const Log& log,const Cancelled& cancelled,const Pause& pause,const CartridgeReader& reader){
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(timeout);bool hold=false;
    for(;;){
        if(cancelled && cancelled())throw std::runtime_error("CM-only scan cancelled");
        const auto s=tape_status(device);
        if(s.valid && s.threaded){
            if(log)log("Header load: full load/threading observed; CM-only scan refused");
            throw CmOnlyAccessUnavailable("Drive/library threaded the tape despite CM-only mode");
        }
        if(s.valid && !s.transition && s.present){
            if(s.seated && s.mam_accessible){
                auto bytes=reader?reader(device):read_attributes(device);
                const auto after=tape_status(device);
                if(after.valid && after.threaded)throw CmOnlyAccessUnavailable("Drive threaded the tape during CM-only read");
                if(!after.valid || after.transition || after.threaded || !after.present || !after.seated || !after.mam_accessible)
                    throw std::runtime_error("CM-only state could not be confirmed after MAM read");
                if(log)log("Header load: not performed by this scan (CM-only mode; tape confirmed unthreaded before and after MAM read)");
                return bytes;
            }
            if(!hold && !s.seated){
                try{request(device,{0x1B,0,0,0,9,0},0,timeout);}
                catch(const Error& e){if(e.sense.key==5 && (e.sense.asc==0x20 || e.sense.asc==0x24))throw CmOnlyAccessUnavailable("Drive does not support HOLD seating");throw;}
                hold=true;
            }
        }
        if(std::chrono::steady_clock::now()>=until)throw std::runtime_error("Timed out waiting for unthreaded MAM access; no full-load fallback permitted");
        if(pause)pause();else std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}
namespace {
class CmOnlyUnsupported:public std::runtime_error {using std::runtime_error::runtime_error;};
Bytes control_page(Device& device,uint8_t pc){
    Bytes b;
    try{b=request(device,{0x5A,8,uint8_t((pc<<6)|0x0A),0,0,0,0,0,64,0},64,30);}
    catch(const Error& e){if(e.sense.key==5 && (e.sense.asc==0x20 || e.sense.asc==0x24))throw CmOnlyUnsupported(e.what());throw;}
    if(b.size()<20 || size_t(u16(b,0))+2>b.size() || u16(b,6)!=0 ||
        (b[8]&0x7F)!=0x0A || b[9]!=0x0A || u16(b,0)!=18)
        throw std::runtime_error("Unsupported or malformed Control mode page for CM-only loading");
    b.resize(20);std::fill(b.begin(),b.begin()+8,0);b[8]&=0x3F;return b;
}
void select_control(Device& device,const Bytes& p){
    const auto reply=device.select_mam_autoload(p,30);
    if(reply.status)throw Error("Could not set temporary MAM-only autoload mode",decode_sense(reply.sense));
}
class MamOnlySession {
    Device& device_;Log log_;Bytes original_;bool changed_{};
public:
    MamOnlySession(Device& d,const Log& log):device_(d),log_(log){
        TapeStatus state;
        try{state=tape_status(d);}
        catch(const Error& e){if(e.sense.key==5 && (e.sense.asc==0x20 || e.sense.asc==0x24))throw CmOnlyUnsupported(e.what());throw;}
        if(!state.valid || state.transition || state.present || state.threaded)
            throw std::runtime_error("CM-only loading requires a confirmed empty, idle drive");
        original_=control_page(d,0);
        if((original_[13]&7)>1)throw std::runtime_error("Unsupported initial autoload mode; no settings changed or tapes moved");
        if((original_[13]&7)!=1){
            const auto mask=control_page(d,1);
            if(!(mask[13]&1) || ((original_[13]&7)&~(mask[13]&7)))
                throw CmOnlyUnsupported("drive AUTOLOAD MODE is not changeable");
            auto desired=original_;desired[13]=uint8_t((desired[13]&~7)|1);
            changed_=true;
            try{select_control(d,desired);if(control_page(d,0)!=desired)throw std::runtime_error("Drive did not retain MAM-only autoload mode");}
            catch(...){try{restore();}catch(const std::exception& e){if(log_)log_(e.what());}throw std::runtime_error("Could not establish and verify temporary MAM-only mode; full-load fallback refused after a settings failure");}
        }
        if(log_)log_("CM-only autoload verified before insertion");
    }
    void restore(){if(changed_){select_control(device_,original_);if(control_page(device_,0)!=original_)throw std::runtime_error("Could not verify restoration of original drive autoload settings");changed_=false;if(log_)log_("Original drive autoload settings restored");}}
    ~MamOnlySession(){if(changed_)try{restore();}catch(const std::exception& e){try{if(log_)log_(std::string("ERROR: ")+e.what());}catch(...){}}}
};
}
Bytes read_attributes_with_policy(Device& device,unsigned timeout,bool allow_full_load,const Log& log,const Cancelled& cancelled,const CartridgeReader& reader){
    bool fallback=false;
    try{const auto s=tape_status(device);fallback=s.valid && s.threaded;}
    catch(const Error& e){if(e.sense.key!=5 || (e.sense.asc!=0x20 && e.sense.asc!=0x24))throw;fallback=true;}
    if(!fallback){
        try{return read_attributes_cm_only(device,timeout,log,cancelled,{},reader);}
        catch(const CmOnlyAccessUnavailable&){fallback=true;}
    }
    if(!allow_full_load)throw std::runtime_error("CM-only access unavailable; full header loading requires allow_full_load: true");
    if(log)log("Full header loading explicitly permitted; using normal drive readiness (mount history may change)");
    return read_attributes_for_scan(device,timeout,log,cancelled,true,reader);
}
std::vector<Element> parse_elements(const Bytes& data){
    if(data.size()<8)throw std::runtime_error("Truncated READ ELEMENT STATUS header");
    const size_t end=8+u24(data,5);
    if(end>data.size())throw std::runtime_error("Truncated READ ELEMENT STATUS descriptors");
    std::vector<Element> elements;std::set<uint16_t> addresses;
    for(size_t p=8;p<end;){
        if(end-p<8)throw std::runtime_error("Truncated element page header");
        const auto type=data[p];const auto flags=data[p+1];const size_t length=u16(data,p+2),bytes=u24(data,p+5);
        if(type<1 || type>4 || length<12 || bytes>end-p-8 || bytes%length)
            throw std::runtime_error("Invalid element descriptor bounds");
        const size_t page_end=p+8+bytes;
        for(size_t q=p+8;q<page_end;q+=length){
            Element e{u16(data,q),type,bool(data[q+2]&1),bool(data[q+2]&4),bool(data[q+2]&8),{}, {}};
            if(type==4 && (data[q+9]&0x80))e.source_element=u16(data,q+10);
            if(!addresses.insert(e.address).second)throw std::runtime_error("Duplicate library element address");
            size_t extra=12;
            if(flags&0x80){if(length<extra+36)throw std::runtime_error("Truncated primary volume tag");e.barcode=ascii(data,q+extra,32);extra+=36;}
            if(flags&0x40){if(length<extra+36)throw std::runtime_error("Truncated alternate volume tag");extra+=36;}
            if(type==4 && length>=extra+4){
                const auto n=data[q+extra+3];
                if(n>length-extra-4)throw std::runtime_error("Truncated data-transfer device identifier");
                if(n)e.identifiers=identifiers(data,q+extra,q+extra+4+n);
            }
            elements.push_back(std::move(e));
        }
        p=page_end;
    }
    if(elements.size()!=u16(data,2))throw std::runtime_error("Element count does not match inventory descriptors");
    return elements;
}
std::vector<Element> inventory(Device& changer,bool ids){
    Bytes cdb(12);cdb[0]=0xB8;cdb[1]=ids?4:0x10;cdb[4]=0xFF;cdb[5]=0xFF;cdb[6]=ids?1:0;cdb[9]=8;
    Bytes header;
    try{header=request(changer,cdb,8,60);}
    catch(const Error& e){
        if(ids || e.sense.key!=5)throw;
        cdb[1]=0; // Libraries without volume-tag support can still report occupancy.
        header=request(changer,cdb,8,60);
    }
    if(header.size()<8)throw std::runtime_error("Truncated inventory header");
    const auto size=u24(header,5)+8;
    if(size>0xFFFFFF)throw std::runtime_error("Inventory response is too large");
    cdb[7]=uint8_t(size>>16);cdb[8]=uint8_t(size>>8);cdb[9]=uint8_t(size);
    return parse_elements(request(changer,cdb,size,60));
}
bool matches(const Inquiry& drive,const Element& e){
    for(const auto& id:e.identifiers){
        if(id.code_set==2 && id.type==0 && !drive.serial.empty()){
            if(ascii(id.value,0,id.value.size())==drive.serial)return true;
        }
        for(const auto& own:drive.identifiers)
            if(id.code_set==own.code_set && id.type==own.type && id.value==own.value)return true;
    }
    return false;
}
bool drive_mapping_matches(Device& changer,const Inquiry& drive,uint16_t address){
    try{
        const auto ids=inventory(changer,true);
        const auto it=std::find_if(ids.begin(),ids.end(),[&](const auto& e){return e.type==4 && e.address==address;});
        // DVCID descriptors carry identifiers, not ordinary occupancy/exception state.
        return it!=ids.end() && matches(drive,*it);
    }catch(const Error& e){if(e.sense.key!=5)throw;return false;}
}
void move(Device& changer,uint16_t transport,uint16_t source,uint16_t destination,unsigned timeout){
    if(source==destination)throw std::runtime_error("Source and destination are identical");
    Bytes cdb(12);cdb[0]=0xA5;put16(cdb,2,transport);put16(cdb,4,source);put16(cdb,6,destination);
    request(changer,cdb,0,timeout,false); // Never blindly retry a physical move.
}
Reservation::Reservation(Device& device,const Log& log):device_(device),log_(log){
    request(device_,{0x16,0,0,0,0,0},0,30);held_=true;
}
void Reservation::release(){if(held_){request(device_,{0x17,0,0,0,0,0},0,30);held_=false;}}
Reservation::~Reservation(){
    if(held_)try{release();}
        catch(const std::exception& e){try{if(log_)log_(std::string("Could not release our SCSI reservation: ")+e.what());}catch(...){}}
}
bool return_startup_tape(Device& changer,Device& drive,const Inquiry& identity,
    const LibraryOptions& options,const Log& log,const Cancelled& cancelled){
    auto items=inventory(changer);const auto loaded=element(items,options.drive_element,4);
    if(!loaded.full)return false;
    if(!options.execute || !options.allow_startup_unload)
        throw std::runtime_error("Drive is occupied; startup unloading is not permitted (allow_startup_unload is false)");
    if(cancelled && cancelled())throw std::runtime_error("Scan cancelled before startup unload");
    if(!options.allow_unverified_mapping){
        if(!drive_mapping_matches(changer,identity,options.drive_element))throw std::runtime_error("Cannot verify occupied drive mapping; no tape unloaded");
    }
    auto destination=return_slot(items,loaded.source_element);
    std::vector<Element> robots;for(const auto& e:items)if(e.type==1 && !e.full && !e.exception)robots.push_back(e);
    uint16_t transport{};
    if(options.transport_element<0){if(robots.size()!=1)throw std::runtime_error("Cannot select robot for startup return");transport=robots.front().address;}
    else {transport=static_cast<uint16_t>(options.transport_element);if(element(items,transport,1).full)throw std::runtime_error("Robot is occupied");}
    // Readiness alone is not a lock. The live controller holds OS access and SCSI
    // reservations before reaching here; no reservation is cleared or preempted.
    try{request(drive,Bytes(6),0,10);}
    catch(const Error& e){
        if(e.sense.key==3){
            log(std::string("Startup tape reports a medium error; attempting its permitted return without reading or updating CM: ")+e.what());
        }else if(!(loaded.accessible && e.sense.key==2 && e.sense.asc==0x3A))throw;
    }
    items=inventory(changer);const auto& current=element(items,options.drive_element,4);
    if(!current.full || element(items,transport,1).full)
        throw std::runtime_error("Inventory changed before startup unload; no tape unloaded");
    check_barcode(loaded,current);
    destination=return_slot(items,destination);
    log("Returning startup tape to storage element "+std::to_string(destination)+
        (destination==loaded.source_element?" (original slot)":" (available slot)"));
    if(!current.accessible)load(drive,false,options.timeout,log);
    const auto wait=[&](const auto& ready,const char* error){
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(options.timeout);
        for(;;){auto state=inventory(changer);if(ready(state))return state;
            if(std::chrono::steady_clock::now()>=until)throw std::runtime_error(error);
            std::this_thread::sleep_for(std::chrono::milliseconds(250));}
    };
    items=wait([&](const auto& state){
        destination=return_slot(state,destination);
        const auto& e=element(state,options.drive_element,4);return e.full && e.accessible;
    },"Startup tape did not become robot-accessible; no return move issued");
    check_barcode(loaded,element(items,options.drive_element,4));
    if(element(items,transport,1).full)throw std::runtime_error("Robot became occupied; no return move issued");
    move(changer,transport,options.drive_element,destination,options.timeout);
    items=wait([&](const auto& state){return element(state,destination,2).full && !element(state,options.drive_element,4).full;},
        "Startup return completion is uncertain; no further tape moves permitted");
    check_barcode(loaded,element(items,destination,2));log("Startup tape placed in storage element "+std::to_string(destination));return true;
}
LibraryPlan plan_library(Device& changer,const Inquiry& drive,const LibraryOptions& options){
    barcode_matches("",options.barcode_filter); // Validate even when the library is empty.
    const auto items=inventory(changer);
    const auto& target=element(items,options.drive_element,4);
    if(target.full || !target.accessible)throw std::runtime_error("The selected library drive must be empty and robot-accessible");
    std::vector<Element> robots;
    for(const auto& e:items)if(e.type==1 && !e.exception && !e.full)robots.push_back(e);
    uint16_t robot{};
    if(options.transport_element<0){if(robots.size()!=1)throw std::runtime_error("Select a transport element explicitly");robot=robots[0].address;}
    else {robot=uint16_t(options.transport_element);const auto& e=element(items,robot,1);if(e.full)throw std::runtime_error("Robot is occupied");}
    const bool verified=drive_mapping_matches(changer,drive,options.drive_element);
    if(!verified && options.execute && !options.allow_unverified_mapping)
        throw std::runtime_error("Cannot verify drive path against the library element identifier; confirm the mapping with --allow-unverified-drive-mapping");
    LibraryPlan result{robot,options.drive_element,{},verified};
    std::set<uint16_t> selected(options.slots.begin(),options.slots.end());
    if(selected.size()!=options.slots.size())throw std::runtime_error("Duplicate requested storage slot");
    for(const auto& e:items)if(e.type==2 && (selected.empty() || selected.count(e.address))){
        if(!e.full){if(selected.count(e.address))throw std::runtime_error("A requested slot is empty");continue;}
        if(!barcode_matches(e.barcode,options.barcode_filter))continue;
        if(e.exception || !e.accessible)throw std::runtime_error("An occupied storage slot is unavailable");
        result.slots.push_back(e);
    }
    for(auto address:selected)if(std::none_of(result.slots.begin(),result.slots.end(),[&](const auto& e){return e.address==address;}))
        throw std::runtime_error("Requested storage slot was not found");
    std::sort(result.slots.begin(),result.slots.end(),[](const auto& a,const auto& b){return a.address<b.address;});
    return result;
}
bool barcode_matches(const std::string& barcode,const std::string& pattern){
    if(pattern.empty() || pattern.size()>256)throw std::runtime_error("Barcode filter must contain 1 to 256 characters");
    // Whole-pattern exclusion shorthand, including the requested !(CLN*)* form.
    // The upstream fnmatch implementation handles wildcard and bracket matching.
    if(pattern.rfind("!(",0)==0){
        const auto end=pattern.find(')',2);
        if(end==std::string::npos || (end+1!=pattern.size() && pattern.substr(end+1)!="*") ||
           pattern.find('(',2)!=std::string::npos)
            throw std::runtime_error("Use !(pattern) or !(pattern)* for a barcode exclusion");
        return !label_match(barcode,pattern.substr(2,end-2));
    }
    if(pattern.find('(')!=std::string::npos || pattern.find(')')!=std::string::npos)
        throw std::runtime_error("Nested or embedded extended barcode groups are not supported");
    return label_match(barcode,pattern);
}
LibraryResult scan_library(Device& changer,Device& drive,const LibraryPlan& plan,const LibraryOptions& options,
    const Scan& scan,const Log& log,const Cancelled& cancelled,const Loaded& process_loaded){
    if(!options.execute)throw std::runtime_error("Library plan requires --execute before moving media");
    std::unique_ptr<MamOnlySession> cm_session;
    bool cm_only=options.cm_only || !options.allow_full_load;
    if(cm_only){
        std::string unavailable;
        try{cm_session=std::make_unique<MamOnlySession>(drive,log);}
        catch(const CmOnlyUnsupported& e){unavailable=e.what();}
        if(!unavailable.empty()){
            if(!options.allow_full_load)throw std::runtime_error("CM-only loading unsupported: "+unavailable+"; set allow_full_load: true to permit full header loading. No tape moved");
            cm_only=false;
            if(log)log("CM-only access unavailable: "+unavailable+"; full header loading explicitly permitted by allow_full_load: true");
        }
    }
    LibraryResult result;
    const auto wait_inventory=[&](const auto& ready,const char* message){
        const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(options.timeout);
        for(;;){
            auto state=inventory(changer);if(ready(state))return state;
            if(std::chrono::steady_clock::now()>=until)throw std::runtime_error(message);
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    };
    for(const auto& slot:plan.slots){
        if(cancelled && cancelled())throw std::runtime_error("Library scan cancelled; no further media loaded");
        auto items=inventory(changer);
        const auto& source=element(items,slot.address,2);const auto& target=element(items,plan.drive,4);
        if(!source.full || !source.accessible || target.full || !target.accessible || element(items,plan.transport,1).full)
            throw std::runtime_error("Inventory changed before load; movement cancelled");
        check_barcode(slot,source);
        log("Loading storage element "+std::to_string(slot.address));
        move(changer,plan.transport,slot.address,plan.drive,options.timeout);
        items=wait_inventory([&](const auto& state){return !element(state,slot.address,2).full && element(state,plan.drive,4).full;},
            "Load completion is uncertain; inspect library before further movement");
        check_barcode(slot,element(items,plan.drive,4));
        const char* stage="CM/MAM read";
        Bytes attributes;std::exception_ptr failure;std::chrono::system_clock::time_point captured_at;
        try{attributes=cm_only?read_attributes_with_policy(drive,options.timeout,options.allow_full_load,log,cancelled,options.reader):
                read_attributes_for_scan(drive,options.timeout,log,cancelled,true,options.reader);
            if(cm_only && options.allow_full_load){const auto s=tape_status(drive);if(s.valid && s.threaded)cm_only=false;}
            captured_at=std::chrono::system_clock::now();
            if(process_loaded){stage="Loaded-tape processing (raw CM decoding / optional Squiz CM update)";process_loaded(slot,attributes,captured_at);}
            stage="CM-only state verification";
            if(cm_only){const auto s=tape_status(drive);
                if(!s.valid || s.transition || s.threaded || !s.seated || !s.present || !s.mam_accessible)
                    throw std::runtime_error("CM-only state was lost during partition collection or processing");}}
        catch(...){failure=std::current_exception();
            try{std::rethrow_exception(failure);}catch(const std::exception& e){log(std::string(stage)+" failed before return: "+e.what());}}
        // Even cancellation/read failure returns our cartridge to its origin.
        // Do not consult cancellation while restoring an owned, verified move.
        log("Returning cartridge to storage element "+std::to_string(slot.address));
        load(drive,false,options.timeout,log);
        uint16_t destination=slot.address;
        items=wait_inventory([&](const auto& state){
            destination=return_slot(state,destination);
            const auto& loaded=element(state,plan.drive,4);return loaded.full && loaded.accessible;
        },"Drive did not become robot-accessible after unload; no return move issued");
        const auto& loaded=element(items,plan.drive,4);
        if(element(items,destination,2).full || !loaded.full || !loaded.accessible)
            throw std::runtime_error("Cannot safely return cartridge; inspect drive and original slot");
        check_barcode(slot,loaded);
        if(destination!=slot.address)log("Original slot unavailable; returning cartridge to free storage element "+std::to_string(destination));
        move(changer,plan.transport,plan.drive,destination,options.timeout);
        items=wait_inventory([&](const auto& state){return element(state,destination,2).full && !element(state,plan.drive,4).full;},
            "Return completion is uncertain; no further media will be loaded");
        check_barcode(slot,element(items,destination,2));
        if(!failure){try{auto report_slot=slot;report_slot.return_element=destination;scan(report_slot,attributes,captured_at);++result.scanned;}catch(...){failure=std::current_exception();}}
        if(failure){
            ++result.failed;
            if(cm_only || !options.continue_on_error)std::rethrow_exception(failure);
            try{std::rethrow_exception(failure);}catch(const std::exception& e){log(std::string("Scan failed after cartridge was returned: ")+e.what());}
        }
    }
    if(cm_session)cm_session->restore();
    return result;
}
}
