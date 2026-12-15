// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/json_grid_tests.cpp
 * @brief Validate json grid tests with isolated fixtures.
 * @details Checks JSON traversal, presentation-only number grouping, mount labels and LTFS indicators using synthetic reports; no live cartridge data is loaded. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "json_grid.h"
#include "manufacturer_icons.h"
#include "app_resources.h"
#include <iostream>
#include <stdexcept>
void require(bool okay,const char* message) { if (!okay) throw std::runtime_error(message); }
int main() {
    try {
        require(squiz::manufacturer_icon_id(" FUJIFILM ")==IDI_MFR_FUJIFILM,"Padded CM manufacturer did not match");
        require(squiz::manufacturer_icon_id("Hewlett-Packard")==IDI_MFR_HP && squiz::manufacturer_icon_id("Hewlett Packard Enterprise")==IDI_MFR_HPE,"HP/HPE identities were conflated");
        require(squiz::manufacturer_icon_id("Tandberg Storage ASA")==IDI_MFR_TANDBERG_STORAGE && squiz::manufacturer_icon_id("TANDBERG")==IDI_MFR_TANDBERG,"Tandberg variants did not match");
        require(squiz::manufacturer_icon_id("Unknown vendor")==IDI_MFR_UNKNOWN && squiz::manufacturer_icon_id("")==IDI_MFR_UNKNOWN,"Unknown manufacturer fallback failed");
        const auto brands=squiz::json_grid_nodes(R"({"tape":{"manufacturer":"FUJIFILM"},"usage":[{"drive":{"manufacturer":"HP"}}]})");
        require(squiz::tape_manufacturer_icon_id(brands)==IDI_MFR_FUJIFILM,"Drive brand replaced tape brand");
        require(squiz::tape_manufacturer_icon_id(squiz::json_grid_nodes(R"({"drive":{"manufacturer":"HP"}})"))==IDI_MFR_UNKNOWN,"Missing tape manufacturer was guessed from drive");
        const auto nodes=squiz::json_grid_nodes(u8R"({"reader":"\u65e5\u672c","tape":{"ltogeneration":4,"usagecount":"0"},"usage":[{"stats":{"errors":0,"valid":false,"count":"9007199254740993"}}],"empty":[],"missing":null})");
        require(nodes.size()==5 && nodes[0].name=="reader" && nodes[0].value==u8"\u65e5\u672c","Unicode/order failed");
        require(nodes[1].name=="tape" && nodes[1].children[0].name=="ltogeneration" && nodes[1].children[0].value=="4" && nodes[1].children[1].value=="0","Nested tape fields failed");
        const auto& snapshot=nodes[2].children[0];
        require(snapshot.name=="[0]" && snapshot.children[0].name=="stats","Array hierarchy failed");
        const auto& stats=snapshot.children[0].children;
        require(stats[0].value=="0" && stats[1].value=="false" && stats[2].value=="9007199254740993","Values lost type or precision");
        require(stats[0].description.find("$[\"usage\"][0][\"stats\"][\"errors\"]")!=std::string::npos,"JSON path failed");
        require(nodes[3].value=="[]" && nodes[4].value=="null","Empty/null values hidden");
        const auto numbers=squiz::json_grid_nodes(R"({"number":1202,"negative":-1234567,"fraction":1234.5,"huge":18446744073709551615,"datasetswritten":"9007199254740993","usagecount":"1202","manufacturedate":"20140416","serial":"1234567890","chipid":"12345678"})");
        require(squiz::json_grid_display_value(numbers[0])=="1,202" && numbers[0].value=="1202","Integer display/source changed");
        require(squiz::json_grid_display_value(numbers[1])=="-1,234,567" && squiz::json_grid_display_value(numbers[2])=="1,234.5","Signed/decimal display failed");
        require(squiz::json_grid_display_value(numbers[3])=="18,446,744,073,709,551,615" && squiz::json_grid_display_value(numbers[4])=="9,007,199,254,740,993","Large counter precision lost");
        require(squiz::json_grid_display_value(numbers[5])=="1,202","String counter not grouped");
        for (size_t i=6;i<numbers.size();++i) require(squiz::json_grid_display_value(numbers[i])==numbers[i].value,"Identifier/date was grouped");
        const auto mounts=squiz::json_grid_nodes(R"({"tape":{"usagecount":"5"},"usage":[{}, {}, {}]})");
        require(mounts[1].children[0].mount_number==5 && mounts[1].children[1].mount_number==4 && mounts[1].children[2].mount_number==3,"Mount numbering failed");
        const auto zero=squiz::json_grid_nodes(R"({"tape":{"usagecount":0},"usage":[{},{}]})");
        require(zero[1].children[0].mount_number==0 && !zero[1].children[1].mount_number,"Mount numbering underflowed");
        const auto gaps=squiz::json_grid_nodes(R"({"tape":{"usagecount":"12"},"usage":[{"mountsago":0},{"mountsago":2}]})");
        require(gaps[1].children[0].mount_number==12 && gaps[1].children[1].mount_number==10,"MAM drive-history gaps lost in mount labels");
        const auto bytes=squiz::json_grid_nodes(R"({"tape":{"capacity":{"maximumbytes":"104857600"}}})");
        require(squiz::json_grid_display_value(bytes[0].children[0].children[0])=="104,857,600","String byte counters were not grouped");
        for (const auto* count:{"null","-1","1.5","\"18446744073709551616\"","\"unknown\""}) {
            const auto invalid=squiz::json_grid_nodes(std::string("{\"tape\":{\"usagecount\":")+count+"},\"usage\":[{}]}");
            require(!invalid[1].children[0].mount_number,"Invalid mount count accepted");
        }
        const auto missing=squiz::json_grid_nodes(R"({"tape":{},"usage":[{}]})");
        require(!missing[1].children[0].mount_number,"Missing usage count invented a mount number");
        const auto recorded=squiz::json_grid_nodes(R"({"tape":{"usagecount":"15"},"usage":[{"stats":{"threadcount":15}},{"stats":{"threadcount":12}}]})");
        require(recorded[1].children[0].mount_number==15 && recorded[1].children[1].mount_number==12,"Recorded mount count was replaced by assumed consecutive position");
        require(squiz::json_grid_is_ltfs(squiz::json_grid_nodes(R"({"tape":{"ltogeneration":6},"ltfs":{"isltfs":true}})")),"Positive LTFS badge missing");
        for (const auto* json:{R"({"tape":{"ltogeneration":4},"ltfs":{"isltfs":true}})",R"({"tape":{"ltogeneration":6}})",R"({"tape":{"ltogeneration":6},"ltfs":{"isltfs":false}})",R"({"tape":{"ltogeneration":6},"ltfs":{"isltfs":"true"}})"}) require(!squiz::json_grid_is_ltfs(squiz::json_grid_nodes(json)),"Unverified LTFS badge shown");
        require(squiz::json_grid_is_ltfs(squiz::json_grid_nodes(R"({"tape":{"ltogeneration":6,"app":{"ltfs":{"isltfs":true}}}})")),"Nested LTFS badge missing");
        const auto dates=squiz::json_grid_nodes(R"({"scantimestamp":1797216609,"lastscantimestamp":1797216609,"dispatchtimestamp":0,"serial":1797216609})");
        require(squiz::json_grid_display_value(dates[0]).find(":")!=std::string::npos && squiz::json_grid_display_value(dates[0])==squiz::json_grid_display_value(dates[1]),"Epoch timestamps not displayed consistently as local time");
        require(dates[0].value=="1797216609" && squiz::json_grid_display_value(dates[2])=="0","Display conversion changed raw epoch or invented an unassigned date");
        bool rejected=false; try { squiz::json_grid_nodes("invalid"); } catch (...) { rejected=true; }
        require(rejected,"Malformed JSON accepted");
        std::cout << "JSON property tree checks passed.\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
