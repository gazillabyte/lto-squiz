// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/discovery_tests.cpp
 * @brief Validate discovery tests with isolated fixtures.
 * @details Loads temporary synthetic detector DLLs to verify malformed/missing exports, discovery continuation and CM status handling without physical readers. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "discovery.h"
#include "logging.h"
#include "reader_identity.h"
#include <windows.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <algorithm>
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
int wmain(int argc, wchar_t** argv) {
    if (argc != 9) return 2;
    auto application_directory = std::filesystem::temp_directory_path() /
        (L"lto-squiz-tests-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    const auto directory = squiz::reader_directory(application_directory);
    try {
        std::filesystem::create_directories(application_directory);
        std::filesystem::copy_file(argv[3], application_directory / L"lto-squiz-01-parent.dll");
        require(squiz::discover(directory).reader.empty(), "Missing reader-dll must not fall back to the executable directory");
        std::filesystem::create_directory(directory);
        auto log = std::make_unique<squiz::Log>(directory / L"logs-\u65e5\u672c");
        log->write(L"Unicode reader: \u65e5\u672c");
        const auto empty = squiz::discover(directory);
        require(empty.reader.empty(), "Empty directory should miss");
        require(squiz::notification(empty) == L"No supported RFID reader discovered.", "Miss balloon changed");
        std::filesystem::copy_file(argv[3], directory / L"lto-squiz-90-later.dll");
        std::filesystem::copy_file(argv[2], directory / L"lto-squiz-20-hit.dll");
        std::filesystem::copy_file(argv[1], directory / L"lto-squiz-10-miss.dll");
        std::filesystem::copy_file(argv[4], directory / L"lto-squiz-15-invalid.dll");
        std::filesystem::copy_file(argv[5], directory / L"lto-squiz-05-no-export.dll");
        std::ofstream(directory / L"lto-squiz-00-broken.dll") << "invalid PE image";
        std::filesystem::copy_file(argv[3], directory / L"unrelated.dll");
        const auto previous_mode = GetThreadErrorMode();
        auto hit = squiz::discover(directory, [&](const auto& line) { log->write(line); });
        require(GetThreadErrorMode() == previous_mode, "Loader must restore the thread error mode");
        require(hit.reader == L"First reader", "Wrong first match");
        require(hit.cm_status == squiz::CmStatus::unsupported, "A reader-only DLL must remain supported without detect_cm");
        const auto has = [&](const wchar_t* text) {
            return std::any_of(hit.diagnostics.begin(), hit.diagnostics.end(), [&](const auto& line) { return line.find(text) != std::wstring::npos; });
        };
        require(has(L"no check export; skipped"), "Missing check must be skipped");
        require(has(L"10-miss.dll: check returned 0"), "Miss status missing");
        require(has(L"15-invalid.dll: check returned 1; invalid result"), "Invalid name not checked");
        require(has(L"20-hit.dll: check returned 1; match: First reader"), "Match status missing");
        require(has(L"Discovered DLL: lto-squiz-90-later.dll"), "Every DLL should be logged");
        require(!has(L"90-later.dll: check export present"), "Must stop before later hit");
        require(hit.diagnostics.front().find(L"00-broken") != std::wstring::npos, "Filename ordering failed");
        std::ifstream input(log->path(), std::ios::binary);
        const std::string logged((std::istreambuf_iterator<char>(input)), {});
        require(logged.find(u8"Unicode reader: \u65e5\u672c") != std::string::npos, "Log must support Unicode paths and UTF-8 names");
        require(logged.find("check export present") != std::string::npos && logged.find("check returned 0") != std::string::npos &&
            logged.find("check returned 1") != std::string::npos && logged.find("no check export; skipped") != std::string::npos,
            "File log must contain export checks and return statuses");
        input.close();
        const squiz::CmStatus expected[] = {squiz::CmStatus::detected, squiz::CmStatus::not_detected, squiz::CmStatus::error};
        for (int i = 0; i < 3; ++i) {
            const auto cm_directory = application_directory / (L"cm-" + std::to_wstring(i));
            std::filesystem::create_directory(cm_directory);
            std::filesystem::copy_file(argv[6+i], cm_directory / L"lto-squiz-10-cm.dll");
            std::filesystem::copy_file(argv[3], cm_directory / L"lto-squiz-90-later.dll");
            const auto cm = squiz::discover(cm_directory);
            require(cm.reader == L"First reader", "CM probe must not alter reader selection");
            require(cm.cm_status == expected[i], "CM export result was not propagated");
            require(cm.cm_details == L"Fixture CM diagnostic.", "CM export was not called on the checked DLL with its reader name");
            require(std::none_of(cm.diagnostics.begin(), cm.diagnostics.end(), [](const auto& line) {
                return line.find(L"90-later.dll: check export present") != std::wstring::npos;
            }), "CM miss/error must not cause a later reader DLL to load");
        }
        require(squiz::notification(hit) == L"Discovered RFID reader First reader. Ready to scan.", "Hit balloon changed");
        require(squiz::supported_instance(L"USB\\VID_072F&PID_2200\\123"), "Observed reader rejected");
        require(squiz::supported_instance(L"usb\\vid_072f&pid_2200&REV_0214\\123"), "Case/revision rejected");
        require(!squiz::supported_instance(L"USB\\VID_072F&PID_22001\\123"), "Partial PID accepted");
        require(!squiz::supported_instance(L"USB\\VID_1234&PID_2200\\123"), "Unrelated vendor accepted");
        require(!squiz::supported_instance(L"ACS ACR122 0"), "Name-only match accepted");
        // The rotating sink holds its log open until Log is destroyed.
        hit.reader_module.reset();
        log.reset();
        std::filesystem::remove_all(application_directory);
        std::cout << "Discovery integration and hardware identity checks passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::error_code ignored;
        std::filesystem::remove_all(application_directory, ignored);
        std::cerr << e.what() << '\n';
        return 1;
    }
}
