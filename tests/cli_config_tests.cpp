// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/cli_config_tests.cpp
 * @brief Validate cli config tests with isolated fixtures.
 * @details Uses temporary synthetic YAML to verify defaults, strict settings, distinct mappings, barcode limits, relative paths and explicit CM permission without device access. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
// Synthetic configuration only; no device access.
#include "cli_config.h"
#include <fstream>
#include <iostream>
using namespace squiz::cli;
namespace {
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
template<class F> void rejects(F f){bool rejected=false;try{f();}catch(...){rejected=true;}check(rejected,"Unsafe configuration accepted");}
}
int main(){
    const auto directory=std::filesystem::temp_directory_path()/"lto-squiz-synthetic-yaml-tests";
    std::filesystem::create_directories(directory);const auto path=directory/"config.yaml";
    try{
        Config c;c.changer="synthetic-changer";c.drives={{"synthetic-drive",256,true},{"synthetic-drive-2",257,true}};
        c.barcode_filter="!(CLN*)*";c.url="https://example.invalid/cm";c.user="synthetic";c.unassigned_url="https://EXAMPLE.invalid:443/api/v1/tapes/unassigned";
        const auto plan=describe_plan(c);std::string text;for(const auto& line:plan)text+=line+"\n";
        check(text.find("synthetic-changer")!=std::string::npos && text.find("synthetic-drive")!=std::string::npos && text.find("disabled (read-only)")!=std::string::npos,"Startup plan omitted devices or write policy");
        check(text.find(c.url)==std::string::npos && text.find("password")==std::string::npos,"Startup plan exposed endpoint or credential details");
        save_config(c,path);auto loaded=load_config(path);
        check(loaded.read_only && loaded.move_media && loaded.drives.size()==2,"Default CM read-only must allow media movement");
        check(!loaded.allow_startup_unload,"Startup unload permission must default to No");
        check(!loaded.allow_full_load,"Full header loading must default to disallowed");
        c.allow_full_load=true;save_config(c,path);check(load_config(path).allow_full_load,"Full-load permission was not retained");c.allow_full_load=false;
        c.allow_startup_unload=true;save_config(c,path);check(load_config(path).allow_startup_unload,"Startup unload permission was not retained");
        check(loaded.drives[1].element==257 && loaded.url==c.url && loaded.unassigned_url==c.unassigned_url,"YAML settings lost");
        check(std::filesystem::u8path(loaded.output_dir)==directory/"cm-reports","Relative output path not resolved from YAML");
        c.move_media=false;save_config(c,path);loaded=load_config(path);
        check(loaded.read_only && !loaded.move_media,"Disabling movement changed CM read-only mode");
        c.read_only=false;save_config(c,path);check(!load_config(path).read_only,"Explicit CM update permission was not retained");c.read_only=true;
        c.cm_barcode="TEST001";save_config(c,path);check(!load_config(path).cm_barcode,"Library config must not save a shared barcode");c.cm_barcode.reset();
        Config standalone;standalone.drives={{"synthetic-standalone",-1,false}};standalone.cm_barcode="TEST001";
        save_config(standalone,path);check(load_config(path).cm_barcode==standalone.cm_barcode,"Stand-alone Squiz barcode setting lost");
        standalone.cm_barcode="12345678901";rejects([&]{validate_config(standalone);});
        c.drives.push_back(c.drives.front());rejects([&]{validate_config(c);});c.drives.pop_back();
        c.drives[1].element=256;rejects([&]{validate_config(c);});c.drives[1].element=257;
        c.timeout=0;rejects([&]{validate_config(c);});c.timeout=300;
        auto only=c;only.url.clear();validate_config(only);
        only.user.clear();rejects([&]{validate_config(only);});
        auto mismatch=c;mismatch.unassigned_url="https://other.invalid/list";rejects([&]{validate_config(mismatch);});
        mismatch.unassigned_url="https://example.invalid:8443/list";rejects([&]{validate_config(mismatch);});
        c.url="http://example.invalid";rejects([&]{validate_config(c);});
        {std::ofstream out(path);out<<"version: 1\ndrives:\n  - device: synthetic-drive\nhttp:\n  password: secret\n";}
        rejects([&]{load_config(path);});
        {std::ofstream out(path);out<<"version: 1\ndrives:\n  - device: synthetic-drive\n";}
        check(load_config(path).read_only && load_config(path).move_media,"Missing settings must default to CM read-only with media movement");
        {std::ofstream out(path);out<<"version: 1\nread_ony: false\ndrives:\n  - device: synthetic-drive\n";}
        rejects([&]{load_config(path);});
        using squiz::scsi::barcode_matches;
        check(barcode_matches("DATA01L5","*") && barcode_matches("","*"),"Match-all filter failed");
        check(barcode_matches("DATA01L5","DATA??L[5-9]"),"fnmatch wildcard or range failed");
        check(!barcode_matches("CLN001L1","!(CLN*)*") && barcode_matches("DATA01L5","!(CLN*)*"),"Cleaning exclusion failed");
        check(!barcode_matches("CLN001L1","!(CLN*)"),"Whole-pattern negation failed");
        rejects([&]{barcode_matches("DATA","!(CLN*");});
        {std::ofstream out(path);out<<"version: 1\nread_only: true\nread_only: false\ndrives:\n  - device: synthetic-drive\n";}
        rejects([&]{load_config(path);});
        std::filesystem::remove(path);std::filesystem::remove(directory);
        std::cout<<"YAML validation, defaults, drive selection and barcode filters passed.\n";return 0;
    }catch(const std::exception& e){std::filesystem::remove(path);std::filesystem::remove(directory);std::cerr<<e.what()<<'\n';return 1;}
}
