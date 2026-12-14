// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/reader_framework.cpp
 * @brief Implement the shared reader-DLL C export framework.
 * @details Serializes reader I/O, validates caller-owned buffers and caches successful chip identity. Exceptions never cross the C ABI. The optional write export requires an explicit permission value and a bounded raw plan; unsupported backends refuse instead of falling back to another operation.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "lto_squiz_detector.h"
#include "reader_backend.h"
#include <algorithm>
#include <mutex>
namespace {
std::mutex reader_io;
thread_local std::wstring cached_reader;
thread_local lto_squiz_cm_info cached_cm{};
int32_t finish(wchar_t* output,uint32_t capacity,int32_t status,const std::wstring& message) {
    const auto count=std::min<size_t>(capacity-1,message.size());
    std::copy_n(message.begin(),count,output); output[count]=0; return status;
}
std::wstring error_text(const std::exception& error) {
    const std::string text=error.what(); return std::wstring(text.begin(),text.end());
}
}
extern "C" int32_t __cdecl check(wchar_t* name,uint32_t capacity) {
    if (!name || !capacity) return -1;
    name[0]=0;
    try {
        std::lock_guard<std::mutex> lock(reader_io); squiz::Log log;
        const auto result=squiz::reader_backend().find(log);
        if (result.status!=1) return result.status;
        if (result.name.empty() || result.name.size()>=capacity) return -1;
        return finish(name,capacity,1,result.name);
    } catch (...) { return -1; }
}
extern "C" void __cdecl close_reader() {
    try { std::lock_guard<std::mutex> lock(reader_io); squiz::Log log;
        log.write(L"Explicit reader close requested before DLL unload."); squiz::reader_backend().close(log);
        cached_reader.clear(); cached_cm={};
    } catch (...) {}
}
extern "C" int32_t __cdecl detect_cm(const wchar_t* reader,wchar_t* details,uint32_t capacity) {
    if (!reader || !*reader || !details || !capacity) return -1;
    details[0]=0; cached_reader.clear(); cached_cm={};
    try {
        std::lock_guard<std::mutex> lock(reader_io); squiz::Log log;
        const auto result=squiz::reader_backend().probe(reader,log);
        if (result.status==1) { cached_reader=reader; cached_cm.struct_size=sizeof(cached_cm);cached_cm.type=result.type;std::copy(result.serial.begin(),result.serial.end(),cached_cm.serial); }
        return finish(details,capacity,result.status,result.details);
    } catch (const std::exception& e) { return finish(details,capacity,-1,error_text(e)); }
    catch (...) { return finish(details,capacity,-1,L"Reader probe failed. See log."); }
}
extern "C" int32_t __cdecl get_cm_info(const wchar_t* reader,lto_squiz_cm_info* info) {
    if (!reader || !info || info->struct_size!=sizeof(*info)) return -1;
    if (!cached_cm.struct_size || cached_reader!=reader) return 0;
    *info=cached_cm; return 1;
}
extern "C" int32_t __cdecl read_cm(const wchar_t* reader,const uint8_t* expected,uint8_t* memory,uint32_t memory_capacity,uint32_t* written,wchar_t* details,uint32_t capacity) {
    if (written) *written=0;
    if (!reader || !*reader || !expected || !memory || !memory_capacity || !written || !details || !capacity) return -1;
    details[0]=0;
    try {
        std::lock_guard<std::mutex> lock(reader_io); squiz::Log log;
        std::array<uint8_t,4> chip{};std::copy_n(expected,4,chip.begin());
        const auto result=squiz::reader_backend().read(reader,chip,log);
        if (result.status!=1) return finish(details,capacity,result.status,result.details);
        if (result.memory.empty() || result.memory.size()>memory_capacity) return finish(details,capacity,-1,L"Raw CM output buffer is too small or read was empty.");
        std::copy(result.memory.begin(),result.memory.end(),memory);*written=static_cast<uint32_t>(result.memory.size());
        log.write(L"Raw CM bytes returned to EXE: "+std::to_wstring(*written));
        return finish(details,capacity,1,result.details);
    } catch (const std::exception& e) { return finish(details,capacity,-1,error_text(e)); }
    catch (...) { return finish(details,capacity,-1,L"Raw CM read failed. See log."); }
}

extern "C" int32_t __cdecl write_cm(const wchar_t* reader,const uint8_t* expected,
    const uint8_t* before,const uint8_t* after,uint32_t size,const uint16_t* order,uint32_t count,
    uint32_t requested,wchar_t* details,uint32_t capacity){
    if(!reader || !*reader || !expected || !before || !after || size!=16320 || !order ||
        !count || count>247 || requested!=1 || !details || !capacity)return -1;
    try{
        std::lock_guard<std::mutex> lock(reader_io);squiz::Log log;
        std::array<uint8_t,4> chip{};std::copy_n(expected,4,chip.begin());
        const auto result=squiz::reader_backend().write(reader,chip,{before,before+size},{after,after+size},{order,order+count},log);
        log.write(L"Explicit CM programming result: "+std::to_wstring(result.status)+L"; "+result.details);
        return finish(details,capacity,result.status,result.details);
    }catch(const std::exception& e){return finish(details,capacity,-1,error_text(e));}
    catch(...){return finish(details,capacity,-1,L"CM programming failed; inspect cartridge before retrying.");}
}
