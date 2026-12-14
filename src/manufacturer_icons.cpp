// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/manufacturer_icons.cpp
 * @brief Map manufacturer identities to supplied resource artwork.
 * @details Normalizes known tape/drive manufacturer names and chooses a stable icon identifier, with an explicit unknown fallback. Property grids place the icon beside the value; detached windows may reuse the tape icon. The mapping does not change report values or infer cartridge identity.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "manufacturer_icons.h"
#include "app_resources.h"
namespace squiz {
unsigned manufacturer_icon_id(const std::string& manufacturer) {
    // CM identifiers are padded ASCII. Ignore spacing/punctuation, but never
    // guess a manufacturer from a partial prefix or a different corporate era.
    std::string key;
    for (unsigned char ch:manufacturer) {
        if (ch>='A' && ch<='Z') key+=static_cast<char>(ch-'A'+'a');
        else if ((ch>='a' && ch<='z') || (ch>='0' && ch<='9')) key+=static_cast<char>(ch);
    }
    if (key=="hewlettpackard" || key=="hewlettpackardcompany") key="hp";
    else if (key=="hewlettpackardenterprise") key="hpe";
    else if (key=="fuji" || key=="fujifilmcorporation") key="fujifilm";
    else if (key=="ibmcorp" || key=="ibmcorporation" || key=="internationalbusinessmachines") key="ibm";
    else if (key=="hitachimaxell") key="maxell";
    else if (key=="spectralogic") key="spectra";
    else if (key=="overlandstorage") key="overland";
    else if (key=="sunmicrosystems") key="sun";
    else if (key=="tandbergstorageasa") key="tandbergstorage";
    else if (key=="tandbergdata") key="tandberg";
#define MANUFACTURER_ICON(name,id,file) if (key==name) return id;
#include "manufacturer_icons.inc"
#undef MANUFACTURER_ICON
    return IDI_MFR_UNKNOWN;
}
unsigned tape_manufacturer_icon_id(const std::vector<JsonGridNode>& nodes) {
    for (const auto& section:nodes) if (section.name=="tape")
        for (const auto& field:section.children) if (field.name=="manufacturer" && field.children.empty())
            return manufacturer_icon_id(field.value);
    return IDI_MFR_UNKNOWN;
}
}
