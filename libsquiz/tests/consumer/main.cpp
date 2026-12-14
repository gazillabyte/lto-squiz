// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file libsquiz/tests/consumer/main.cpp
 * @brief Validate main with isolated fixtures.
 * @details Links an independent consumer against the installed libsquiz SDK to verify exported include paths, transitive JSON dependency and report construction without source-tree headers. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include <squiz/squiz.hpp>
#include <exception>
int main() {
    const squiz::MamAttributes attributes{{0x0400,{1,{'T','E','S','T',' ',' ',' ',' '}}}};
    const squiz::CmCapture capture{"Synthetic reader","synthetic-event","2020-01-01T00:00:00Z",{},0};
    try {
        const auto report = squiz::ReportBuilder{}.from_mam_attributes(attributes,capture);
        return report.at("tape").at("manufacturer")=="TEST" &&
            report.at("creator")=="LTO Squiz" ? 0 : 1;
    } catch(const std::exception&) { return 1; }
}
