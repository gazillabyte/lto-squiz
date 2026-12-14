// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/cli_wizard_driver.cpp
 * @brief Validate cli wizard driver with isolated fixtures.
 * @details Substitutes discovered devices and changer inventory for PTY questionnaire tests; attempted physical, movement-enabled or update-enabled device access is refused. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
// Synthetic hardware for exercising the real curses wizard. Never opens devices.
#include "cli_config.h"
#include <algorithm>
#include <cstdlib>
namespace squiz::scsi {
namespace {
void be16(Bytes& b,size_t p,size_t v){b[p]=uint8_t(v>>8);b[p+1]=uint8_t(v);}
void be24(Bytes& b,size_t p,size_t v){b[p]=uint8_t(v>>16);be16(b,p+1,v);}
class Changer final:public Device {
public:
    Reply execute(const Bytes& cdb,size_t allocation,unsigned) override {
        if(cdb.at(0)!=0xB8)throw std::runtime_error("Wizard attempted a non-inventory SCSI command");
        Bytes data(8);size_t count{};
        const auto page=[&](uint8_t type,uint16_t address){
            const auto p=data.size();data.resize(p+20);data[p]=type;be16(data,p+2,12);be24(data,p+5,12);
            be16(data,p+8,address);data[p+10]=8;++count;
        };
        if(cdb[6]!=1){page(1,1);page(2,16);}page(4,257);if(std::getenv("SQUIZ_TEST_TWO_DRIVES"))page(4,258);
        be16(data,2,count);be24(data,5,data.size()-8);data.resize(std::min(data.size(),allocation));return {data,{},0};
    }
};
}
std::unique_ptr<Device> open_device(const std::string& path,bool movement,bool updates){
    if(path!="synthetic-changer" || movement || updates)throw std::runtime_error("Wizard tried to open a physical or movement-enabled device");
    return std::make_unique<Changer>();
}
}
namespace squiz::cli {
std::vector<DiscoveredDevice> discover_devices(){
    std::vector<DiscoveredDevice> found={{"synthetic-changer",{"TEST","LIBRARY","1","SYNTHETIC-LIB",8,{}},{}},
        {"synthetic-drive",{"TEST","DRIVE","1","SYNTHETIC-DRIVE",1,{}},{}}};
    if(std::getenv("SQUIZ_TEST_TWO_DRIVES"))found.push_back({"synthetic-drive-2",{"TEST","DRIVE","1","SYNTHETIC-DRIVE-2",1,{}},{}});
    return found;
}
}
int main(){return squiz::cli::configure_interactive();}
