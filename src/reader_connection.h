// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/reader_connection.h
 * @brief Manage exclusive reader sessions and deterministic release.
 * @details Encapsulates connection/reconnection transitions behind injectable platform calls. Session begin/end hooks suspend and restore firmware polling, while transport faults invalidate retained handles. Tests can reproduce access and cleanup failures without opening a physical reader.
 *
 * Declarations document caller responsibilities and ownership at the interface boundary.
 */
#pragma once
#include <windows.h>
#include <winscard.h>
#include <functional>
#include <cstdint>
#include <string>
#include <vector>
namespace squiz {
struct ReaderConnectionApi {
    std::function<LONG(SCARDCONTEXT*)> establish;
    std::function<LONG(SCARDCONTEXT,const std::wstring&,std::wstring&)> identity;
    std::function<bool(const std::wstring&)> accepts;
    std::function<LONG(SCARDCONTEXT,const std::wstring&,SCARDHANDLE*)> connect;
    std::function<void(SCARDHANDLE,std::vector<uint8_t>&)> prepare;
    std::function<void(SCARDHANDLE,const std::vector<uint8_t>&)> restore;
    std::function<void(SCARDHANDLE)> disconnect;
    std::function<void(SCARDCONTEXT)> release;
};
// No API calls in the destructor: DLL static destruction runs under loader
// lock. The host explicitly calls close_reader before FreeLibrary instead.
class ReaderConnection final {
    SCARDCONTEXT context_{};
    SCARDHANDLE handle_{};
    std::wstring reader_;
    std::vector<uint8_t> saved_;
    bool prepared_{}, usable_{};
public:
    ReaderConnection()=default;
    ReaderConnection(const ReaderConnection&)=delete;
    ReaderConnection& operator=(const ReaderConnection&)=delete;
    LONG ensure(const std::wstring&,const ReaderConnectionApi&);
    void close(const ReaderConnectionApi&) noexcept;
    void invalidate() noexcept { usable_=false; }
    SCARDHANDLE handle() const noexcept { return handle_; }
};
}
