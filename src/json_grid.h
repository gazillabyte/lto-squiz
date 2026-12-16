// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/json_grid.h
 * @brief Convert report JSON into display-only property-grid nodes.
 * @details Preserves the report schema while deriving human-readable values, numeric grouping, mount labels and LTFS indicators. JSON traversal does not access devices or alter cartridge data; UI controls consume the resulting tree and resource-backed labels/descriptions.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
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
/// Return the recorded LTO generation, or zero for missing or invalid data.
unsigned json_grid_generation(const std::vector<JsonGridNode>& nodes);
bool json_grid_is_ltfs(const std::vector<JsonGridNode>& nodes);
std::string json_grid_display_value(const JsonGridNode& node);
std::vector<JsonGridNode> json_grid_nodes(const std::string& json);
}
