// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cli_config.cpp
 * @brief Load, validate and save the portable scanner YAML configuration.
 * @details Uses yaml-cpp with explicit key validation to reject unknown or duplicate settings before device access. CM updates default off independently of tape movement; optional Squiz barcode patches are bounded to ten ASCII bytes. Report and certificate paths resolve relative to the YAML file, while passwords remain environment-sourced.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cli_config.h"
#include "json_upload.h"
#include <squiz/application_data.hpp>
#include <yaml-cpp/yaml.h>
#include <fstream>
#include <set>
#include <algorithm>
namespace squiz::cli {
namespace {
void keys(const YAML::Node& node,std::initializer_list<const char*> allowed,const char* context){
    if(!node.IsMap())throw std::runtime_error(std::string(context)+" must be a YAML mapping");
    std::set<std::string> seen;
    for(const auto& item:node){
        const auto name=item.first.as<std::string>();
        if(!seen.insert(name).second)throw std::runtime_error("Duplicate "+std::string(context)+" setting: "+name);
        if(std::none_of(allowed.begin(),allowed.end(),[&](auto key){return name==key;}))
            throw std::runtime_error("Unknown "+std::string(context)+" setting: "+name);
    }
}
template<class T> void field(const YAML::Node& node,const char* name,T& target){if(node[name])target=node[name].as<T>();}
}
void validate_config(const Config& c){
    if(c.changer.empty() && c.cm_barcode){ApplicationData data;data.barcode=*c.cm_barcode;encode_application_data(data);}
    if(c.drives.empty())throw std::runtime_error("Select at least one tape drive");
    if(c.timeout<1 || c.timeout>3600)throw std::runtime_error("timeout must be between 1 and 3600 seconds");
    if(c.transport_element < -1 || c.transport_element>65535)throw std::runtime_error("Invalid transport_element");
    std::set<std::string> paths;std::set<int> elements;
    for(const auto& d:c.drives){
        if(d.device.empty() || d.device==c.changer || !paths.insert(d.device).second)throw std::runtime_error("Drive paths must be nonempty, distinct and different from the changer");
        if(!c.changer.empty() && (d.element<0 || d.element>65535 || !elements.insert(d.element).second))
            throw std::runtime_error("Each library drive needs a distinct element address between 0 and 65535");
    }
    if(c.output_dir.empty())throw std::runtime_error("output_dir must not be empty");
    if(c.password_env.empty())throw std::runtime_error("http.password_env must not be empty");
    scsi::barcode_matches("",c.barcode_filter);
    validate_upload_url(c.url);
    validate_inventory_url(c.unassigned_url,c.url);
    if(!c.unassigned_url.empty() && (c.user.empty() || c.user.find(':')!=std::string::npos))
        throw std::runtime_error("Unassigned tapes require http.user without a colon");
}
std::vector<std::string> describe_plan(const Config& c){
    std::vector<std::string> lines;
    lines.push_back("Mode: "+std::string(c.changer.empty()?"stand-alone drive scan":c.move_media?"library scan: load, read CM, return each tape":"library: read already-loaded tapes only"));
    if(!c.changer.empty())lines.push_back("Changer: "+c.changer+"; robot element: "+(c.transport_element<0?std::string("automatic"):std::to_string(c.transport_element)));
    for(const auto& drive:c.drives)lines.push_back("Drive: "+drive.device+
        (c.changer.empty()?std::string{}:"; bay element: "+std::to_string(drive.element)+(drive.confirmed_mapping?" (user confirmed)":" (verify identifiers)")));
    lines.push_back("Barcode filter: "+c.barcode_filter);
    lines.push_back(std::string("CM updates: ")+(c.read_only?"disabled (read-only)":"enabled: verified Squiz attribute 0x1700 only"));
    lines.push_back(std::string("Tape access: ")+(c.allow_full_load?"CM-only preferred; full-load fallback explicitly permitted (mount history may change)":"CM-only required; full header loading is not permitted"));
    if(!c.changer.empty())lines.push_back(std::string("Startup unload: ")+(c.allow_startup_unload?"permitted, to a verified free slot":"not permitted"));
    lines.push_back("JSON directory: "+c.output_dir);
    lines.push_back(std::string("Unassigned tape lookup after scan: ")+(c.unassigned_url.empty()?"disabled":"enabled"));
    lines.push_back(std::string("HTTP upload: ")+(c.url.empty()?"disabled":"enabled"));
    lines.push_back(std::string("On scan error: ")+(c.continue_on_error?"continue only after safe cartridge return":"stop after safe cartridge return"));
    return lines;
}
Config load_config(const std::filesystem::path& path){
    std::ifstream input(path);if(!input)throw std::runtime_error("Cannot open YAML configuration");
    auto root=YAML::Load(input);
    keys(root,{"version","changer","drives","barcode_filter","read_only","move_media","allow_full_load","allow_startup_unload","continue_on_error","timeout","transport_element","output_dir","log_file","http","cm_update"},"configuration");
    if(!root["version"] || root["version"].as<int>()!=1)throw std::runtime_error("Configuration version must be 1");
    Config c;
    field(root,"changer",c.changer);field(root,"barcode_filter",c.barcode_filter);field(root,"read_only",c.read_only);
    field(root,"move_media",c.move_media);
    field(root,"allow_full_load",c.allow_full_load);
    field(root,"allow_startup_unload",c.allow_startup_unload);
    field(root,"continue_on_error",c.continue_on_error);field(root,"timeout",c.timeout);field(root,"transport_element",c.transport_element);
    field(root,"output_dir",c.output_dir);field(root,"log_file",c.log_file);
    if(!root["drives"].IsSequence())throw std::runtime_error("drives must be a YAML list");
    for(const auto& entry:root["drives"]){
        keys(entry,{"device","element","confirmed_mapping"},"drive");DriveConfig d;
        field(entry,"device",d.device);field(entry,"element",d.element);field(entry,"confirmed_mapping",d.confirmed_mapping);c.drives.push_back(d);
    }
    if(root["http"]){
        const auto http=root["http"];keys(http,{"url","unassigned_url","user","password_env","ca_bundle"},"http");
        field(http,"url",c.url);field(http,"unassigned_url",c.unassigned_url);field(http,"user",c.user);field(http,"password_env",c.password_env);field(http,"ca_bundle",c.ca_bundle);
    }
    if(root["cm_update"]){keys(root["cm_update"],{"barcode"},"CM update");
        if(c.changer.empty() && root["cm_update"]["barcode"])c.cm_barcode=root["cm_update"]["barcode"].as<std::string>();}
    validate_config(c);
    // Resolve paths relative to the config, so scheduled runs do not depend on cwd.
    const auto base=std::filesystem::absolute(path).parent_path();
    for(auto* value:{&c.output_dir,&c.log_file,&c.ca_bundle})if(!value->empty()){
        auto p=std::filesystem::u8path(*value);if(p.is_relative())*value=(base/p).lexically_normal().u8string();
    }
    return c;
}
void save_config(const Config& c,const std::filesystem::path& path){
    validate_config(c);YAML::Node root;
    root["version"]=1;root["changer"]=c.changer;root["read_only"]=c.read_only;
    if(c.changer.empty() && c.cm_barcode)root["cm_update"]["barcode"]=*c.cm_barcode;
    root["move_media"]=c.move_media;
    root["allow_full_load"]=c.allow_full_load;
    root["allow_startup_unload"]=c.allow_startup_unload;
    root["barcode_filter"]=c.barcode_filter;root["output_dir"]=c.output_dir;root["log_file"]=c.log_file;
    root["timeout"]=c.timeout;root["transport_element"]=c.transport_element;root["continue_on_error"]=c.continue_on_error;
    for(const auto& d:c.drives){YAML::Node entry;entry["device"]=d.device;if(d.element>=0)entry["element"]=d.element;
        entry["confirmed_mapping"]=d.confirmed_mapping;root["drives"].push_back(entry);}
    root["http"]["url"]=c.url;root["http"]["unassigned_url"]=c.unassigned_url;root["http"]["user"]=c.user;root["http"]["password_env"]=c.password_env;root["http"]["ca_bundle"]=c.ca_bundle;
    YAML::Emitter emitter;emitter<<root;
    std::ofstream output(path,std::ios::binary|std::ios::trunc);if(!output)throw std::runtime_error("Cannot create YAML configuration");
    output<<"# LTO Squiz. read_only: true prevents writing our user data to CM.\n"
        <<"# Loading, unloading, moving tapes and reading CM are read-only operations.\n"
        <<"# move_media: false optionally limits collection to already-loaded tapes.\n"
        <<"# read_only: false explicitly enables verified Squiz writes to private attribute 0x1700.\n"<<emitter.c_str()<<'\n';
    output.close();if(!output)throw std::runtime_error("Cannot save YAML configuration");
}
}
