// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/reader_worker_client.cpp
 * @brief Marshal reader operations to an isolated child process.
 * @details Validates returned discovery and raw-memory identity, translates worker errors and provides bounded calls. Programming requires explicit permission plus a selected chip and is not cancelled midway by the normal closing flag; errors are propagated without automatic replay of the write request.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "reader_worker.h"
#include "reader_worker_protocol.h"
#include "worker_process.h"
namespace squiz {
using namespace worker_protocol;
struct ReaderWorker::Impl {
    ReaderWorkerOptions options;
    WorkerProcess process;
    explicit Impl(ReaderWorkerOptions o):options(o),process(executable_directory()/L"lto-squiz-reader-worker.exe",o.closing,L"Reader worker") {}
};
ReaderWorker::ReaderWorker(ReaderWorkerOptions options):impl_(std::make_unique<Impl>(options)) {}
ReaderWorker::~ReaderWorker() {
    // Give the DLL an explicit, bounded opportunity to restore firmware and
    // close its retained connection before worker-process teardown.
    try { impl_->process.call({{"op","reader_close"}},std::chrono::milliseconds(2000),{},true); } catch (...) {}
}
namespace {
void check_response(const Json& response) {
    if (!response.at("ok").get<bool>()) throw std::runtime_error(response.at("error").get<std::string>());
}
}
Discovery ReaderWorker::discover(const std::filesystem::path& directory,const DiagnosticSink& sink) {
    const auto response=impl_->process.call({{"op","discover"},{"directory",utf8(std::filesystem::absolute(directory).wstring())}},impl_->options.probe_timeout,sink);
    check_response(response); return discovery_from_json(response.at("discovery"),sink);
}
Discovery ReaderWorker::poll(const DiagnosticSink& sink) {
    const auto response=impl_->process.call({{"op","poll"}},impl_->options.probe_timeout,sink);
    check_response(response); return discovery_from_json(response.at("discovery"),sink);
}
std::vector<uint8_t> ReaderWorker::read(const Discovery& selected,const DiagnosticSink& sink) {
    if (!selected.cm_info) throw std::runtime_error("No identified CM chip is available for a raw read");
    const auto& info=*selected.cm_info;
    const auto response=impl_->process.call({{"op","read"},{"reader",utf8(selected.reader)},{"type",info.type},
        {"serial",std::vector<uint8_t>(info.serial,info.serial+4)}},impl_->options.read_timeout,sink);
    check_response(response);
    auto memory=response.at("memory").get<std::vector<uint8_t>>();
    if (memory.size()<32 || memory.size()>65536 || !std::equal(info.serial,info.serial+4,memory.begin()))
        throw std::runtime_error("Invalid raw memory from reader worker");
    return memory;
}

void ReaderWorker::write(const Discovery& selected,const std::vector<uint8_t>& before,const std::vector<uint8_t>& after,
    const std::vector<uint16_t>& blocks,bool requested,const DiagnosticSink& sink){
    if(!requested || !selected.cm_info)throw std::runtime_error("CM programming requires explicit permission and identity");
    const auto& info=*selected.cm_info;
    const auto response=impl_->process.call({{"op","write"},{"requested",true},{"reader",utf8(selected.reader)},
        {"type",info.type},{"serial",std::vector<uint8_t>(info.serial,info.serial+4)},
        {"before",before},{"after",after},{"blocks",blocks}},std::chrono::milliseconds(180000),sink,true);
    check_response(response);
}
Discovery discover_isolated(const std::filesystem::path& directory,const DiagnosticSink& sink,ReaderWorkerOptions options) {
    try {
        auto worker=std::make_shared<ReaderWorker>(options);
        auto result=worker->discover(directory,sink);
        if (!result.reader.empty()) result.reader_worker=std::move(worker);
        return result;
    } catch (const std::exception& e) {
        Discovery result; result.cm_status=CmStatus::error; result.cm_details=wide(e.what());
        result.diagnostics.push_back(result.cm_details);
        if (sink) sink(result.cm_details);
        return result;
    }
}
}
