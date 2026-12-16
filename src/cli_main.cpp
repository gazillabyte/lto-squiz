// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cli_main.cpp
 * @brief Run interactive setup or a configured tape-drive/library scan.
 * @details CLI11 exposes setup without arguments and live execution through -c. The live workflow owns device handles/reservations, filters media, invokes libsquiz updates only with explicit permission while a cartridge is loaded, then saves JSON and optionally sends HTTPS after safe return. Cancellation and errors use the same cartridge-restoration paths.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cli_config.h"
#include "cli_report.h"
#include "cm_update_scsi.h"
#include "json_upload.h"
#include <CLI/CLI.hpp>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <set>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace {
using namespace squiz;
volatile std::sig_atomic_t interrupted{};
void stop(int){interrupted=1;}
bool cancelled(){return interrupted!=0;}
class UploadError:public std::runtime_error {using std::runtime_error::runtime_error;};
/** @brief Print the complete account list on stdout, separate from diagnostic logging. */
void print_unassigned(const std::vector<UnassignedTape>& tapes){
    std::cout<<"Unassigned tapes: "<<tapes.size()<<'\n';
    if(tapes.empty())return;
    size_t width=std::string("Manufacturer").size();
    for(const auto& tape:tapes)width=std::max(width,tape.manufacturer.size());
    const auto row=[width](const std::string& uuid,const std::string& maker,const std::string& date,const std::string& barcode){
        std::cout<<spdlog::fmt_lib::format("{:<36}  {:<{}}  {:<12}  {}\n",uuid,maker,width,date,barcode);
    };
    row("Tape UUID","Manufacturer","Manufactured","Barcode");
    row(std::string(36,'-'),std::string(width,'-'),std::string(12,'-'),"-------");
    for(const auto& tape:tapes){
        const auto& d=tape.manufacturedate;
        row(tape.uuid,tape.manufacturer.empty()?"-":tape.manufacturer,
            d.empty()?"-":d.substr(0,4)+"-"+d.substr(4,2)+"-"+d.substr(6),
            tape.barcode.empty()?"-":tape.barcode);
    }
}
/** @brief Run the scan in a separate scope to release reservations and handles before querying the server. */
int scan_devices(const cli::Config& c,bool verbose){
    struct Drive {cli::DriveConfig config;std::unique_ptr<scsi::Device> device;scsi::Inquiry info;};std::vector<Drive> drives;
    for(const auto& config:c.drives){spdlog::debug("Opening drive {} with exclusive access",config.device);auto device=scsi::open_device(config.device,true,!c.read_only);
        const auto info=scsi::inquiry(*device);scsi::require_type(info,1);
        spdlog::debug("Drive {}: {} {} revision {}, serial {}",config.device,info.vendor,info.product,info.revision,info.serial);drives.push_back({config,std::move(device),info});}
    const auto prepare=[&](const Drive& drive,const scsi::Element* slot,const scsi::Bytes& bytes,std::chrono::system_clock::time_point captured_at,const std::string& loaded_barcode=std::string{}){
        spdlog::debug("CM read from {} returned {} bytes; decoding MAM attributes",drive.config.device,bytes.size());
        std::map<uint8_t,MamAttributes> partitions;
        for(const auto partition:scsi::mam_partitions(*drive.device)){
            if(cancelled())throw std::runtime_error("Scan cancelled before partition MAM read");
            spdlog::debug("Reading MAM partition {}",unsigned(partition));
            partitions[partition]=CmDecoder{}.parse_mam_attributes(partition==0?bytes:scsi::read_attributes(*drive.device,partition));
        }
        TruthValue leader=TruthValue::Unknown;
        try {
            const auto state=scsi::tape_status(*drive.device);
            if(state.valid)leader=state.threaded?TruthValue::True:TruthValue::False;
        }catch(const std::exception& e){spdlog::debug("Leader state unavailable: {}",e.what());}
        auto report=cli::make_report(CmDecoder().parse_mam_attributes(bytes),drive.info.vendor+" "+drive.info.product,partitions,leader);
        if(!drive.info.serial.empty() && report.value("tape",cli::Json::object()).value("serial",std::string{})==drive.info.serial)
            spdlog::warn("MAM cartridge serial equals the drive serial; cartridge identity may be unreliable. Library report names use the physical barcode when available.");
        if(verbose)spdlog::info("{}: {}",drive.config.device,cli::cm_read_summary(report));
        if(c.changer.empty()){
            const auto barcode=report.value("barcode",cli::Json::object()).value("value",std::string{});
            if(!scsi::barcode_matches(barcode,c.barcode_filter)){spdlog::info("Skipping nonmatching stand-alone cartridge");return cli::Json{};}
        }
        if(!c.read_only){
            if(cancelled())throw std::runtime_error("Scan cancelled before CM update");
            ApplicationUpdate update;update.requested=true;
            update.last_scan=application_uuid(report.at("metadata").at("eventid").get<std::string>());
            const auto seconds=std::chrono::duration_cast<std::chrono::seconds>(captured_at.time_since_epoch()).count();
            if(seconds<=0)throw std::runtime_error("CM update requires a valid UTC timestamp");
            update.last_scan_timestamp=static_cast<uint64_t>(seconds);
            if(c.changer.empty())update.barcode=c.cm_barcode;
            auto attributes=CmDecoder{}.parse_mam_attributes(bytes);
            const auto physical=slot?slot->barcode:loaded_barcode;
            update.fallback_barcode=!physical.empty()?physical:
                report.value("barcode",cli::Json::object()).value("value",std::string{});
            spdlog::info("Explicit Squiz CM update requested; writing private attribute 0x1700");
            const auto verified=scsi::update_application(*drive.device,attributes,update,c.timeout);
            partitions[0]=verified;
            ReportMetadata metadata;metadata.scanner=drive.info.vendor+" "+drive.info.product;metadata.schema_version="1.0";
            metadata.software_version=LTO_SQUIZ_VERSION;metadata.transport=ScanTransport::Scsi;
            metadata.read_status=ReadStatus::Complete;metadata.cm_updated=TruthValue::True;metadata.leader_loaded=leader;
            report=CmDecoder{}.parse_json(CmDecoder{}.create_json(CmRead{partitions,report.dump()},metadata));
            spdlog::info("Squiz CM update verified");
        }
        return report;
    };
    const auto deliver=[&](const cli::Json& report){
        if(report.is_null())return;
        spdlog::debug("Saving report event {}",report.at("metadata").at("eventid").get<std::string>());
        const auto path=cli::save_report(report,std::filesystem::u8path(c.output_dir));spdlog::info("Saved {}",path.u8string());
        if(c.url.empty()){spdlog::debug("No HTTP endpoint configured; local delivery complete");return;}
        spdlog::debug("Uploading saved JSON report over verified HTTPS");
        const auto* secret=std::getenv(c.password_env.c_str());
        JsonUpload request{c.url,c.user,secret?secret:"",report.dump(2)+"\n",report.at("metadata").at("eventid").get<std::string>(),cli::report_filename(report),c.ca_bundle};
        struct Clear {std::string& value;~Clear(){std::fill(value.begin(),value.end(),0);}} clear{request.password};
        const auto result=upload_json(request,cancelled);
        spdlog::info("{}",upload_log_line(result,request.event_id));
        if(!result.successful())throw UploadError("JSON saved, HTTP upload failed (status "+std::to_string(result.status)+")"+
            (result.error.empty()?(result.accepted?std::string{}:std::string(": endpoint did not accept the report")):": "+result.error));
        spdlog::info("HTTP delivery succeeded ({})",result.status);
    };
    std::unique_ptr<scsi::Device> robot;std::vector<scsi::Element> inventory;
    if(!c.changer.empty()){
        spdlog::debug("Opening changer {} and reading inventory",c.changer);
        robot=scsi::open_device(c.changer,c.move_media);const auto info=scsi::inquiry(*robot);scsi::require_type(info,8);
        spdlog::debug("Changer: {} {} revision {}, serial {}",info.vendor,info.product,info.revision,info.serial);
        inventory=scsi::inventory(*robot);size_t storage{},occupied{},bays{};
        for(const auto& element:inventory){if(element.type==2){++storage;if(element.full)++occupied;}if(element.type==4)++bays;
            if(element.full || element.type==4)spdlog::debug("Inventory element {} type {}: full={}, accessible={}, exception={}, barcode={}",
                element.address,element.type,element.full,element.accessible,element.exception,element.barcode);}
        spdlog::info("Library inventory: {} storage slots ({} occupied), {} drive bays",storage,occupied,bays);
    }
    if(!c.move_media || !robot){
        if(robot){size_t matches{};for(const auto& e:inventory)if(e.type==2 && e.full && scsi::barcode_matches(e.barcode,c.barcode_filter))++matches;
            spdlog::info("Media movement disabled: {} matching storage tapes. Reading matching already-loaded drives only.",matches);}
        size_t failures{};
        for(const auto& drive:drives){
            std::string loaded_barcode;
            if(robot){const auto it=std::find_if(inventory.begin(),inventory.end(),[&](const auto& e){return e.type==4 && e.address==drive.config.element;});
                if(it==inventory.end())throw std::runtime_error("Configured drive element is missing");
                if(!it->full || !scsi::barcode_matches(it->barcode,c.barcode_filter))continue;
                loaded_barcode=it->barcode;
                if(!drive.config.confirmed_mapping && !scsi::matches(drive.info,*it)){
                    auto ids=scsi::inventory(*robot,true);const auto id=std::find_if(ids.begin(),ids.end(),[&](const auto& e){return e.address==drive.config.element;});
                    if(id==ids.end() || !scsi::matches(drive.info,*id))throw std::runtime_error("Drive mapping is unverified; run the helper to select and confirm its bay");
                }
            }
            try{std::unique_ptr<scsi::Reservation> reservation;
                reservation=std::make_unique<scsi::Reservation>(*drive.device,[](const auto& line){spdlog::info("{}",line);});
                auto bytes=scsi::read_attributes_with_policy(*drive.device,c.timeout,c.allow_full_load,
                    [](const auto& line){spdlog::info("{}",line);},cancelled);
                const auto report=prepare(drive,nullptr,bytes,std::chrono::system_clock::now(),loaded_barcode);
                if(reservation)reservation->release();deliver(report);}
            catch(const std::exception& e){++failures;spdlog::error("{}: {}",drive.config.device,e.what());if(!c.continue_on_error)throw;}
        }
        return failures?4:0;
    }
    const auto log=[](const auto& line){spdlog::info("{}",line);};
    std::vector<std::unique_ptr<scsi::Reservation>> reservations;
    reservations.push_back(std::make_unique<scsi::Reservation>(*robot,log));
    for(const auto& drive:drives)reservations.push_back(std::make_unique<scsi::Reservation>(*drive.device,log));
    for(const auto& drive:drives)if(!drive.config.confirmed_mapping &&
       !scsi::drive_mapping_matches(*robot,drive.info,static_cast<uint16_t>(drive.config.element)))
        throw std::runtime_error("Cannot verify selected drive mapping; no startup tapes unloaded");
    if(!c.allow_full_load && !c.allow_startup_unload)for(const auto& entry:scsi::inventory(*robot))
        if(entry.type==4 && entry.full && std::any_of(drives.begin(),drives.end(),[&](const auto& d){return d.config.element==entry.address;}))
            throw std::runtime_error("CM-only scanning found an occupied drive; set allow_startup_unload: true to permit returning it without reading or updating its CM");
    for(const auto& drive:drives){scsi::LibraryOptions startup;startup.drive_element=static_cast<uint16_t>(drive.config.element);
        startup.transport_element=c.transport_element;startup.timeout=c.timeout;startup.execute=true;
        startup.allow_unverified_mapping=drive.config.confirmed_mapping;startup.allow_startup_unload=c.allow_startup_unload;
        scsi::return_startup_tape(*robot,*drive.device,drive.info,startup,log,cancelled);}
    // Validate all drives and allocate each storage tape exactly once before moving anything.
    std::vector<scsi::LibraryPlan> plans;std::vector<scsi::LibraryOptions> settings;
    for(const auto& drive:drives){scsi::LibraryOptions options;options.drive_element=static_cast<uint16_t>(drive.config.element);
        options.transport_element=c.transport_element;options.timeout=c.timeout;options.barcode_filter=c.barcode_filter;
        options.execute=true;options.cm_only=true;options.allow_full_load=c.allow_full_load;options.continue_on_error=c.continue_on_error;options.allow_unverified_mapping=drive.config.confirmed_mapping;
        plans.push_back(scsi::plan_library(*robot,drive.info,options));settings.push_back(options);}
    const auto slots=plans.front().slots;
    spdlog::info("Scan plan: {} matching cartridges across {} selected drives",slots.size(),drives.size());for(auto& plan:plans)plan.slots.clear();
    for(size_t i=0;i<slots.size();++i)plans[i%plans.size()].slots.push_back(slots[i]);
    size_t scanned{},failed{};
    // Selected drives take turns; a single controller owns all robot movement.
    for(size_t i=0;i<slots.size();++i){const auto index=i%drives.size();auto plan=plans[index];plan.slots={slots[i]};
        spdlog::info("Cartridge {}/{}: storage element {} -> {} (bay {})",i+1,slots.size(),slots[i].address,drives[index].config.device,drives[index].config.element);
        spdlog::debug("Selected cartridge barcode: {}",slots[i].barcode);
        cli::Json pending;
        const auto result=scsi::scan_library(*robot,*drives[index].device,plan,settings[index],
            [&](const auto&,const auto&,auto){
                deliver(pending);
            },[](const auto& line){spdlog::info("{}",line);},cancelled,
            [&](const auto& slot,const auto& bytes,auto captured_at){pending=prepare(drives[index],&slot,bytes,captured_at);});
        scanned+=result.scanned;failed+=result.failed;}
    for(auto it=reservations.rbegin();it!=reservations.rend();++it)(*it)->release();
    spdlog::info("Library scan complete: {} saved, {} failures",scanned,failed);return failed?4:0;
}
int live(const cli::Config& c,bool verbose){
    std::vector<spdlog::sink_ptr> sinks{std::make_shared<spdlog::sinks::stderr_color_sink_mt>()};
    if(!c.log_file.empty()){
#ifdef _WIN32
        sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(std::filesystem::u8path(c.log_file).wstring()));
#else
        sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(c.log_file));
#endif
    }
    auto logger=std::make_shared<spdlog::logger>("cli",sinks.begin(),sinks.end());
    logger->set_level(verbose?spdlog::level::debug:spdlog::level::info);
    logger->set_pattern("%v");logger->info("LTO-Squiz " LTO_SQUIZ_VERSION " (GazillaByte)");
    logger->set_pattern("[%Y-%m-%d %H:%M:%S %z] [%^%l%$] %v");
    logger->flush_on(spdlog::level::info);spdlog::set_default_logger(logger);
    for(const auto& line:cli::describe_plan(c))spdlog::info("{}",line);
    spdlog::debug("Configuration validated; {} drives, timeout {} seconds, verbose diagnostics enabled",c.drives.size(),c.timeout);
    std::signal(SIGINT,stop);std::signal(SIGTERM,stop);
    int status=0;
    try{status=scan_devices(c,verbose);}
    catch(const UploadError& e){spdlog::error("{}",e.what());status=3;}
    catch(const std::exception& e){spdlog::error("{}",e.what());status=1;}
    if(cancelled())return 130;
    if(!c.unassigned_url.empty()){
        try{
            const auto* secret=std::getenv(c.password_env.c_str());
            InventoryRequest request{c.unassigned_url,c.user,secret?secret:"",c.ca_bundle};
            struct Clear {std::string& value;~Clear(){std::fill(value.begin(),value.end(),0);}} clear{request.password};
            const auto tapes=fetch_unassigned(request,cancelled,[](long code){spdlog::info("Unassigned tapes HTTP status {}",code);});
            if(!cancelled())print_unassigned(tapes);
        }catch(const std::exception& e){
            if(!cancelled())spdlog::warn("Unassigned tape lookup failed: {}",e.what());
        }
    }
    return cancelled()?130:status;
}
int run_cli(int argc,char** argv){
    auto bootstrap=std::make_shared<spdlog::logger>("cli-bootstrap",std::make_shared<spdlog::sinks::stderr_color_sink_mt>());
    bootstrap->set_pattern("[%Y-%m-%d %H:%M:%S %z] [%^%l%$] %v");spdlog::set_default_logger(bootstrap);
    CLI::App app{"LTO-Squiz " LTO_SQUIZ_VERSION "\nRun without arguments for interactive setup, or use -c to scan from YAML"};
    app.set_version_flag("--version","LTO-Squiz " LTO_SQUIZ_VERSION " (GazillaByte)");
    bool verbose=false;app.add_flag("-v,--verbose",verbose,"Show device identities, inventory, scan stages and CM data detection");
    std::string config;app.add_option("-c",config,"YAML configuration to run")->check(CLI::ExistingFile);
    try{app.parse(argc,argv);}catch(const CLI::ParseError& e){app.exit(e);return e.get_exit_code()==0?0:2;}
    try{return config.empty()?cli::configure_interactive():live(cli::load_config(std::filesystem::u8path(config)),verbose);}
    catch(const std::exception& e){spdlog::error("{}",e.what());return interrupted?130:1;}
}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
    std::vector<std::string> text;std::vector<char*> args;
    for(int i=0;i<argc;++i){const auto n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,argv[i],-1,nullptr,0,nullptr,nullptr);
        if(!n)return 2;std::string value(static_cast<size_t>(n),0);WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,argv[i],-1,value.data(),n,nullptr,nullptr);value.pop_back();text.push_back(std::move(value));}
    for(auto& value:text)args.push_back(value.data());args.push_back(nullptr);return run_cli(argc,args.data());
}
#else
int main(int argc,char** argv){return run_cli(argc,argv);}
#endif
