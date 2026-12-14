// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/discovery.cpp
 * @brief Discover reader DLLs and route identity, read and explicit write operations.
 * @details Treats malformed, missing-export and unsupported reader modules as diagnostics while continuing discovery. Raw bytes and structured identities cross caller-owned buffers; interpretation stays in libsquiz. Programming uses a separate optional export, explicit permission, bounded plans and isolated-worker routing when present.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "discovery.h"
#include "reader_worker.h"
#include "lto_squiz_detector.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <stdexcept>

namespace squiz {
class ReaderModule {
public:
    HMODULE handle;
    std::wstring label;
    ReaderModule(HMODULE value, std::wstring name) : handle(value), label(std::move(name)) {}
    ~ReaderModule() {
        const auto close=reinterpret_cast<lto_squiz_close_reader_fn>(GetProcAddress(handle,"close_reader"));
        if (close) { try { close(); } catch (...) {} }
        FreeLibrary(handle);
    }
};
namespace {
// Optional detectors may be corrupt, for another architecture, or have missing
// dependencies. Handle the loader's return value without a modal Windows dialog.
class QuietLoader {
    DWORD previous_{};
    bool changed_{};
public:
    QuietLoader() {
        changed_ = SetThreadErrorMode(GetThreadErrorMode() | SEM_FAILCRITICALERRORS |
            SEM_NOOPENFILEERRORBOX, &previous_) != FALSE;
    }
    ~QuietLoader() { if (changed_) SetThreadErrorMode(previous_, nullptr); }
};
void run_cm_probe(Discovery& result, HMODULE module, const std::wstring& label, const DiagnosticSink& record) {
    const auto detect = reinterpret_cast<lto_squiz_detect_cm_fn>(GetProcAddress(module, "detect_cm"));
    if (!detect) {
        result.cm_status = CmStatus::unsupported;
        record(label + L": no detect_cm export; CM detection unavailable.");
    } else {
        record(label + L": detect_cm export present; calling detect_cm for " + result.reader + L".");
        std::array<wchar_t, 1024> details{};
        int32_t cm_status = -1;
        bool cm_threw = false;
        try { cm_status = detect(result.reader.c_str(), details.data(), static_cast<uint32_t>(details.size())); }
        catch (...) { cm_threw = true; record(label + L": detect_cm threw; no return status."); }
        const auto cm_end = std::find(details.begin(), details.end(), L'\0');
        result.cm_status = cm_status == 1 ? CmStatus::detected : cm_status == 0 ? CmStatus::not_detected : CmStatus::error;
        if (cm_end == details.end()) {
            result.cm_status = CmStatus::error;
            result.cm_details = L"Invalid unterminated CM diagnostic from reader DLL.";
        } else result.cm_details.assign(details.begin(), cm_end);
        if (!cm_threw) record(label + L": detect_cm returned " + std::to_wstring(cm_status) + L"; " + result.cm_details);
        if (result.cm_status == CmStatus::detected) {
            const auto get_info = reinterpret_cast<lto_squiz_get_cm_info_fn>(GetProcAddress(module, "get_cm_info"));
            if (get_info) {
                lto_squiz_cm_info info{};
                info.struct_size = sizeof(info);
                int32_t info_status = -1;
                try { info_status = get_info(result.reader.c_str(), &info); } catch (...) {}
                if (info_status == 1 && info.struct_size == sizeof(info) && info.type >= 1 && info.type <= 3) result.cm_info = info;
                record(label + L": get_cm_info returned " + std::to_wstring(info_status) + L".");
            } else record(label + L": no get_cm_info export; structured CM data unavailable.");
        }
    }
}
}
std::filesystem::path executable_directory() {
    std::vector<wchar_t> path(32768);
    const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size()) throw std::runtime_error("Cannot locate executable");
    return std::filesystem::path(std::wstring(path.data(), n)).parent_path();
}
std::filesystem::path reader_directory(const std::filesystem::path& application_directory) {
    return application_directory / L"reader-dll";
}
Discovery discover(const std::filesystem::path& directory, const DiagnosticSink& sink) {
    QuietLoader quiet_loader;
    Discovery result;
    const auto record = [&](const std::wstring& line) {
        result.diagnostics.push_back(line);
        if (sink) sink(line);
    };
    std::vector<std::filesystem::path> candidates;
    std::error_code error;
    std::filesystem::directory_iterator it(directory, error), end;
    if (error) {
        record(L"Cannot enumerate detector directory.");
        return result;
    }
    for (; it != end; it.increment(error)) {
        if (error) break;
        const auto& path = it->path();
        const auto name = path.filename().wstring();
        // Windows ordinal, case-insensitive filename matching and ordering.
        if (name.size() >= 14 &&
            CompareStringOrdinal(name.data(), 10, L"lto-squiz-", 10, TRUE) == CSTR_EQUAL &&
            CompareStringOrdinal(name.data() + name.size() - 4, 4, L".dll", 4, TRUE) == CSTR_EQUAL &&
            it->is_regular_file(error)) candidates.push_back(path);
    }
    if (error) record(L"Detector enumeration was incomplete.");
    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        const auto left = a.filename().wstring(), right = b.filename().wstring();
        const auto order = CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE);
        return order == CSTR_LESS_THAN || (order == CSTR_EQUAL && left < right);
    });
    for (const auto& candidate : candidates)
        record(L"Discovered DLL: " + candidate.filename().wstring());
    if (candidates.empty()) record(L"No detector DLLs discovered.");
    for (const auto& candidate : candidates) {
        const auto path = std::filesystem::absolute(candidate);
        HMODULE module = LoadLibraryExW(path.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto label = path.filename().wstring();
        if (!module) {
            record(label + L": load failed; check export not inspected; Windows error " + std::to_wstring(GetLastError()) + L".");
            continue;
        }
        auto check_reader = reinterpret_cast<lto_squiz_check_fn>(GetProcAddress(module, "check"));
        if (!check_reader) {
            record(label + L": no check export; skipped.");
            FreeLibrary(module);
            continue;
        }
        record(label + L": check export present; calling check.");
        std::array<wchar_t, 512> name{};
        int32_t status = -1;
        bool threw = false;
        try { status = check_reader(name.data(), static_cast<uint32_t>(name.size())); }
        catch (...) { record(label + L": check threw an exception; no return status; skipped."); threw = true; }
        const auto terminator = std::find(name.begin(), name.end(), L'\0');
        const bool hit = status == 1 && name.front() && terminator != name.end();
        if (hit) result.reader.assign(name.begin(), terminator);
        if (!threw) record(label + L": check returned " + std::to_wstring(status) +
            (hit ? L"; match: " + result.reader : status == 0 ? std::wstring(L"; no match.") : std::wstring(L"; invalid result or detector error; skipped.")));
        if (hit) {
            result.reader_module = std::make_shared<ReaderModule>(module, label);
            run_cm_probe(result, module, label, record);
        }
        if (!hit) FreeLibrary(module);
        if (hit) { record(L"Discovery stopped at first match; remaining DLLs were not loaded or checked."); break; }
    }
    return result;
}
Discovery poll_reader(const Discovery& selected, const DiagnosticSink& sink) {
    if (selected.reader_worker) {
        try {
            auto result=selected.reader_worker->poll(sink);
            result.reader_worker=selected.reader_worker;
            return result;
        } catch (const std::exception&) {
            Discovery result; result.reader=selected.reader; result.cm_status=CmStatus::error;
            result.cm_details=L"Reader worker failed or timed out. Retrying on the next poll. See discovery log.";
            return result;
        }
    }
    QuietLoader quiet;
    Discovery result;
    result.reader = selected.reader;
    result.reader_module = selected.reader_module;
    const auto record = [&](const std::wstring& line) {
        result.diagnostics.push_back(line);
        if (sink) sink(line);
    };
    if (result.reader_module) run_cm_probe(result, result.reader_module->handle, result.reader_module->label, record);
    return result;
}
std::wstring notification(const Discovery& result) {
    return result.reader.empty() ? L"No supported RFID reader discovered."
        : L"Discovered RFID reader " + result.reader + L". Ready to scan.";
}

void write_raw_memory(const Discovery& selected,const std::vector<uint8_t>& before,const std::vector<uint8_t>& after,
    const std::vector<uint16_t>& blocks,bool requested,const DiagnosticSink& sink){
    if(!requested)throw std::runtime_error("CM user-data update was not explicitly requested");
    if(before.size()!=16320 || after.size()!=before.size() || blocks.empty() || blocks.size()>247)
        throw std::runtime_error("Invalid raw CM programming plan");
    if(selected.reader_worker){selected.reader_worker->write(selected,before,after,blocks,requested,sink);return;}
    if(!selected.reader_module || !selected.cm_info || selected.cm_status!=CmStatus::detected)
        throw std::runtime_error("No identified CM chip is available for programming");
    const auto write=reinterpret_cast<lto_squiz_write_cm_fn>(GetProcAddress(selected.reader_module->handle,"write_cm"));
    if(!write)throw std::runtime_error("Selected reader DLL does not support CM programming");
    std::array<wchar_t,1024> details{};
    const auto status=write(selected.reader.c_str(),selected.cm_info->serial,before.data(),after.data(),
        static_cast<uint32_t>(before.size()),blocks.data(),static_cast<uint32_t>(blocks.size()),1,details.data(),static_cast<uint32_t>(details.size()));
    details.back()=0;if(sink)sink(details.data());
    if(status!=1)throw std::runtime_error("CM programming failed or unsupported; inspect the log before retrying");
}
std::vector<uint8_t> read_raw_memory(const Discovery& selected, const DiagnosticSink& sink) {
    if (selected.reader_worker) return selected.reader_worker->read(selected,sink);
    if (!selected.reader_module || !selected.cm_info || selected.cm_status != CmStatus::detected)
        throw std::runtime_error("No identified CM chip is available for a raw read");
    const auto read = reinterpret_cast<lto_squiz_read_cm_fn>(GetProcAddress(selected.reader_module->handle, "read_cm"));
    if (!read) throw std::runtime_error("Selected reader DLL does not export read_cm");
    if (sink) sink(L"Calling read_cm in the selected reader DLL.");
    std::vector<uint8_t> memory(65536);
    std::array<wchar_t,1024> details{};
    uint32_t written{};
    int32_t status = -1;
    try { status = read(selected.reader.c_str(), selected.cm_info->serial, memory.data(), static_cast<uint32_t>(memory.size()), &written,
        details.data(), static_cast<uint32_t>(details.size())); } catch (...) {}
    const auto end = std::find(details.begin(), details.end(), L'\0');
    if (sink) sink(L"read_cm returned " + std::to_wstring(status) + L"; " +
        (end == details.end() ? L"invalid diagnostic" : std::wstring(details.begin(), end)));
    if (status != 1 || written < 32 || written > memory.size()) throw std::runtime_error("Raw CM read did not complete; see discovery log");
    memory.resize(written);
    if (!std::equal(std::begin(selected.cm_info->serial), std::end(selected.cm_info->serial), memory.begin()))
        throw std::runtime_error("Raw CM identity does not match the detected chip");
    return memory;
}
std::wstring cm_notification(const Discovery& result) {
    switch (result.cm_status) {
    case CmStatus::detected: return L"CM chip detected.";
    case CmStatus::not_detected: return L"No CM chip detected.";
    case CmStatus::error:
        if (result.cm_details.find(L"SCARD_E_SHARING_VIOLATION") != std::wstring::npos)
            return L"Reader access busy or unavailable. Retrying automatically. See discovery log.";
        return L"CM detection failed. See discovery log.";
    case CmStatus::unsupported: return L"Reader DLL does not support CM detection.";
    default: return {};
    }
}
}
