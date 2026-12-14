// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/reader_connection_tests.cpp
 * @brief Validate reader connection tests with isolated fixtures.
 * @details Injects connection/session calls to verify retained handles, transport-fault invalidation, restoration and deterministic release without opening a smart-card reader. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "reader_connection.h"
#include <iostream>
#include <stdexcept>
using namespace squiz;
void require(bool okay,const char* message) { if(!okay) throw std::runtime_error(message); }
struct Api {
    std::vector<std::string> calls;
    LONG establish_status=SCARD_S_SUCCESS, connect_status=SCARD_S_SUCCESS;
    bool supported=true, fail_prepare=false, fail_restore=false, fail_disconnect=false, fail_identity=false;
    ReaderConnectionApi get() {
        ReaderConnectionApi api;
        api.establish=[&](SCARDCONTEXT* context) { calls.push_back("establish"); if(!establish_status) *context=1; return establish_status; };
        api.identity=[&](SCARDCONTEXT,const auto&,std::wstring& id) { calls.push_back("identity"); if(fail_identity) throw std::runtime_error("identity failed"); id=L"supported"; return LONG(SCARD_S_SUCCESS); };
        api.accepts=[&](const auto&) { return supported; };
        api.connect=[&](SCARDCONTEXT,const auto&,SCARDHANDLE* handle) {calls.push_back("connect"); if(!connect_status) *handle=2; return connect_status;};
        api.prepare=[&](SCARDHANDLE,std::vector<uint8_t>& saved) {calls.push_back("prepare"); saved={0xFF}; if(fail_prepare) throw std::runtime_error("prepare failed");};
        api.restore=[&](SCARDHANDLE,const std::vector<uint8_t>& saved) {require(saved==std::vector<uint8_t>{0xFF},"Original configuration lost");calls.push_back("restore"); if(fail_restore) throw std::runtime_error("restore failed");};
        api.disconnect=[&](SCARDHANDLE) {calls.push_back("disconnect"); if(fail_disconnect) throw std::runtime_error("disconnect failed");};
        api.release=[&](SCARDCONTEXT) {calls.push_back("release");};
        return api;
    }
};
int main() {
    try {
        {
            Api mock; const auto api=mock.get(); ReaderConnection connection;
            for(int i=0;i<100;++i) require(connection.ensure(L"reader",api)==SCARD_S_SUCCESS && connection.handle()==2,"Retained session failed");
            require(mock.calls==std::vector<std::string>{"establish","identity","connect","prepare"},"Poll/read reuse must not reconnect or toggle polling");
            connection.close(api); connection.close(api);
            require(mock.calls==std::vector<std::string>{"establish","identity","connect","prepare","restore","disconnect","release"},"Close must restore then release exactly once");
        }
        {
            Api mock; const auto api=mock.get(); ReaderConnection connection;
            require(connection.ensure(L"reader",api)==SCARD_S_SUCCESS,"Open failed"); connection.invalidate(); connection.close(api);
            require(mock.calls==std::vector<std::string>{"establish","identity","connect","prepare","disconnect","release"},"Failed transport must not send restoration commands");
            require(connection.ensure(L"reader",api)==SCARD_S_SUCCESS,"Invalidated session did not reopen"); connection.close(api);
        }
        for (int failure=0;failure<5;++failure) {
            Api mock; if(failure==0) mock.establish_status=SCARD_E_NO_SERVICE;
            if(failure==1) mock.supported=false;
            if(failure==2) mock.connect_status=SCARD_E_SHARING_VIOLATION;
            if(failure==3) mock.fail_prepare=true;
            if(failure==4) mock.fail_identity=true;
            const auto api=mock.get(); ReaderConnection connection;
            bool rejected=false; try {rejected=connection.ensure(L"reader",api)!=SCARD_S_SUCCESS;} catch(...) {rejected=true;}
            require(rejected && !connection.handle(),"Failed open left a handle");
            if(failure) require(mock.calls.back()=="release","Failed open did not release context");
        }
        {
            Api mock; const auto api=mock.get(); ReaderConnection connection;
            connection.ensure(L"old reader",api); connection.ensure(L"new reader",api);
            require(mock.calls[4]=="restore" && mock.calls[5]=="disconnect" && mock.calls[6]=="release" && mock.calls[7]=="establish","Reader change did not close old session first");
            mock.fail_restore=true; mock.fail_disconnect=true; connection.close(api);
            require(mock.calls.back()=="release","Cleanup failure must not suppress remaining cleanup");
        }
        std::cout << "Retained reader connection and explicit cleanup checks passed.\n"; return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
