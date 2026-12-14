// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/manufacturer_icons.h
 * @brief Map manufacturer identities to supplied resource artwork.
 * @details Normalizes known tape/drive manufacturer names and chooses a stable icon identifier, with an explicit unknown fallback. Property grids place the icon beside the value; detached windows may reuse the tape icon. The mapping does not change report values or infer cartridge identity.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include "json_grid.h"
namespace squiz {
unsigned manufacturer_icon_id(const std::string& manufacturer);
unsigned tape_manufacturer_icon_id(const std::vector<JsonGridNode>& nodes);
}
