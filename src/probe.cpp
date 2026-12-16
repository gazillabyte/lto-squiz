// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/probe.cpp
 * @brief Run the desktop reader diagnostic executable.
 * @details Exercises discovery, identity reporting and reader diagnostics outside the tray UI. It uses the same reader framework and log rather than interpreting application pages inside a DLL. Diagnostic output is local runtime evidence and is not a reusable cartridge fixture.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "discovery.h"
#include "logging.h"
#include <iostream>
#include <fstream>
#include <windows.h>
#include <winscard.h>
#include <tlhelp32.h>
#include "tray_commands.h"
namespace {
int stop_tray() {
    const auto window=FindWindowW(L"GazillaByte.LTOSquiz.Tray",nullptr);
    if (!window) {
        const auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
        if (snapshot==INVALID_HANDLE_VALUE) return 2;
        struct Snapshot { HANDLE value; ~Snapshot() { CloseHandle(value); } } close{snapshot};
        PROCESSENTRY32W entry{};entry.dwSize=sizeof(entry);
        if (Process32FirstW(snapshot,&entry)) do {
            if (_wcsicmp(entry.szExeFile,L"lto-squiz.exe")!=0) continue;
            const auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID);
            if (!process) continue;
            wchar_t path[32768]{};DWORD size=static_cast<DWORD>(std::size(path));
            const bool ours=QueryFullProcessImageNameW(process,0,path,&size) &&
                _wcsicmp(path,(squiz::executable_directory()/L"lto-squiz.exe").c_str())==0;
            CloseHandle(process);
            if (ours) { std::wcerr << L"LTO Squiz is still running without a tray window; close settings or wait for reader shutdown.\n";return 2; }
        } while (Process32NextW(snapshot,&entry));
        return 0;
    }
    DWORD pid{}; GetWindowThreadProcessId(window,&pid);
    const auto process=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!process) return 2;
    struct Process { HANDLE value; ~Process() { CloseHandle(value); } } close{process};
    wchar_t path[32768]{}; DWORD size=static_cast<DWORD>(std::size(path));
    const auto expected=(squiz::executable_directory()/L"lto-squiz.exe").wstring();
    if (!QueryFullProcessImageNameW(process,0,path,&size) || _wcsicmp(path,expected.c_str())!=0) return 2;
    if (!PostMessageW(window,WM_CLOSE,0,0)) return 2;
    return WaitForSingleObject(process,45000)==WAIT_OBJECT_0 ? 0 : 2;
}
int reader_status() {
    std::wcout << std::unitbuf;
    SCARDCONTEXT context{};
    std::wcout << L"Establishing PC/SC context...\n";
    auto status = SCardEstablishContext(SCARD_SCOPE_USER,nullptr,nullptr,&context);
    if (status != SCARD_S_SUCCESS) return 2;
    struct Context { SCARDCONTEXT value; ~Context() { SCardReleaseContext(value); } } release{context};
    DWORD size{};
    std::wcout << L"Enumerating PC/SC readers...\n";
    if (SCardListReadersW(context,nullptr,nullptr,&size) != SCARD_S_SUCCESS) return 1;
    std::vector<wchar_t> readers(size);
    if (SCardListReadersW(context,nullptr,readers.data(),&size) != SCARD_S_SUCCESS) return 2;
    for (auto* name = readers.data(); *name; name += wcslen(name)+1) {
        if (std::wstring(name).find(L"ACR122") == std::wstring::npos) continue;
        SCARD_READERSTATEW state{}; state.szReader = name;
        std::wcout << L"Querying status: " << name << L"...\n";
        status = SCardGetStatusChangeW(context,0,&state,1);
        std::wcout << name << L": status 0x" << std::hex << static_cast<uint32_t>(status)
            << L", state 0x" << state.dwEventState << std::dec << L", ATR bytes " << state.cbAtr << L'\n';
        if (state.dwEventState & SCARD_STATE_UNAVAILABLE) std::wcout << L"Windows reports the reader unavailable.\n";
        if (state.dwEventState & SCARD_STATE_EXCLUSIVE) std::wcout << L"Windows reports exclusive use by another application.\n";
        if (state.dwEventState & SCARD_STATE_INUSE) std::wcout << L"Windows reports shared use by another application.\n";
        // Do not negotiate a card protocol during a reader-status check. A
        // competing client/driver can block that negotiation indefinitely.
        for (DWORD mode : {SCARD_SHARE_DIRECT}) {
            SCARDHANDLE handle{}; DWORD protocol{};
            std::wcout << L"Connecting in mode " << mode << L"...\n";
            status = SCardConnectW(context,name,mode,mode == SCARD_SHARE_DIRECT ? 0 : SCARD_PROTOCOL_T0|SCARD_PROTOCOL_T1,&handle,&protocol);
            std::wcout << L"Connection mode " << mode << L": 0x" << std::hex << static_cast<uint32_t>(status) << L", protocol " << protocol << std::dec << L'\n';
            if (status == SCARD_S_SUCCESS) SCardDisconnect(handle,SCARD_LEAVE_CARD);
        }
    }
    return 0;
}
}
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 2 && wcscmp(argv[1],L"--close-all-windows") == 0) {
            const auto window=FindWindowW(L"GazillaByte.LTOSquiz.Tray",nullptr);
            return window && PostMessageW(window,squiz::close_all_windows_message,0,0) ? 0 : 2;
        }
        if (argc == 2 && wcscmp(argv[1],L"--check-now") == 0) {
            const auto window=FindWindowW(L"GazillaByte.LTOSquiz.Tray",nullptr);
            if (!window || !PostMessageW(window,squiz::check_now_message,0,0)) return 2;
            std::wcout << L"Manual scan requested. Check the completion balloon or log for the result.\n";
            return 0;
        }
        if (argc == 2 && wcscmp(argv[1],L"--stop-tray") == 0) return stop_tray();
        if (argc == 2 && wcscmp(argv[1],L"--reader-status") == 0) return reader_status();
        squiz::Log log;
        log.write(L"LTO Squiz 1.0.4 diagnostic probe launch.");
        auto directory = squiz::reader_directory(squiz::executable_directory());
        std::filesystem::path raw_output;
        for (int i=1;i<argc;++i) {
            if (wcscmp(argv[i],L"--reader-directory")==0 && i+1<argc) directory=argv[++i];
            else if (wcscmp(argv[i],L"--read-raw")==0 && i+1<argc) raw_output=argv[++i];
            else throw std::runtime_error("Usage: lto-squiz-probe [--reader-directory path] [--read-raw output.bin]");
        }
        log.write(L"Detector directory: " + directory.wstring());
        const auto result = squiz::discover(directory, [&](const auto& line) { log.write(line); });
        for (const auto& line : result.diagnostics) std::wcout << line << L'\n';
        std::wcout << squiz::notification(result) << L'\n';
        log.write(squiz::notification(result));
        if (!squiz::cm_notification(result).empty()) {
            std::wcout << squiz::cm_notification(result) << L'\n';
            log.write(squiz::cm_notification(result));
        }
        if (!raw_output.empty()) {
            const auto memory = squiz::read_raw_memory(result, [&](const auto& line) { log.write(line); std::wcout << line << L'\n'; });
            std::ofstream output(raw_output, std::ios::binary | std::ios::trunc);
            output.exceptions(std::ios::badbit | std::ios::failbit);
            output.write(reinterpret_cast<const char*>(memory.data()), static_cast<std::streamsize>(memory.size()));
            std::wcout << L"Raw CM bytes saved: " << memory.size() << L'\n';
        }
        std::wcout << L"Log: " << log.path().wstring() << L'\n';
        return result.reader.empty() ? 1 : 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 2; }
}
