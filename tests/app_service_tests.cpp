// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/app_service_tests.cpp
 * @brief Validate app service tests with isolated fixtures.
 * @details Verifies polling identity suppression, forced refresh, raw decoding, local report replacement and injected upload/credential behavior with synthetic identities and temporary files. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "app_service.h"
#include <squiz/decoder.hpp>
#include <squiz/application_data.hpp>
#include "connection_store.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace squiz;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F action) {
    bool rejected = false;
    try { action(); } catch (const std::exception&) { rejected = true; }
    require(rejected, "Invalid input was accepted");
}
MamAttribute padded(const std::string& value, size_t size, uint8_t format = 1) {
    MamAttribute a{format, std::vector<uint8_t>(value.begin(), value.end())};
    a.bytes.resize(size, ' ');
    return a;
}
int main() {
    const auto directory = std::filesystem::temp_directory_path()/
        (L"lto-squiz-service-"+std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::map<std::wstring,CredentialBytes> credentials;
        CredentialAccess vault{
            [&](const std::wstring& target) -> std::optional<CredentialBytes> {
                auto found = credentials.find(target);
                return found == credentials.end() ? std::nullopt : std::optional<CredentialBytes>(found->second);
            },
            [&](const std::wstring& target, const CredentialBytes& bytes) { credentials[target] = bytes; },
            [&](const std::wstring& target) { credentials.erase(target); }
        };
        Config config{{"pollSeconds",20}}, saved_config;
        SaveConfig save = [&](const Config& value) { saved_config = value; };
        Settings connection{L"https://example.invalid/upload",L"user \u65e5",L"secret \u00e9",20};
        save_connection_record(connection,config,vault,save);
        require(!saved_config.contains("endpoint") && !saved_config.contains("userId") && !saved_config.contains("password"), "Connection values leaked into plaintext config");
        const auto restored = load_connection_record(config,vault,save,true);
        require(restored.endpoint == connection.endpoint && restored.user_id == connection.user_id && restored.password == connection.password && restored.poll_seconds == 20, "Protected connection round trip failed");
        require(load_connection_record(config,vault,save,false).password.empty(), "Metadata-only load returned a password");
        require(credentials.size() == 1 && credentials.count(connection_target), "Connection must use one fixed credential target");
        require(restored.inventory_url.empty(),"Unexpected inventory URL default");
        auto inventory=connection;inventory.inventory_url=L"https://example.invalid/list";
        for(bool uploads:{true,false}){
            if(!uploads)inventory.endpoint.clear();
            save_connection_record(inventory,config,vault,save);
            auto roundtrip=load_connection_record(config,vault,save,true);
            require(roundtrip.inventory_url==inventory.inventory_url && roundtrip.endpoint==inventory.endpoint &&
                    roundtrip.password==inventory.password && saved_config.dump().find("/list")==std::string::npos,
                    "Inventory credentials leaked or were lost");
        }
        auto failed_config = Config{{"endpoint","https://example.invalid/old"},{"userId","old"},{"pollSeconds",10}};
        CredentialAccess unavailable = vault;
        unavailable.write = [](const std::wstring&, const CredentialBytes&) { throw std::runtime_error("Unavailable vault"); };
        credentials.clear();
        rejects([&] { load_connection_record(failed_config,unavailable,save,true); });
        require(failed_config.contains("endpoint"), "Failed migration must preserve old settings");
        // Legacy password blobs were UTF-16. Return one only for the old target.
        auto old_password = std::wstring(L"legacy password");
        auto legacy_vault = vault;
        bool deleted_legacy = false;
        legacy_vault.read = [&](const std::wstring& target) -> std::optional<CredentialBytes> {
            if (target == connection_target) return std::nullopt;
            const auto* begin = reinterpret_cast<const uint8_t*>(old_password.data());
            return CredentialBytes(begin,begin+old_password.size()*sizeof(wchar_t));
        };
        legacy_vault.erase = [&](const std::wstring& target) { require(target != connection_target,"Migration removed the new credential"); deleted_legacy = true; };
        const auto migrated = load_connection_record(failed_config,legacy_vault,save,true);
        require(migrated.password == old_password && deleted_legacy && credentials.count(connection_target) && !saved_config.contains("endpoint") && saved_config["pollSeconds"] == 10, "Legacy migration failed");
        connection.endpoint.clear();
        save_connection_record(connection,config,vault,save);
        require(!credentials.count(connection_target), "Blank URL must remove the protected connection");
        for (int seconds : {5,10,20,30}) require(valid_poll_interval(seconds), "Valid interval rejected");
        for (int seconds : {0,1,15,60}) require(!valid_poll_interval(seconds), "Invalid interval accepted");
        require(wide(utf8(L"Reader \u00e9 \u65e5")) == L"Reader \u00e9 \u65e5", "Unicode round trip failed");
        validate_endpoint(L"");
        validate_endpoint(L"https://example.invalid/ingest?q=1");
        for (const auto* value : {L"http://example.invalid/", L"https://user:pass@example.invalid/", L"https://example.invalid/#fragment"})
            rejects([&] { validate_endpoint(value); });

        Discovery chip;
        chip.reader = L"Fixture reader";
        chip.cm_status = CmStatus::detected;
        chip.cm_info = lto_squiz_cm_info{sizeof(lto_squiz_cm_info),1,{1,2,3,4}};
        ChipTracker tracker;
        require(tracker.changed(chip) && !tracker.changed(chip), "Same tape must be read only once");
        require(tracker.changed(chip,true), "Check now must force a new read of an unchanged tape");
        require(!tracker.changed(chip), "Manual refresh must preserve automatic unchanged-tape suppression");
        auto error = chip; error.cm_status = CmStatus::error;
        error.cm_details = L"Reader busy (SCARD_E_SHARING_VIOLATION, 0x8010000B).";
        require(cm_notification(error) == L"Reader access busy or unavailable. Retrying automatically. See discovery log.","Reader conflicts must have a useful status");
        require(!tracker.changed(error) && !tracker.changed(chip), "Transient error must preserve tape identity");
        require(!tracker.changed(error,true) && !tracker.changed(chip), "Manual errors must not create a read event or clear the current chip");
        auto absent = chip; absent.cm_status = CmStatus::not_detected;
        require(!tracker.changed(absent) && !tracker.changed(chip), "Repositioning/reinserting the same CMID must not start a scan");
        auto disconnected=chip;disconnected.reader.clear();
        require(!tracker.changed(disconnected) && !tracker.changed(chip),"Reader loss must not forget the last CMID");
        require(tracker.changed(chip,true),"Explicit Check now must allow retry of the last CMID");
        auto other=chip;other.cm_info->serial[3]=5;
        require(tracker.changed(other) && !tracker.changed(other),"A different tape must start exactly one new scan");


        std::vector<uint8_t> memory(4096);
        memory[0]=1; memory[1]=2; memory[2]=3; memory[3]=4; memory[4]=4; memory[5]=4; memory[7]=1;
        const auto report = create_report(chip,memory);
        const auto body = nlohmann::ordered_json::parse(report.json);
        require(body.at("metadata").at("creator") == "LTO Squiz", "Reports must identify their creator");
        require(report.filename == "01020304.squiz" && body["tape"]["cm"]["bytecount"] == 4096, "Raw report/filename mismatch");
        require(!body["tape"].contains("ltogeneration") && !body.contains("ltfs"), "Unknown generation and LTFS must be omitted");
        require(!body.contains("barcode") && !body["tape"].contains("manufacturer") && !body.contains("mam") && !body.contains("mamavailability"), "Sections without data must be omitted");
        require(!body["tape"]["cm"].contains("rawmemoryhex"), "Raw memory must not be serialized into JSON");
        require(scan_notification(report) == L"Scan successful.\nChip: 01020304", "Unknown scan details must be omitted from balloon");
        require(scan_notification(report,u8"Callback completed \u65e5\u672c\u00e9")==L"Scan successful.\nCallback completed \u65e5\u672c\u00e9\nChip: 01020304","Callback message must appear in scan balloon");
        const auto long_popup=scan_notification(report,std::string(1000,'x'))+L"\nJSON saved locally.";
        require(long_popup.size()<=255 && long_popup.find(L'\x2026')!=std::wstring::npos && long_popup.find(L"Chip: 01020304")!=std::wstring::npos,"Long reply must fit popup and preserve scan identity");
        std::string emoji_reply;
        for (int i=0;i<200;++i) emoji_reply+="\xF0\x9F\x93\xBC";
        const auto emoji_popup=scan_notification(report,emoji_reply);
        for (size_t i=0;i<emoji_popup.size();++i) {
            if (emoji_popup[i]>=0xD800 && emoji_popup[i]<=0xDBFF) {
                require(i+1<emoji_popup.size() && emoji_popup[i+1]>=0xDC00 && emoji_popup[i+1]<=0xDFFF,"Popup truncation split a Unicode character");
                ++i;
            } else require(emoji_popup[i]<0xDC00 || emoji_popup[i]>0xDFFF,"Popup contains an isolated low surrogate");
        }
        auto details = body;
        details["tape"]["ltogeneration"] = 6;
        details["tape"]["usagecount"] = "0";
        details["tape"]["app"]["ltfs"] = {{"isltfs",true}};
        auto described = report; described.json = details.dump();
        require(scan_notification(described).find(L"LTO-6 | LTFS\nUsage count: 0") != std::wstring::npos, "Completion balloon must include available details and zero counts");
        details["tape"]["ltogeneration"] = 4; described.json = details.dump();
        require(scan_notification(described).find(L"LTFS") == std::wstring::npos, "Below-5 cartridges must not show LTFS in the balloon");
        auto bad_memory = memory; bad_memory[0] ^= 1;
        rejects([&] { create_report(chip,bad_memory); });
        bad_memory = memory; bad_memory.pop_back();
        rejects([&] { CmDecoder{}.decode(bad_memory); });
        auto replacement = memory; replacement[0]=5; replacement[4]=0;
        rejects([&] { create_report(chip,replacement); });

        MamAttributes attributes{{0x0800,padded("VENDOR",8)}, {0x0801,padded("LTFS TEST",32)},
            {0x0806,padded("ABC123L5",32)}, {0x0820,padded("12345678-1234-5678-9012-123456789abc",36,0)},
            {0x0009,{0,{0,0,0,0}}}, {0x1623,{0,{5}}}};
        const auto ltfs = CmDecoder{}.decode_ltfs(attributes,5);
        require(ltfs["isltfs"] == true && ltfs["volumeuuid"].is_string(), "LTFS marker/UUID decode failed");
        require(ltfs["volumechangereference"]["reliable"] == false && ltfs["volumelockstate"]["code"] == 5, "VCR/lock decode failed");
        require(CmDecoder{}.decode_ltfs(attributes,4).is_null(), "LTO-4 must not expose LTFS metadata even with a marker");
        require(CmDecoder{}.decode_ltfs({},5).is_null() && CmDecoder{}.decode_ltfs(attributes,0).is_null(), "Missing LTFS data or generation must not expose LTFS metadata");
        require(!ltfs.contains("applicationversion") && !ltfs.contains("volumecoherencyinformation"), "Missing LTFS fields must be omitted");
        attributes[0x0801] = padded("OTHER",32);
        require(CmDecoder{}.decode_ltfs(attributes,5).is_null(), "Non-LTFS marker was accepted");
        attributes[0x0801].bytes.pop_back();
        require(CmDecoder{}.decode_ltfs(attributes,5).is_null(), "Truncated MAM data must not expose LTFS metadata");
        require(CmDecoder{}.decode(memory,attributes)["barcode"]["value"] == "ABC123L5", "Barcode decode failed");
        attributes[0x0003] = {0,{0,0,0,0,0,0,0,42}};
        require(CmDecoder{}.decode(memory,attributes)["tape"]["usagecount"] == "42", "MAM load-count decode failed");
        attributes[0x0003].bytes.pop_back();
        require(!CmDecoder{}.decode(memory,attributes)["tape"].contains("usagecount"), "Truncated load count must be omitted");
        require(CmDecoder{}.parse_mam_attributes({0,0,0,6,8,0,1,0,1,'A'}).at(0x0800).bytes == std::vector<uint8_t>{'A'}, "MAM descriptor parse failed");
        rejects([] { CmDecoder{}.parse_mam_attributes({0,0,0,7,8,0,1,0,1,'A'}); });
        rejects([] { CmDecoder{}.parse_mam_attributes({0,0,0,5,8,0,1,0,8}); });
        rejects([] { CmDecoder{}.parse_mam_attributes({0,0,0,10,8,0,1,0,0,8,0,1,0,0}); });

        int calls = 0;
        bool local_saved = false;
        long status = 202;
        bool accepted = true;
        std::wstring receipt;
        const HttpTransport transport = [&](const HttpRequest& request, const std::atomic_bool*) {
            ++calls;
            require(local_saved,"Scan completion must precede HTTP delivery");
            require(request.report.json == report.json && request.settings.user_id == L"user" && request.settings.password == L"secret", "Upload request differs from saved JSON or credentials");
            return HttpResponse{status,{},receipt,accepted};
        };
        Settings settings;
        auto delivery = deliver_report(report,settings,directory,nullptr,transport,[&] {
            require(std::filesystem::exists(directory/L"01020304.squiz"),"Completion must follow local JSON save");
            local_saved = true;
        });
        require(delivery.success && !delivery.sent && calls == 0, "Blank endpoint must not send anything");
        std::ifstream saved(directory/L"01020304.squiz",std::ios::binary);
        require(std::string(std::istreambuf_iterator<char>(saved),{}) == report.json, "Local JSON differs from report");
        saved.close();
        settings.endpoint=L"https://example.invalid/ingest"; settings.user_id=L"user"; settings.password=L"secret";
        // A type-2 CM is readable but outside the supported RF write profile.
        auto older=chip;
        older.cm_info->type=2;
        auto small=memory;
        small.resize(8160);
        small[5]=8;
        small[7]=2;
        int attempts=0;
        const DesktopUpdate unsupported=[&](const Report&,bool&){
            ++attempts;
            return raw_squiz_payload(small);
        };
        for(bool enabled:{true,false}){
            const auto scan=prepare_desktop_scan(older,small,enabled,unsupported);
            require(attempts==1 && !scan.write_uncertain && scan.update_error.empty()==!enabled,
                    "Unsupported write must warn only when enabled");
            const auto parsed=CmDecoder{}.parse_json(scan.report.json);
            require(parsed["metadata"]["cmupdated"]==false && parsed["tape"]["cm"]["bytecount"]==8160,
                    "Unsupported write lost the original CM");
            bool displayed=false;
            int posts=0;
            const auto result=deliver_report(scan.report,settings,directory,nullptr,
                [&](const HttpRequest& request,const std::atomic_bool*){
                    ++posts;
                    require(displayed && request.report.json==scan.report.json,"Upload must follow saved report display");
                    return HttpResponse{200,{},L"accepted",true};
                },[&]{
                    std::ifstream file(directory/L"01020304.squiz",std::ios::binary);
                    displayed=std::string(std::istreambuf_iterator<char>(file),{})==scan.report.json;
                });
            require(result.success && result.sent && posts==1 && displayed,"Readable tape must save and post once");
        }
        std::string event;
        const auto uncertain=prepare_desktop_scan(older,small,true,[&](const Report& before,bool& started)->std::vector<uint8_t>{
            event=before.event_id;
            started=true;
            throw std::runtime_error("verification failed");
        });
        const auto retained=CmDecoder{}.parse_json(uncertain.report.json);
        require(uncertain.write_uncertain && retained["metadata"]["cmupdated"]=="unknown" &&
                retained["metadata"]["eventid"]==event,"Unverified write must retain scan identity and unknown outcome");
        rejects([&]{prepare_desktop_scan(older,bad_memory,true,unsupported);});
        require(attempts==1,"Invalid CM must never reach the updater");
        delivery = deliver_report(report,settings,directory,nullptr,transport);
        require(delivery.success && delivery.sent && calls == 1, "2xx must indicate upload success");
        receipt=L"updated\nReport updated.\nExisting tape matched.";
        delivery=deliver_report(report,settings,directory,nullptr,transport);
        require(delivery.success && delivery.server_message.find("Report updated.")!=std::string::npos && delivery.message.find(L"Existing tape matched.")!=std::wstring::npos,"Server receipt not passed to desktop details/notification");
        accepted=false;
        delivery=deliver_report(report,settings,directory,nullptr,transport);
        require(!delivery.success && !delivery.sent && !delivery.server_message.empty(),"2xx logical rejection ignored or server text lost");
        accepted=true;
        for (long failure : {302L,401L,500L}) {
            status = failure;
            delivery = deliver_report(report,settings,directory,nullptr,transport);
            require(!delivery.success && !delivery.sent && std::filesystem::exists(directory/L"01020304.squiz"), "Failed upload must retain local JSON");
        }
        std::atomic_bool cancelled{true};
        const int before = calls;
        deliver_report(report,settings,directory,&cancelled,transport);
        settings.password.clear();
        deliver_report(report,settings,directory,nullptr,transport);
        require(calls == before, "Cancelled or credential-less uploads must not run");
        auto invalid = report; invalid.filename = "../bad.json";
        rejects([&] { deliver_report(invalid,settings,directory,nullptr,transport); });
        // Remove only files this test created, without a recursive filesystem operation.
        std::filesystem::remove(directory/L"01020304.squiz");
        std::filesystem::remove(directory);
        std::cout << "Polling, CM decoding, JSON persistence and delivery checks passed.\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
