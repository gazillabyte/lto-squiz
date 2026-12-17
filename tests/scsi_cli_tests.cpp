// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/scsi_cli_tests.cpp
 * @brief Validate scsi cli tests with isolated fixtures.
 * @details Injects tape/changer state machines to test MAM allocation, identity mapping, load/read/update-hook/return ordering, error cleanup, relocation and report delivery after safe return. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
// Synthetic SCSI replies only. No hardware or captured cartridge data.
#include "cli_report.h"
#include "cm_page_fixtures.h"
#include "json_upload.h"
#include <squiz/application_data.hpp>
#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
using namespace squiz;
using namespace squiz::scsi;
namespace {
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
template<class F> void rejects(F operation,const char* why){bool threw=false;try{operation();}catch(...){threw=true;}check(threw,why);}
void be16(Bytes& b,size_t p,size_t v){b.at(p)=uint8_t(v>>8);b.at(p+1)=uint8_t(v);}
void be24(Bytes& b,size_t p,size_t v){b.at(p)=uint8_t(v>>16);be16(b,p+1,v);}
void be32(Bytes& b,size_t p,size_t v){b.at(p)=uint8_t(v>>24);be24(b,p+1,v);}
Reply failure(uint8_t key,uint8_t asc=0x20,uint8_t ascq=0){return {{},{0x72,key,asc,ascq},2};}
Bytes padded(const std::string& value,size_t n){Bytes b(n,' ');std::copy(value.begin(),value.end(),b.begin());return b;}
MamAttributes attrs(){
    Bytes count(8);count.back()=5;
    return {{0x0400,{1,padded("TEST",8)}},{0x0401,{1,padded("SERIAL0001",32)}},
        {0x0405,{0,{0x5A}}},{0x0406,{1,padded("20260101",8)}},{0x0003,{0,count}},
        {0x0800,{1,padded("TEST",8)}},{0x0801,{1,padded("LTFS",32)}},{0x080B,{1,padded("2.4.0",16)}}};
}
Bytes mam(){
    Bytes b(4);
    for(const auto& [id,a]:attrs()){
        const auto p=b.size();b.resize(p+5);be16(b,p,id);b[p+2]=a.format;be16(b,p+3,a.bytes.size());b.insert(b.end(),a.bytes.begin(),a.bytes.end());
    }
    be32(b,0,b.size()-4);return b;
}
struct State {
    std::map<uint16_t,bool> slots{{10,true},{20,true}};
    std::map<uint16_t,uint16_t> identities{{10,10},{20,20}};
    int loaded{-1},loaded_source{-1},moves{},loads{},unloads{},pending_return_polls{},reservations{},releases{},attribute_reads{};
    int insertion_polls{},allow_calls{},unload_attempts{};bool needs_load{},allow_fails{},lock_persists{};
    uint8_t ready_sense{};
    bool accessible=true,fail_read{},fail_move{},occupied_return{},changed_barcode{},no_volume_tags{},delayed_unload{},
        source_valid=true,busy{},reservation_conflict{},removal_prevented{};
};
class Tape:public Device {
public:
    State& state;explicit Tape(State& value):state(value){}
    Reply execute(const Bytes& cdb,size_t allocation,unsigned) override {
        if(cdb[0]==0x16){if(state.reservation_conflict)return {{},{},0x18};++state.reservations;return {};}
        if(cdb[0]==0x17){++state.releases;return {};}
        if(cdb[0]==0x00 && state.insertion_polls>0){--state.insertion_polls;return failure(2,0x3A);}
        if(cdb[0]==0x00 && state.needs_load)return failure(2,4,2);
        if(cdb[0]==0x00)return state.busy?Reply{{},{},0x08}:state.ready_sense?failure(state.ready_sense,0x11):Reply{};
        if(cdb[0]==0x1E){
            check(cdb==Bytes({0x1E,0,0,0,0,0}) && allocation==0,"Unexpected removal-control command");
            ++state.allow_calls;if(state.allow_fails)return failure(5,0x20);
            if(!state.lock_persists)state.removal_prevented=false;return {};
        }
        if(cdb[0]==0x1B && cdb[4]==0){++state.unload_attempts;if(state.removal_prevented)return failure(5,0x53,2);}
        if(cdb[0]==0x1B){check(cdb.size()==6 && cdb[1]==0 && cdb[2]==0 && cdb[3]==0 && cdb[4]<=1,"Unexpected load/unload command");if(cdb[4]){++state.loads;state.needs_load=false;state.accessible=false;}else{++state.unloads;state.accessible=!state.delayed_unload;if(state.delayed_unload)state.pending_return_polls=2;}return {};}
        if(cdb[0]==0x8C){
            ++state.attribute_reads;
            check(cdb.size()==16 && cdb[1]==0 && cdb[7]==0 && cdb[8]==0 && cdb[9]==0,"Wrong READ ATTRIBUTE CDB");
            if(state.fail_read)return failure(3,0x11);
            if(state.occupied_return){state.slots[uint16_t(state.loaded)]=true;state.identities[uint16_t(state.loaded)]=999;}
            auto b=mam();b.resize(std::min(allocation,b.size()));return {b,{},0};
        }
        throw std::runtime_error("Unexpected tape opcode");
    }
};
Bytes inventory_data(const State& s,bool ids,bool volume_tags=true){
    Bytes all(8);size_t count{};
    const auto page=[&](uint8_t type,const std::vector<uint16_t>& addresses){
        const size_t length=ids?23:(volume_tags?48:12),start=all.size();all.resize(start+8);
        all[start]=type;all[start+1]=ids?0:(volume_tags?0x80:0);be16(all,start+2,length);be24(all,start+5,length*addresses.size());
        for(auto address:addresses){
            const auto p=all.size();all.resize(p+length);be16(all,p,address);
            bool full=type==2?s.slots.at(address):(type==4 && s.loaded>=0);
            all[p+2]=uint8_t((full?1:0)|((type!=4 || s.accessible)?8:0));
            if(type==4 && full && s.source_valid){all[p+9]=0x80;be16(all,p+10,size_t(s.loaded_source<0?s.loaded:s.loaded_source));}
            if(ids){all[p+12]=2;all[p+13]=0;all[p+15]=7;const auto serial=padded("DRIVE01",7);std::copy(serial.begin(),serial.end(),all.begin()+p+16);}
            else if(volume_tags){
                auto code=full?"TAPE"+std::to_string(type==4?s.loaded:s.identities.at(address))+"L6":std::string{};
                if(s.changed_barcode && type==2 && address==10)code="DIFFERENT";
                const auto tag=padded(code,32);std::copy(tag.begin(),tag.end(),all.begin()+p+12);
            }
            ++count;
        }
    };
    if(!ids){std::vector<uint16_t> storage;for(const auto& entry:s.slots)storage.push_back(entry.first);page(1,{0});page(2,storage);}page(4,{100});
    be16(all,2,count);be24(all,5,all.size()-8);return all;
}
class Changer:public Device {
public:
    State& state;explicit Changer(State& value):state(value){}
    Reply execute(const Bytes& cdb,size_t allocation,unsigned) override {
        if(cdb[0]==0x16){if(state.reservation_conflict)return {{},{},0x18};++state.reservations;return {};}
        if(cdb[0]==0x17){++state.releases;return {};}
        if(cdb[0]==0xB8){
            if(allocation>8 && state.pending_return_polls && --state.pending_return_polls==0)state.accessible=true;
            check(cdb.size()==12 && cdb[4]==255 && cdb[5]==255,"Wrong inventory CDB");
            const bool ids=cdb[6]==1;
            if(state.no_volume_tags && cdb[1]==0x10)return failure(5);
            check(cdb[1]==(ids?4:(state.no_volume_tags?0:0x10)),"DVCID and volume-tag request flags are wrong");
            auto data=inventory_data(state,ids,!state.no_volume_tags);data.resize(std::min(allocation,data.size()));return {data,{},0};
        }
        if(cdb[0]==0xA5){
            ++state.moves;if(state.fail_move)return failure(6);
            check(cdb.size()==12 && cdb[2]==0 && cdb[3]==0 && cdb[10]==0,"Unexpected MOVE MEDIUM flags");
            const auto from=uint16_t((cdb[4]<<8)|cdb[5]),to=uint16_t((cdb[6]<<8)|cdb[7]);
            if(to==100){check(state.loaded<0 && state.slots[from],"Drive occupied or source empty");state.loaded=state.identities.at(from);state.loaded_source=from;state.slots[from]=false;state.accessible=false;}
            else {check(from==100 && state.loaded>=0 && !state.slots[to] && state.accessible,"Unsafe return move");state.identities[to]=static_cast<uint16_t>(state.loaded);state.slots[to]=true;state.loaded=-1;state.loaded_source=-1;}
            return {};
        }
        throw std::runtime_error("Unexpected changer opcode");
    }
};
Inquiry drive_info(){return {"TEST","TAPE DRIVE","0001","DRIVE01",1,{}};}
LibraryOptions options(){LibraryOptions o;o.drive_element=100;o.execute=true;o.cm_only=false;o.allow_full_load=true;return o;}
class RawDrive final:public Device {
public:
    Bytes memory=cm_fixture::fixture(true);
    bool alias{},changed{},short_read{},attention{};
    int calls{};
    Reply execute(const Bytes& cdb,size_t count,unsigned) override {
        ++calls;
        check(cdb==Bytes({0x3C,2,cdb.at(2),0,0,0,0,uint8_t(count>>8),uint8_t(count),0}),"Unexpected raw CM command");
        if(attention)return failure(6,0x28);
        if(alias && cdb[2]==5)return failure(5,0x24);
        check(cdb[2]==(alias?0x20:5) && (count==32 || count==memory.size() || (count==32640 && memory.size()==32736)),"Wrong CM buffer or size");
        Bytes data(memory.begin(),memory.begin()+count);
        if(count>32 && changed){data[0]^=1;data[4]^=1;}
        if(count>32 && short_read)data.pop_back();
        return {data,{},0};
    }
};
void test_reports(){
    rejects([]{cli::raw_reader(drive_info());},"Unidentified drive allowed IBM commands");
    auto read=cli::raw_reader({"IBM","ULT3580-HH5","0001","TEST",1,{}});
    for(unsigned generation=1;generation<=10;++generation){
        RawDrive test;
        test.memory=cm_fixture::generation_image(generation);
        const auto data=read(test);
        check(data==test.memory && test.calls==(generation==10?3:2),"Incorrect raw transfer length");
        check(cli::make_report(data,"Synthetic drive")["tape"]["ltogeneration"]==generation,"Generation lost");
        if(generation==10){
            test.memory.resize(32640);
            rejects([&]{cli::make_report(test.memory,"Synthetic drive");},"Short LTO-10 image accepted");
            test.memory[124]^=1;
            rejects([&]{cli::make_report(test.memory,"Synthetic drive");},"Guessed 32 KiB generation");
        }
    }
    RawDrive drive;
    auto report=cli::make_report(read(drive),"Synthetic drive");
    check(cli::report_filename(report)=="01020304.squiz","Wrong CMID filename");
    auto fields=report;fields.erase("metadata");
    check(fields==CmDecoder{}.decode(drive.memory) && fields["usage"][0]["stats"].size()==10,
        "SCSI data differs from RFID or lost mount statistics");
    auto refreshed=cli::make_report(read(drive),"Synthetic drive",TruthValue::False,report.dump());
    check(refreshed["metadata"]["cmupdated"]==true && refreshed["metadata"]["eventid"]==report["metadata"]["eventid"],"Update lost event identity");
    // Synthetic LTO-5 v0 MAM002 with common and second-partition records.
    // Check bytes computed independently for this fixed page and manufacturer.
    {
        using namespace cm_fixture;
        RawDrive compact;
        auto& image=compact.memory;
        image.resize(8160);image[5]=8;image[7]=2;image[87]=16;
        place(image,124,"5453dd28");
        place(image,128,gen5_table);place(image,160,gen5_status);place(image,224,gen5_usage);
        std::fill(image.begin()+320,image.end(),0);
        place(image,320,"020004204D414D30303200070002000100071002000208010020");
        std::fill_n(image.begin()+346,32,' ');
        place(image,346,"4C544653");place(image,378,"17000080");
        ApplicationData data;data.barcode="SYNTH001";
        const auto payload=encode_application_data(data);
        std::copy(payload.begin(),payload.end(),image.begin()+382);
        place(image,510,"0FFF0000");place(image,1372,"2c1f425b");
        auto scsi=cli::make_report(read(compact),"Synthetic drive");
        ReportMetadata meta;meta.scanner="Synthetic RFID";meta.schema_version="1.0";
        meta.transport=ScanTransport::Rfid;meta.read_status=ReadStatus::Complete;
        const CmDecoder decoder;
        auto rfid=decoder.parse_json(decoder.create_json(image,meta));
        check(scsi["metadata"]["readstatus"]=="complete" && scsi["tape"]["ltogeneration"]==5 &&
              scsi["tape"]["app"]["ltfs"]["isltfs"]==true &&
              scsi["tape"]["app"]["squiz"]["barcode"]=="SYNTH001","Compact MAM002 lost application fields");
        scsi.erase("metadata");rfid.erase("metadata");
        check(scsi==rfid,"RFID and SCSI produced different compact MAM002 fields");
        image[346]^=1;
        const auto partial=cli::make_report(read(compact),"Synthetic drive");
        check(partial.at("metadata").at("readstatus")=="partial" && !partial.at("tape").contains("app") &&
              partial.contains("usage"),"Rejected application page silently accepted or lost usage");
    }
    drive.alias=true;drive.memory=cm_fixture::fixture(false);
    check(read(drive)==drive.memory,"Buffer alias failed");
    drive.changed=true;rejects([&]{read(drive);},"Changed chip accepted");drive.changed=false;
    drive.short_read=true;rejects([&]{read(drive);},"Short image accepted");drive.short_read=false;
    drive.memory[4]^=1;rejects([&]{read(drive);},"Bad CMID check byte accepted");
    drive.attention=true;drive.calls=0;rejects([&]{read(drive);},"Unit attention ignored");
    check(drive.calls==1,"Retried a possible media change");
    rejects([&]{cli::make_report(mam(),"Synthetic drive");},"Logical attributes accepted as raw CM");
    auto missing=report;missing["tape"]["cm"].erase("chipid");
    rejects([&]{cli::report_filename(missing);},"Missing chip ID used for filename");
    auto attributes=attrs();
    auto logical=CmDecoder{}.decode_mam_attributes(attributes);
    check(logical["tape"]["ltogeneration"]==6,"MAM report fields wrong");
    check(logical["tape"]["usagecount"]=="5" && logical["tape"]["manufacturer"]=="TEST","MAM counters/manufacturer wrong");
    check(logical["tape"]["app"]["ltfs"]["isltfs"]==true && !logical["tape"]["cm"].contains("chipid"),"LTFS or unavailable chip identity wrong");
    check(cli::cm_read_summary(logical)=="CM read: LTFS: detected; Squiz CM data: not detected","Verbose LTFS summary wrong");
    auto with_squiz=attributes;ApplicationData squiz_data;squiz_data.barcode="SYNTH001";
    with_squiz[squiz_attribute_id]={0,encode_application_data(squiz_data)};
    check(cli::cm_read_summary(CmDecoder{}.decode_mam_attributes(with_squiz))==
        "CM read: LTFS: detected; Squiz CM data: present","Verbose Squiz summary wrong");
    with_squiz[0x0405].bytes={0x46};
    check(cli::cm_read_summary(CmDecoder{}.decode_mam_attributes(with_squiz))==
        "CM read: LTFS: not detected; Squiz CM data: present","Independent Squiz/LTFS detection wrong");
    with_squiz[squiz_attribute_id].bytes[0]^=1;
    check(cli::cm_read_summary(CmDecoder{}.decode_mam_attributes(with_squiz))==
        "CM read: LTFS: not detected; Squiz CM data: not detected","Invalid Squiz data reported as present");
    attributes[0x0405].bytes={0x46};auto old=CmDecoder().decode_mam_attributes(attributes);check(!old.value("tape",nlohmann::ordered_json::object()).value("app",nlohmann::ordered_json::object()).contains("ltfs"),"LTO-4 must not expose LTFS");
    auto hostile=report;hostile["tape"]["serial"]="../../CON:bad\\name";
    const auto filename=cli::report_filename(hostile);check(filename.find_first_of("/\\:")==std::string::npos,"Unsafe filename");
    auto newer=cli::make_report(cm_fixture::fixture(true),"Another scanner");
    check(!report.contains("source") && !report.contains("vendor"),"CLI host enrichment was not removed");
    check(cli::report_filename(newer)==cli::report_filename(report),"Same chip must reuse its filename");
    const auto dir=std::filesystem::temp_directory_path()/report["metadata"]["eventid"].get<std::string>();
    try {
        auto first=cli::save_report(report,dir);auto second=cli::save_report(newer,dir);
        check(first==second && std::filesystem::exists(second),"CMID file was not replaced");
        std::ifstream in(second);cli::Json saved;in>>saved;
        check(saved==newer,"Saving changed cartridge report");
    }catch(...){std::filesystem::remove_all(dir);throw;}std::filesystem::remove_all(dir);
    const auto parsed=CmDecoder().parse_mam_attributes(mam());check(parsed.size()==attrs().size(),"MAM descriptor parsing wrong");
    auto truncated=mam();truncated.pop_back();rejects([&]{CmDecoder().parse_mam_attributes(truncated);},"Truncated MAM accepted");
}
void test_library(){
    State state;Tape tape(state);Changer changer(state);auto o=options();auto plan=plan_library(changer,drive_info(),o);
    check(plan.mapping_verified && plan.slots.size()==2 && state.moves==0,"Planning must verify identity without moves");
    size_t reports{};const auto sink=[&](const Element& slot,const Bytes& data,std::chrono::system_clock::time_point){check(state.loaded<0 && state.slots[slot.address],"Report was delivered before safe return");check(data==mam(),"Wrong MAM bytes delivered");++reports;};
    size_t loaded_calls{};
    auto result=scan_library(changer,tape,plan,o,sink,[](const auto&){},{},[&](const auto& slot,const auto&,auto){
        check(state.loaded==slot.address,"CM processing occurred after unloading");++loaded_calls;
    });
    check(loaded_calls==2,"In-drive CM processing callback was not called");
    check(result.scanned==2 && !result.failed && reports==2 && state.moves==4 && state.loads==0 && state.unloads==2,"Library traversal incomplete");
    State inserting;inserting.insertion_polls=2;Tape inserting_tape(inserting);
    wait_ready(inserting_tape,1,{},[]{},true);
    check(!inserting.insertion_polls && !inserting.loads,"Library autoload was replaced by an unnecessary LOAD");
    State manual;manual.needs_load=true;Tape manual_tape(manual);
    wait_ready(manual_tape,1,{},[]{},true);check(manual.loads==1,"Required initialization LOAD was not issued exactly once");
    State absent;absent.insertion_polls=2;Tape absent_tape(absent);
    rejects([&]{wait_ready(absent_tape,1,{},[]{});},"Stand-alone missing media should fail promptly");
    State medium;medium.ready_sense=3;Tape medium_tape(medium);Changer medium_changer(medium);
    auto medium_plan=plan_library(medium_changer,drive_info(),o);
    const auto medium_result=scan_library(medium_changer,medium_tape,medium_plan,o,[](const auto&,const auto&,auto){},[](const auto&){});
    check(medium_result.scanned==2 && medium.attribute_reads==2 && medium.loaded<0,"Medium readiness error blocked readable CM or safe return");
    State hardware;hardware.ready_sense=4;Tape hardware_tape(hardware);
    rejects([&]{read_attributes_for_scan(hardware_tape,1);},"Hardware fault was ignored before MAM access");
    check(!hardware.attribute_reads,"MAM attempted after a hardware fault");
    State delayed;delayed.delayed_unload=true;Tape delayed_tape(delayed);Changer delayed_changer(delayed);
    auto delayed_plan=plan_library(delayed_changer,drive_info(),o);
    auto delayed_result=scan_library(delayed_changer,delayed_tape,delayed_plan,o,[](const auto&,const auto&,auto){},[](const auto&){});
    check(delayed_result.scanned==2 && delayed.moves==4 && delayed.loaded<0,"Asynchronous unload did not wait before return");
    State no_tags;no_tags.no_volume_tags=true;Tape no_tags_tape(no_tags);Changer no_tags_changer(no_tags);
    auto no_tags_plan=plan_library(no_tags_changer,drive_info(),o);
    auto no_tags_result=scan_library(no_tags_changer,no_tags_tape,no_tags_plan,o,[](const auto&,const auto&,auto){},[](const auto&){});
    check(no_tags_result.scanned==2 && no_tags.loaded<0,"Libraries without volume tags cannot be scanned");
    State failed;failed.fail_read=true;Tape failing_tape(failed);Changer failing_changer(failed);auto failed_plan=plan_library(failing_changer,drive_info(),o);
    rejects([&]{scan_library(failing_changer,failing_tape,failed_plan,o,sink,[](const auto&){});},"Read failure was hidden");
    check(failed.loaded<0 && failed.slots[10] && failed.moves==2,"Read failure did not return tape");
    State delivery;Tape delivery_tape(delivery);Changer delivery_changer(delivery);auto delivery_plan=plan_library(delivery_changer,drive_info(),o);
    rejects([&]{scan_library(delivery_changer,delivery_tape,delivery_plan,o,[](const auto&,const auto&,auto){throw std::runtime_error("synthetic delivery failure");},[](const auto&){});},"Delivery failure was hidden");
    check(delivery.loaded<0 && delivery.slots[10] && delivery.moves==2,"Delivery error stranded a cartridge");
    State write_fail;Tape write_tape(write_fail);Changer write_changer(write_fail);auto write_plan=plan_library(write_changer,drive_info(),o);
    rejects([&]{scan_library(write_changer,write_tape,write_plan,o,[](const auto&,const auto&,auto){},[](const auto&){},{},
        [](const auto&,const auto&,auto){throw std::runtime_error("synthetic CM programming failure");});},"CM update failure was hidden");
    check(write_fail.loaded<0 && write_fail.slots[10],"CM update failure did not return the cartridge");
    o.continue_on_error=true;failed.moves=0;auto continued=scan_library(failing_changer,failing_tape,failed_plan,o,sink,[](const auto&){});
    check(continued.failed==2 && continued.scanned==0 && failed.moves==4,"Continue-on-error traversal wrong");
    State blocked;blocked.fail_move=true;Tape blocked_tape(blocked);Changer blocked_changer(blocked);o=options();auto blocked_plan=plan_library(blocked_changer,drive_info(),o);
    rejects([&]{scan_library(blocked_changer,blocked_tape,blocked_plan,o,sink,[](const auto&){});},"Move failure accepted");
    check(blocked.moves==1,"Physical move was blindly retried");
    State stale;Tape stale_tape(stale);Changer stale_changer(stale);auto stale_plan=plan_library(stale_changer,drive_info(),o);stale.changed_barcode=true;
    rejects([&]{scan_library(stale_changer,stale_tape,stale_plan,o,sink,[](const auto&){});},"Changed barcode accepted");check(stale.moves==0,"Stale inventory moved media");
    State collision;collision.occupied_return=true;Tape collision_tape(collision);Changer collision_changer(collision);auto collision_plan=plan_library(collision_changer,drive_info(),o);
    rejects([&]{scan_library(collision_changer,collision_tape,collision_plan,o,sink,[](const auto&){});},"Occupied return slot accepted");check(collision.moves==1 && collision.loaded==10,"Tape returned to occupied/wrong slot");
    State relocated;relocated.slots[30]=false;Tape relocated_tape(relocated);Changer relocated_changer(relocated);
    auto relocated_plan=plan_library(relocated_changer,drive_info(),o);relocated_plan.slots.resize(1);relocated.occupied_return=true;
    int returned=-1;
    auto relocated_result=scan_library(relocated_changer,relocated_tape,relocated_plan,o,[&](const auto& slot,const auto&,auto){returned=slot.return_element;},[](const auto&){});
    check(relocated_result.scanned==1 && returned==30 && relocated.identities[30]==10 && relocated.loaded<0,"Normal scan did not continue with an available return slot");
    State cancel_state;Tape cancel_tape(cancel_state);Changer cancel_changer(cancel_state);auto cancel_plan=plan_library(cancel_changer,drive_info(),o);int checks{};
    rejects([&]{scan_library(cancel_changer,cancel_tape,cancel_plan,o,sink,[](const auto&){},[&]{return ++checks>=2;});},"Cancellation ignored");
    check(cancel_state.loaded<0 && cancel_state.slots[10],"Cancellation stranded a verified loaded tape");
    auto wrong=drive_info();wrong.serial="OTHER";rejects([&]{plan_library(changer,wrong,o);},"Wrong physical drive mapping accepted");
    o.execute=false;auto dry=plan_library(changer,wrong,o);check(!dry.mapping_verified,"Unverified mapping marked verified");
    rejects([&]{scan_library(changer,tape,dry,o,sink,[](const auto&){});},"Plan executed without explicit execute");
    auto malformed=inventory_data(state,false);malformed.pop_back();rejects([&]{parse_elements(malformed);},"Truncated inventory accepted");
    malformed=inventory_data(state,false);be16(malformed,10,0);rejects([&]{parse_elements(malformed);},"Zero-sized inventory descriptors accepted");
}
void test_delivery_policy(){
    validate_upload_url("");validate_upload_url("https://example.invalid/cm");
    for(const auto* url:{"http://example.invalid","ftp://example.invalid","https://user:secret@example.invalid","https://example.invalid/#fragment","not a url"})
        rejects([&]{validate_upload_url(url);},"Invalid endpoint accepted");
    check(upload_json({}).status==0,"Empty endpoint should not send anything");
    check(decode_sense({0x72,2,4,1}).ascq==1,"Descriptor sense decoding wrong");
    rejects([&]{require_type({"TEST","DISK","","",0,{}},1);},"Disk accepted as tape drive");
}
void test_mam_allocations(){
    class Attributes final:public Device {
    public:
        Bytes value=mam();int calls{};bool truncate{};
        Reply execute(const Bytes& cdb,size_t allocation,unsigned) override {
            check(cdb[0]==0x8C,"Unexpected command in MAM allocation test");++calls;
            // Reproduce a target that reports no attributes for tiny requests.
            if(allocation<=4)return {Bytes(4),{},0};
            auto data=value;data.resize(std::min(allocation,data.size()));
            if(truncate && calls>1)data.pop_back();
            return {data,{},0};
        }
    } device;
    check(read_attributes(device)==mam() && device.calls==1,"Header-only allocation lost MAM attributes");
    device.value.resize(12000);be32(device.value,0,device.value.size()-4);device.calls=0;
    check(read_attributes(device)==device.value && device.calls==2,"Large MAM response was not fetched completely");
    device.calls=0;device.truncate=true;
    rejects([&]{read_attributes(device);},"Truncated enlarged MAM response accepted");
    device.calls=0;device.truncate=false;be32(device.value,0,1024*1024);
    rejects([&]{read_attributes(device);},"Oversized MAM allocation accepted");
    check(device.calls==1,"Oversized MAM header triggered a large allocation");
}
void test_startup_return(){
    const auto occupied=[](){State s;s.loaded=10;s.slots[10]=false;s.accessible=false;return s;};
    auto state=occupied();Tape tape(state);Changer changer(state);auto o=options();
    rejects([&]{return_startup_tape(changer,tape,drive_info(),o,[](const auto&){});},"Startup unload occurred without permission");
    check(!state.unloads && !state.moves,"Permission refusal changed media state");
    o.allow_startup_unload=true;o.cm_only=true;o.allow_full_load=false;state.delayed_unload=true;
    {
        Reservation robot_lock(changer,[](const auto&){}),drive_lock(tape,[](const auto&){});
        check(return_startup_tape(changer,tape,drive_info(),o,[](const auto&){}),"Occupied drive was not prepared");
        check(state.loaded<0 && state.slots[10] && state.moves==1 && state.unloads==1 && !state.loads,"Startup tape was not safely returned to its origin");
    }
    check(state.reservations==2 && state.releases==2,"Owned SCSI reservations were not released");
    check(!return_startup_tape(changer,tape,drive_info(),o,[](const auto&){}),"Empty drive should need no unload");
    auto unreadable=occupied();unreadable.ready_sense=3;Tape bad_tape(unreadable);Changer bad_changer(unreadable);
    bool logged_medium_error=false;
    check(return_startup_tape(bad_changer,bad_tape,drive_info(),o,[&](const auto& line){
        if(line.find("medium error")!=std::string::npos)logged_medium_error=true;
    }),"Startup medium error blocked permitted return");
    check(logged_medium_error && unreadable.loaded<0 && unreadable.unloads==1 && unreadable.moves==1,"Unreadable startup cartridge not safely returned");
    auto hardware=occupied();hardware.ready_sense=4;Tape hardware_tape(hardware);Changer hardware_changer(hardware);
    rejects([&]{return_startup_tape(hardware_changer,hardware_tape,drive_info(),o,[](const auto&){});},"Hardware fault was ignored");
    check(!hardware.unloads && !hardware.moves,"Hardware fault triggered movement");
    auto protected_medium=occupied();protected_medium.ready_sense=3;protected_medium.removal_prevented=true;protected_medium.allow_fails=true;
    Tape protected_tape(protected_medium);Changer protected_changer(protected_medium);
    rejects([&]{return_startup_tape(protected_changer,protected_tape,drive_info(),o,[](const auto&){});},"Medium fault bypassed removal protection");
    check(!protected_medium.moves && !protected_medium.unloads,"Protected medium was moved");
    auto recoverable=occupied();recoverable.removal_prevented=true;
    Tape recoverable_tape(recoverable);Changer recoverable_changer(recoverable);bool unlock_logged=false;
    check(return_startup_tape(recoverable_changer,recoverable_tape,drive_info(),o,[&](const auto& line){if(line.find("allowing removal")!=std::string::npos)unlock_logged=true;}),"Host removal lock was not recovered");
    check(unlock_logged && recoverable.allow_calls==1 && recoverable.unload_attempts==2 && recoverable.unloads==1 && recoverable.moves==1,"Host unlock did not use one bounded retry and verified return");
    auto foreign=occupied();foreign.removal_prevented=true;foreign.lock_persists=true;
    Tape foreign_tape(foreign);Changer foreign_changer(foreign);
    rejects([&]{return_startup_tape(foreign_changer,foreign_tape,drive_info(),o,[](const auto&){});},"Persistent removal lock was bypassed");
    check(foreign.allow_calls==1 && foreign.unload_attempts==2 && !foreign.unloads && !foreign.moves,"Persistent lock caused repeated retries or movement");
    auto normal=occupied();Tape normal_tape(normal);load(normal_tape,false,1);
    check(normal.unload_attempts==1 && !normal.allow_calls,"Normal unload unnecessarily changed removal control");
    State loading;loading.removal_prevented=true;Tape loading_tape(loading);load(loading_tape,true,1);
    check(loading.loads==1 && !loading.allow_calls,"Loading cleared a removal lock");
    auto ejected=occupied();ejected.accessible=true;Tape ejected_tape(ejected);Changer ejected_changer(ejected);
    check(return_startup_tape(ejected_changer,ejected_tape,drive_info(),o,[](const auto&){}),"Already-ejected tape was not returned");
    check(!ejected.unloads && ejected.moves==1,"Already-ejected cartridge was unnecessarily unloaded again");
    for(int fallback_case=0;fallback_case<2;++fallback_case){
        auto fallback=occupied();fallback.source_valid=fallback_case!=0;fallback.slots[10]=fallback_case!=0;fallback.slots[30]=false;
        Tape fallback_tape(fallback);Changer fallback_changer(fallback);
        check(return_startup_tape(fallback_changer,fallback_tape,drive_info(),o,[](const auto&){}),"Available-slot startup return failed");
        const uint16_t destination=fallback_case==0?10:30;
        check(fallback.loaded<0 && fallback.slots[destination] && fallback.identities[destination]==10 && fallback.moves==1,"Startup tape was not placed in a verified free slot");
    }
    for(int failure_case=0;failure_case<4;++failure_case){
        auto failed=occupied();
        if(failure_case==0)failed.slots[10]=true;
        if(failure_case==1)failed.busy=true;
        if(failure_case==2){failed.removal_prevented=true;failed.lock_persists=true;}
        Tape failed_tape(failed);Changer failed_changer(failed);
        rejects([&]{return_startup_tape(failed_changer,failed_tape,drive_info(),o,[](const auto&){},[&]{return failure_case==3;});},"Unsafe startup unload accepted");
        check(failed.loaded==10 && !failed.moves && !failed.unloads,"Blocked startup return moved or unloaded media");
    }
    auto conflict=occupied();conflict.reservation_conflict=true;Tape reserved(conflict);
    rejects([&]{Reservation lock(reserved,[](const auto&){});},"Foreign reservation was ignored");
    check(!conflict.releases && !conflict.unloads && !conflict.moves,"Foreign reservation was released or media changed");
}
}

void test_cm_only(){
    struct CmTape:Tape {
        uint8_t mode{},mask{1};bool override_load{},invalid{},malformed{},require_hold{},held{},lost_after_read{};
        int selects{},status_reads{};
        explicit CmTape(State& state):Tape(state){}
        Reply execute(const Bytes& c,size_t n,unsigned t) override {
            if(c[0]==0x5A){
                check(c.size()==10 && c[1]==8 && (c[2]&63)==10,"Wrong Control page request");
                Bytes p(20);p[1]=18;p[8]=10;p[9]=10;p[11]=1;p[13]=(c[2]&0x40)?mask:mode;p[16]=p[17]=255;
                return {p,{},0};
            }
            if(c[0]==0x4D){
                check(c[2]==0x51 && n==4096,"Wrong threading-status request");++status_reads;
                bool loaded=state.loaded>=0;
                Bytes b{0x11,0,0,8,0,0,0x43,4,uint8_t(invalid?0:1),0,0,0};
                if(loaded){b[8]|=0x20;b[9]=uint8_t(0x10|((!require_hold || held)?4:0)|((override_load || mode!=1 || (lost_after_read && state.attribute_reads))?2:0));}
                if(malformed)b[7]=5;
                return {b,{},0};
            }
            if(c[0]==0x1B && c[4]==9){check(require_hold,"Unexpected HOLD");held=true;return {};}
            return Tape::execute(c,n,t);
        }
        Reply select_mam_autoload(const Bytes& p,unsigned) override {
            check(p.size()==20 && p[8]==10 && p[9]==10 && p[11]==1 && p[16]==255 && p[17]==255,"Unrelated Control fields changed");
            ++selects;mode=p[13]&7;return {};
        }
    };
    State state;CmTape tape(state);Changer changer(state);auto o=options();o.cm_only=true;o.allow_full_load=false;
    auto plan=plan_library(changer,drive_info(),o);std::vector<std::string> logs;
    auto result=scan_library(changer,tape,plan,o,[](const auto&,const auto&,auto){},[&](const auto& s){logs.push_back(s);});
    check(result.scanned==2 && !result.failed && state.loads==0 && tape.mode==0 && tape.selects==2,"CM-only load or setting restoration failed");
    check(std::count_if(logs.begin(),logs.end(),[](const auto& s){return s.find("Header load: not performed")!=std::string::npos;})==2,"CM-only status was not reported");
    State unsupported;CmTape fixed(unsupported);fixed.mask=0;Changer fixed_robot(unsupported);
    auto fixed_plan=plan_library(fixed_robot,drive_info(),o);
    rejects([&]{scan_library(fixed_robot,fixed,fixed_plan,o,[](const auto&,const auto&,auto){},[](const auto&){});},"Fixed full-load mode accepted");
    check(!unsupported.moves && !fixed.selects,"Unsupported CM-only mode moved tape or changed settings");
    o.allow_full_load=true;
    const auto fallback_result=scan_library(fixed_robot,fixed,fixed_plan,o,[](const auto&,const auto&,auto){},[](const auto&){});
    check(fallback_result.scanned==2 && unsupported.moves==4 && !fixed.selects,"Explicit full-load fallback did not proceed or changed fixed settings");
    o.allow_full_load=false;
    State overrides;CmTape overridden(overrides);overridden.override_load=true;Changer overridden_robot(overrides);o.continue_on_error=true;
    auto override_plan=plan_library(overridden_robot,drive_info(),o);
    rejects([&]{scan_library(overridden_robot,overridden,override_plan,o,[](const auto&,const auto&,auto){},[](const auto&){});},"Library override silently accepted");
    check(overrides.loaded<0 && overrides.moves==2 && !overrides.attribute_reads && overridden.mode==0,"Override did not return tape, stop scan and restore settings");
    State holding;holding.loaded=10;CmTape hold(holding);hold.mode=1;hold.require_hold=true;
    check(read_attributes_cm_only(hold,1,{}, {},[]{})==mam() && hold.held && !holding.loads,"CM-only HOLD path issued normal LOAD or failed");
    hold.malformed=true;rejects([&]{tape_status(hold);},"Malformed status accepted");
    hold.malformed=false;hold.lost_after_read=true;holding.attribute_reads=0;
    rejects([&]{read_attributes_cm_only(hold,1,{}, {},[]{});},"Threading during MAM read was ignored");
    State cancelled;CmTape cancelled_tape(cancelled);Changer cancelled_robot(cancelled);o=options();o.cm_only=true;o.allow_full_load=false;
    auto cancel_plan=plan_library(cancelled_robot,drive_info(),o);
    rejects([&]{scan_library(cancelled_robot,cancelled_tape,cancel_plan,o,[](const auto&,const auto&,auto){},[](const auto&){},[]{return true;});},"CM-only cancellation ignored");
    check(!cancelled.moves && cancelled_tape.mode==0 && cancelled_tape.selects==2,"Cancellation leaked modified autoload settings");
}
void test_partition_list(){
    struct Partitions:Device {
        Bytes reply{0,2,0,2};bool unsupported{};
        Reply execute(const Bytes& c,size_t n,unsigned) override {
            check(c.size()==16 && c[0]==0x8C && c[1]==3 && n==4,"Wrong partition-list command");
            return unsupported?failure(5,0x24):Reply{reply,{},0};
        }
    } device;
    check(mam_partitions(device)==std::vector<uint8_t>({0,1}),"Partition list lost");
    device.reply={0,2,5,2};check(mam_partitions(device)==std::vector<uint8_t>({5,6}),"Nonzero first partition lost");
    device.reply={0,2,255,2};rejects([&]{mam_partitions(device);},"Partition overflow accepted");
    device.reply={0,2,0};rejects([&]{mam_partitions(device);},"Truncated partition list accepted");
    device.unsupported=true;check(mam_partitions(device)==std::vector<uint8_t>({0}),"Unsupported partition-list fallback failed");
}
int main(){try{test_cm_only();test_partition_list();test_reports();test_library();test_delivery_policy();test_mam_allocations();test_startup_return();std::cout<<"SCSI/MAM/robotics/report tests passed (synthetic devices only).\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
