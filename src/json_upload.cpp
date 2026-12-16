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
#include <set>
#include <cctype>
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
        if(json.contains("error") && json["error"].is_string() && json["error"].get_ref<const std::string&>().size()<=2048)
            result.diagnostic=receipt_string(json["error"],2048);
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
std::string upload_log_line(const JsonUploadResult& result,const std::string& event_id){
    nlohmann::ordered_json data={{"eventid",event_id},{"status",result.status},{"accepted",result.successful()}};
    if(result.error.empty() && result.status)data["success"]=result.accepted;
    if(!result.outcome.empty())data["outcome"]=result.outcome;
    if(!result.message.empty())data["message"]=result.message;
    if(!result.notes.empty())data["notes"]=result.notes;
    if(!result.diagnostic.empty())data["error"]=result.diagnostic;
    if(!result.error.empty())data["clienterror"]=result.error;
    if(result.status>=300 && result.status<400)data["redirect"]="not followed";
    return "HTTP response "+data.dump(-1,' ',true,nlohmann::json::error_handler_t::replace);
}
void validate_upload_url(const std::string& value){
    if(value.empty())return;
    ready();std::unique_ptr<CURLU,decltype(&curl_url_cleanup)> url(curl_url(),curl_url_cleanup);
    if(!url || curl_url_set(url.get(),CURLUPART_URL,value.c_str(),0)!=CURLUE_OK)throw std::runtime_error("Invalid endpoint URL");
    const auto get=[&](CURLUPart part){char* raw{};const auto rc=curl_url_get(url.get(),part,&raw,0);std::unique_ptr<char,decltype(&curl_free)> text(raw,curl_free);return rc==CURLUE_OK?std::string(raw):std::string{};};
    if(get(CURLUPART_SCHEME)!="https" || get(CURLUPART_HOST).empty() || !get(CURLUPART_USER).empty() || !get(CURLUPART_PASSWORD).empty() || !get(CURLUPART_FRAGMENT).empty())
        throw std::runtime_error("Endpoint must use HTTPS without embedded credentials or a fragment");
}
namespace {
/** @brief Configure the shared TLS, authentication and cancellation policy for GET and POST. */
void configure_http(CURL* handle,const std::string& url,const std::string& user,const std::string& password,
                    const std::string& ca_bundle,curl_slist* headers,const std::function<bool()>& cancelled){
    const auto option=[&](auto name,auto value){if(curl_easy_setopt(handle,name,value)!=CURLE_OK)throw std::runtime_error("Cannot configure HTTP upload");};
    option(CURLOPT_URL,url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    option(CURLOPT_PROTOCOLS_STR,"https");
#else
    option(CURLOPT_PROTOCOLS,static_cast<long>(CURLPROTO_HTTPS));
#endif
    option(CURLOPT_HTTPHEADER,headers);option(CURLOPT_HTTPAUTH,static_cast<long>(CURLAUTH_BASIC));
    option(CURLOPT_USERNAME,user.c_str());option(CURLOPT_PASSWORD,password.c_str());
    option(CURLOPT_USERAGENT,"LTO-Squiz/" LTO_SQUIZ_VERSION);option(CURLOPT_FOLLOWLOCATION,0L);
    option(CURLOPT_CONNECTTIMEOUT,10L);option(CURLOPT_TIMEOUT,30L);option(CURLOPT_NOSIGNAL,1L);
    option(CURLOPT_SSL_VERIFYPEER,1L);option(CURLOPT_SSL_VERIFYHOST,2L);
    if(!ca_bundle.empty())option(CURLOPT_CAINFO,ca_bundle.c_str());
    option(CURLOPT_NOPROGRESS,0L);
    option(CURLOPT_XFERINFODATA,&cancelled);
    option(CURLOPT_XFERINFOFUNCTION,+[](void* data,curl_off_t,curl_off_t,curl_off_t,curl_off_t)->int{
        const auto& stop=*static_cast<const std::function<bool()>*>(data);
        try{return stop && stop();}catch(...){return 1;}
    });
}
struct Buffer {std::string body;size_t limit;bool failed{};};
size_t receive(char* bytes,size_t size,size_t count,void* context){
    auto& response=*static_cast<Buffer*>(context);
    if(size && count>std::numeric_limits<size_t>::max()/size){response.failed=true;return 0;}
    const auto length=size*count;
    if(length>response.limit-response.body.size()){response.failed=true;return 0;}
    try{response.body.append(bytes,length);}catch(...){response.failed=true;return 0;}
    return length;
}
std::string origin(const std::string& value){
    validate_upload_url(value);
    std::unique_ptr<CURLU,decltype(&curl_url_cleanup)> url(curl_url(),curl_url_cleanup);
    if(!url || curl_url_set(url.get(),CURLUPART_URL,value.c_str(),0)!=CURLUE_OK)throw std::runtime_error("Invalid URL");
    std::string key;
    for(auto part:{CURLUPART_HOST,CURLUPART_PORT}){
        char* raw{};
        if(curl_url_get(url.get(),part,&raw,CURLU_DEFAULT_PORT)!=CURLUE_OK)throw std::runtime_error("Invalid HTTPS origin");
        std::unique_ptr<char,decltype(&curl_free)> text(raw,curl_free);
        key+=raw;key+='|';
    }
    for(char& c:key)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return key;
}
/// Normalize optional generation metadata without losing otherwise usable inventory rows.
std::string inventory_generation(const nlohmann::json& row){
    for(const auto key:{"ltogeneration","generation"}){
        const auto it=row.find(key);
        if(it==row.end())continue;
        std::string value;
        if(it->is_number_integer())value=it->dump();
        else if(it->is_string())value=it->get<std::string>();
        if(value.compare(0,4,"LTO-")==0)value.erase(0,4);
        if(!value.empty() && value.size()<=2 && value.front()!='0' &&
           value.find_first_not_of("0123456789")==std::string::npos)return value;
    }
    return {};
}
std::string field(const nlohmann::json& row,const char* name,size_t maximum){
    if(!row.contains(name))return {};
    auto text=receipt_string(row.at(name),maximum);
    if(text.empty())throw std::runtime_error("Empty tape list field");
    return text;
}
bool valid_uuid(const std::string& id){
    if(id.size()!=36 || id=="00000000-0000-0000-0000-000000000000")return false;
    for(size_t i=0;i<id.size();++i){
        if(i==8 || i==13 || i==18 || i==23){if(id[i]!='-')return false;}
        else if(!((id[i]>='0' && id[i]<='9') || (id[i]>='a' && id[i]<='f')))return false;
    }
    return true;
}
}
void validate_inventory_url(const std::string& url,const std::string& upload_url){
    if(url.empty())return;
    if(url.find('?')!=std::string::npos)throw std::runtime_error("Enter the unassigned tapes URL without query parameters");
    const auto server=origin(url);
    if(!upload_url.empty() && origin(upload_url)!=server)
        throw std::runtime_error("Both URLs must use the same HTTPS host and port");
}
std::vector<UnassignedTape> fetch_unassigned(const InventoryRequest& request,const std::function<bool()>& cancelled,
                                              const std::function<void(long)>& status_log){
    if(request.url.empty())return {};
    validate_inventory_url(request.url,{});
    if(request.user.empty() || request.user.find(':')!=std::string::npos || request.password.empty())
        throw std::runtime_error("Missing or invalid tape list credentials");
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> curl(curl_easy_init(),curl_easy_cleanup);
    std::unique_ptr<curl_slist,decltype(&curl_slist_free_all)> headers(curl_slist_append(nullptr,"Accept: application/json"),curl_slist_free_all);
    if(!curl || !headers)throw std::runtime_error("Cannot initialize tape list request");
    std::vector<UnassignedTape> tapes;
    std::set<std::string> ids,cursors;
    std::string cursor;
    do{
        if(cancelled && cancelled())throw std::runtime_error("Tape list cancelled");
        std::string url=request.url;
        if(!cursor.empty()){
            std::unique_ptr<char,decltype(&curl_free)> escaped(curl_easy_escape(curl.get(),cursor.c_str(),static_cast<int>(cursor.size())),curl_free);
            if(!escaped)throw std::runtime_error("Cannot encode tape list cursor");
            url+="?cursor=";url+=escaped.get();
        }
        Buffer page{{},1024*1024};
        configure_http(curl.get(),url,request.user,request.password,request.ca_bundle,headers.get(),cancelled);
        if(curl_easy_setopt(curl.get(),CURLOPT_WRITEDATA,&page)!=CURLE_OK ||
           curl_easy_setopt(curl.get(),CURLOPT_WRITEFUNCTION,receive)!=CURLE_OK)throw std::runtime_error("Cannot receive inventory");
        const auto code=curl_easy_perform(curl.get());
        long status{};curl_easy_getinfo(curl.get(),CURLINFO_RESPONSE_CODE,&status);
        if(status_log)status_log(status);
        if(code!=CURLE_OK)throw std::runtime_error(page.failed?"Tape list page exceeds 1 MiB":curl_easy_strerror(code));
        if(status!=200)throw std::runtime_error("Tape list HTTP "+std::to_string(status));
        auto body=nlohmann::json::parse(page.body,nullptr,false);
        if(!body.is_object() || body["success"]!=true || !body["tapes"].is_array() || body["tapes"].size()>500)
            throw std::runtime_error("Invalid or rejected tape list response");
        for(const auto& row:body["tapes"]){
            UnassignedTape tape{field(row,"uuid",36),field(row,"manufacturer",256),field(row,"manufacturedate",8),field(row,"barcode",256),field(row,"cmid",8),inventory_generation(row)};
            if(tape.cmid.size()!=8 || tape.cmid.find_first_not_of("0123456789ABCDEF")!=std::string::npos)
                throw std::runtime_error("Missing or invalid tapes[].cmid in unassigned tape response");
            if(!valid_uuid(tape.uuid) || !ids.insert(tape.uuid).second)throw std::runtime_error("Invalid or duplicate tape UUID");
            const auto& date=tape.manufacturedate;
            if(!date.empty() && (date.size()!=8 || date.find_first_not_of("0123456789")!=std::string::npos))
                throw std::runtime_error("Invalid manufacture date");
            tapes.push_back(std::move(tape));
        }
        cursor=field(body,"nextcursor",4096);
        if(!cursor.empty() && (body["tapes"].empty() || cursors.size()>=999 || !cursors.insert(cursor).second))
            throw std::runtime_error("Invalid or excessive tape list pagination");
    }while(!cursor.empty());
    return tapes;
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
    configure_http(curl.get(),request.url,request.user,request.password,request.ca_bundle,headers.get(),cancelled);
    const auto option=[&](auto name,auto value){if(curl_easy_setopt(curl.get(),name,value)!=CURLE_OK)throw std::runtime_error("Cannot configure HTTP upload");};
    option(CURLOPT_POST,1L);option(CURLOPT_POSTFIELDS,request.json.c_str());
    option(CURLOPT_POSTFIELDSIZE_LARGE,static_cast<curl_off_t>(request.json.size()));
    Buffer receipt{{},65536};
    option(CURLOPT_WRITEDATA,&receipt);
    option(CURLOPT_WRITEFUNCTION,receive);
    struct Transfer {const std::function<bool()>& cancelled;const std::function<void(uint64_t,uint64_t)>& progress;} transfer{cancelled,progress};
    option(CURLOPT_NOPROGRESS,0L);option(CURLOPT_XFERINFODATA,&transfer);
    option(CURLOPT_XFERINFOFUNCTION,+[](void* data,curl_off_t,curl_off_t,curl_off_t total,curl_off_t sent)->int{
        auto& state=*static_cast<Transfer*>(data);
        try{if(state.cancelled && state.cancelled())return 1;if(state.progress && total>0 && sent>=0)state.progress(uint64_t(sent),uint64_t(total));}
        catch(...){return 1;}return 0;
    });
    const auto result=curl_easy_perform(curl.get());
    JsonUploadResult response;
    curl_easy_getinfo(curl.get(),CURLINFO_RESPONSE_CODE,&response.status);
    if(result!=CURLE_OK){
        response.error=receipt.failed?"Endpoint response exceeds 64 KiB or cannot be buffered":curl_easy_strerror(result);
        return response;
    }
    parse_receipt(response,receipt.body);
    // Never echo configured credentials back through server-controlled feedback.
    const auto redact=[&](std::string& text){
        for(const auto* secret:{&request.password,&request.user}){
            if(secret->empty())continue;
            size_t pos=0;
            while((pos=text.find(*secret,pos))!=std::string::npos){
                text.replace(pos,secret->size(),"[redacted]");
                pos+=10;
            }
        }
    };
    redact(response.outcome);redact(response.message);redact(response.diagnostic);
    for(auto& note:response.notes)redact(note);
    return response;
}
}
