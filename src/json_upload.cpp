// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/json_upload.cpp
 * @brief Deliver JSON over verified HTTPS using libcurl.
 * @details Validates endpoint URLs, configures bounded requests and optional Basic authentication, and reports HTTP status separately from transport failure. Caller callbacks handle cancellation/progress; no endpoint means no delivery. This layer does not scan media, write CM or decide whether a report should be persisted.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "json_upload.h"
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <limits>
#include <algorithm>
#include <memory>
#include <stdexcept>
namespace squiz {
namespace {
void ready(){static const auto code=curl_global_init(CURL_GLOBAL_DEFAULT);if(code!=CURLE_OK)throw std::runtime_error("Cannot initialize libcurl");}
/** @brief Parse bounded receipt text; strip control characters before displaying/logging. */
std::string receipt_string(const nlohmann::json& value,size_t maximum){
    if(!value.is_string())throw std::runtime_error("Endpoint receipt text must be a string");
    auto text=value.get<std::string>();
    if(text.size()>maximum)throw std::runtime_error("Endpoint receipt text exceeds its limit");
    for(auto& ch:text)if(static_cast<unsigned char>(ch)<32 || static_cast<unsigned char>(ch)==127)ch=' ';
    return text;
}
void parse_receipt(JsonUploadResult& result,const std::string& body){
    try {
        const auto json=nlohmann::json::parse(body);
        if(!json.is_object() || !json.contains("success") || !json["success"].is_boolean())
            throw std::runtime_error("Endpoint receipt requires a boolean success field");
        const bool accepted=json["success"].get<bool>();
        std::string outcome,message;std::vector<std::string> notes;
        if(json.contains("outcome"))outcome=receipt_string(json["outcome"],128);
        if(json.contains("message"))message=receipt_string(json["message"],2048);
        if(json.contains("notes")){
            if(!json["notes"].is_array() || json["notes"].size()>32)
                throw std::runtime_error("Endpoint notes must be an array of at most 32 strings");
            for(const auto& note:json["notes"])notes.push_back(receipt_string(note,2048));
        }
        result.accepted=accepted;result.outcome=std::move(outcome);result.message=std::move(message);result.notes=std::move(notes);
    }catch(const nlohmann::json::exception&){result.error="Endpoint response is not a valid JSON receipt";}
    catch(const std::exception& error){result.error=error.what();}
}
}
std::string upload_receipt_text(const JsonUploadResult& result){
    std::string text;
    const auto append=[&](const std::string& item){if(!item.empty()){if(!text.empty())text+='\n';text+=item;}};
    append(result.outcome);append(result.message);for(const auto& note:result.notes)append(note);
    return text;
}
void validate_upload_url(const std::string& value){
    if(value.empty())return;
    ready();std::unique_ptr<CURLU,decltype(&curl_url_cleanup)> url(curl_url(),curl_url_cleanup);
    if(!url || curl_url_set(url.get(),CURLUPART_URL,value.c_str(),0)!=CURLUE_OK)throw std::runtime_error("Invalid endpoint URL");
    const auto get=[&](CURLUPart part){char* raw{};const auto rc=curl_url_get(url.get(),part,&raw,0);std::unique_ptr<char,decltype(&curl_free)> text(raw,curl_free);return rc==CURLUE_OK?std::string(raw):std::string{};};
    if(get(CURLUPART_SCHEME)!="https" || get(CURLUPART_HOST).empty() || !get(CURLUPART_USER).empty() || !get(CURLUPART_PASSWORD).empty() || !get(CURLUPART_FRAGMENT).empty())
        throw std::runtime_error("Endpoint must use HTTPS without embedded credentials or a fragment");
}
JsonUploadResult upload_json(const JsonUpload& request,const std::function<bool()>& cancelled,
    const std::function<void(uint64_t,uint64_t)>& progress){
    if(request.url.empty())return {};
    validate_upload_url(request.url);ready();
    for(const auto* field:{&request.event_id,&request.filename})
        if(field->empty() || field->find_first_of("\r\n")!=std::string::npos)throw std::runtime_error("Invalid upload header metadata");
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> curl(curl_easy_init(),curl_easy_cleanup);
    if(!curl)return {0,"Cannot initialize HTTP upload"};
    curl_slist* list{};
    for(const auto& header:{std::string("Content-Type: application/json"),std::string("Accept: application/json"),
        "Idempotency-Key: "+request.event_id,"X-File-Name: "+request.filename}){
        auto* next=curl_slist_append(list,header.c_str());
        if(!next){curl_slist_free_all(list);return {0,"Cannot allocate HTTP headers"};}list=next;
    }
    std::unique_ptr<curl_slist,decltype(&curl_slist_free_all)> headers(list,curl_slist_free_all);
    const auto option=[&](auto name,auto value){if(curl_easy_setopt(curl.get(),name,value)!=CURLE_OK)throw std::runtime_error("Cannot configure HTTP upload");};
    option(CURLOPT_URL,request.url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    option(CURLOPT_PROTOCOLS_STR,"https");
#else
    option(CURLOPT_PROTOCOLS,static_cast<long>(CURLPROTO_HTTPS));
#endif
    option(CURLOPT_POST,1L);option(CURLOPT_POSTFIELDS,request.json.c_str());
    option(CURLOPT_POSTFIELDSIZE_LARGE,static_cast<curl_off_t>(request.json.size()));
    option(CURLOPT_HTTPHEADER,headers.get());option(CURLOPT_HTTPAUTH,static_cast<long>(CURLAUTH_BASIC));
    option(CURLOPT_USERNAME,request.user.c_str());option(CURLOPT_PASSWORD,request.password.c_str());
    option(CURLOPT_USERAGENT,"LTO-Squiz/" LTO_SQUIZ_VERSION);option(CURLOPT_FOLLOWLOCATION,0L);
    option(CURLOPT_CONNECTTIMEOUT,10L);option(CURLOPT_TIMEOUT,30L);option(CURLOPT_NOSIGNAL,1L);
    option(CURLOPT_SSL_VERIFYPEER,1L);option(CURLOPT_SSL_VERIFYHOST,2L);
    if(!request.ca_bundle.empty())option(CURLOPT_CAINFO,request.ca_bundle.c_str());
    struct Receipt {std::string body;bool failed{};} receipt;
    option(CURLOPT_WRITEDATA,&receipt);
    option(CURLOPT_WRITEFUNCTION,+[](char* bytes,size_t size,size_t count,void* context)->size_t{
        auto& response=*static_cast<Receipt*>(context);
        if(size && count>std::numeric_limits<size_t>::max()/size){response.failed=true;return 0;}
        const auto length=size*count;
        if(length>65536-response.body.size()){response.failed=true;return 0;}
        try{response.body.append(bytes,length);}catch(...){response.failed=true;return 0;}
        return length;
    });
    struct Transfer {const std::function<bool()>& cancelled;const std::function<void(uint64_t,uint64_t)>& progress;} transfer{cancelled,progress};
    option(CURLOPT_NOPROGRESS,0L);option(CURLOPT_XFERINFODATA,&transfer);
    option(CURLOPT_XFERINFOFUNCTION,+[](void* data,curl_off_t,curl_off_t,curl_off_t total,curl_off_t sent)->int{
        auto& state=*static_cast<Transfer*>(data);
        try{if(state.cancelled && state.cancelled())return 1;if(state.progress && total>0 && sent>=0)state.progress(uint64_t(sent),uint64_t(total));}
        catch(...){return 1;}return 0;
    });
    const auto result=curl_easy_perform(curl.get());
    if(result!=CURLE_OK)return {0,receipt.failed?"Endpoint response exceeds 64 KiB or cannot be buffered":curl_easy_strerror(result)};
    JsonUploadResult response;curl_easy_getinfo(curl.get(),CURLINFO_RESPONSE_CODE,&response.status);
    parse_receipt(response,receipt.body);return response;
}
}
