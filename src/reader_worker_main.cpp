// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/reader_worker_main.cpp
 * @brief Execute reader and callback requests inside a contained worker.
 * @details Receives bounded shared-memory messages, checks protocol/operation identity and dispatches discovery, polling, reads or explicitly requested programming. Callback modules run through the same process containment infrastructure. Each response reports success/error without throwing across the IPC boundary.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "reader_worker_protocol.h"
#include "logging.h"
#include "callback_module.h"
using namespace squiz;
using namespace squiz::worker_protocol;
int wmain(int argc,wchar_t** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    if (argc!=4) return 2;
    try {
        Handle mapping(reinterpret_cast<HANDLE>(std::stoull(argv[1]))), request_ready(reinterpret_cast<HANDLE>(std::stoull(argv[2]))),
            response_ready(reinterpret_cast<HANDLE>(std::stoull(argv[3])));
        SetHandleInformation(mapping.value,HANDLE_FLAG_INHERIT,0);
        SetHandleInformation(request_ready.value,HANDLE_FLAG_INHERIT,0);
        SetHandleInformation(response_ready.value,HANDLE_FLAG_INHERIT,0);
        ChannelView channel;
        channel.value=static_cast<Channel*>(MapViewOfFile(mapping.value,FILE_MAP_ALL_ACCESS,0,0,sizeof(Channel)));
        if (!channel.value) return 2;
        Log log;
        log.write(L"Reader worker started.");
        const auto trace=[&](const auto& line) { log.write(line); };
        Discovery selected;
        CallbackModule callbacks;
        for (;;) {
            if (WaitForSingleObject(request_ready.value,INFINITE)!=WAIT_OBJECT_0) return 2;
            Json response={{"protocol",1},{"ok",true}};
            try {
                const auto request=get(channel.value->request);
                if (request.at("protocol")!=1) return 2;
                const auto op=request.at("op").get<std::string>();
                if (op=="quit") { log.write(L"Reader worker exiting normally."); return 0; }
                else if (op=="callback_initialize") {
                    response["result"]=callbacks.load(std::filesystem::path(wide(request.at("path").get<std::string>())));
                } else if (op=="callback_scan") {
                    const auto scan=callbacks.scan(request.at("json").get<std::string>());
                    response["result"]=scan.result;
                    response["message"]=scan.message;
                } else if (op=="callback_shutdown") {
                    callbacks.close();
                } else if (op=="reader_close") {
                    selected={};
                } else if (op=="discover") {
                    selected=discover(std::filesystem::path(wide(request.at("directory").get<std::string>())),trace);
                    response["discovery"]=discovery_json(selected);
                } else if (op=="poll") {
                    selected=poll_reader(selected,trace);
                    response["discovery"]=discovery_json(selected);
                } else if(op=="write") {
                    if(!request.value("requested",false) || !selected.cm_info || request.at("reader")!=utf8(selected.reader) ||
                        request.at("type")!=selected.cm_info->type || request.at("serial")!=std::vector<uint8_t>(selected.cm_info->serial,selected.cm_info->serial+4))
                        throw std::runtime_error("CM programming permission or identity mismatch");
                    write_raw_memory(selected,request.at("before").get<std::vector<uint8_t>>(),request.at("after").get<std::vector<uint8_t>>(),
                        request.at("blocks").get<std::vector<uint16_t>>(),true,trace);
                } else if (op=="read") {
                    if (!selected.cm_info || request.at("reader")!=utf8(selected.reader) || request.at("type")!=selected.cm_info->type ||
                        request.at("serial")!=std::vector<uint8_t>(selected.cm_info->serial,selected.cm_info->serial+4))
                        throw std::runtime_error("Reader identity changed before raw read");
                    response["memory"]=read_raw_memory(selected,trace);
                } else throw std::runtime_error("Unknown reader worker operation");
            } catch (const std::exception& e) {
                response={{"protocol",1},{"ok",false},{"error",e.what()}};
            }
            put(channel.value->response,response);
            if (!SetEvent(response_ready.value)) return 1;
        }
    } catch (...) { return 1; }
}
