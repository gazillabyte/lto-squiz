// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>
#include <optional>
#include <cstdint>
namespace squiz {
struct JsonGridNode {
    std::string name, value, description;
    std::vector<JsonGridNode> children;
    bool numeric{};
    std::optional<uint64_t> mount_number;
    bool boolean{};
};
bool json_grid_is_ltfs(const std::vector<JsonGridNode>& nodes);
std::string json_grid_display_value(const JsonGridNode& node);
std::vector<JsonGridNode> json_grid_nodes(const std::string& json);
}
