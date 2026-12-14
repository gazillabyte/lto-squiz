// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/reader_connection.cpp
 * @brief Manage exclusive reader sessions and deterministic release.
 * @details Encapsulates connection/reconnection transitions behind injectable platform calls. Session begin/end hooks suspend and restore firmware polling, while transport faults invalidate retained handles. Tests can reproduce access and cleanup failures without opening a physical reader.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "reader_connection.h"
#include <utility>
namespace squiz {
LONG ReaderConnection::ensure(const std::wstring& reader,const ReaderConnectionApi& api) {
    if (handle_ && usable_ && reader_==reader) return SCARD_S_SUCCESS;
    close(api);
    try {
    auto status=api.establish(&context_);
    if (status!=SCARD_S_SUCCESS) { context_=0; return status; }
    std::wstring instance;
    status=api.identity(context_,reader,instance);
    if (status!=SCARD_S_SUCCESS || !api.accepts(instance)) {
        close(api); return status==SCARD_S_SUCCESS ? SCARD_E_READER_UNAVAILABLE : status;
    }
    status=api.connect(context_,reader,&handle_);
    if (status!=SCARD_S_SUCCESS) { handle_=0; close(api); return status; }
    reader_=reader; usable_=true;
    if (api.prepare) { api.prepare(handle_,saved_); prepared_=true; }
    return SCARD_S_SUCCESS;
    } catch (...) {
        usable_=false; close(api); throw;
    }
}
void ReaderConnection::close(const ReaderConnectionApi& api) noexcept {
    const auto handle=std::exchange(handle_,0);
    const auto context=std::exchange(context_,0);
    const bool restore=std::exchange(prepared_,false) && usable_;
    usable_=false; reader_.clear();
    auto saved=std::move(saved_); saved_.clear();
    // A failed transport is not safe for additional configuration commands.
    // Still attempt both PC/SC cleanup calls even if restoration fails.
    if (handle && restore && api.restore) { try { api.restore(handle,saved); } catch (...) {} }
    if (handle) { try { api.disconnect(handle); } catch (...) {} }
    if (context) { try { api.release(context); } catch (...) {} }
}
}
