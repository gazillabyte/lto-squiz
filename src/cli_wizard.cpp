// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file src/cli_wizard.cpp
 * @brief Present the curses configuration questionnaire on Windows and Linux.
 * @details Uses cursor-key choices, multiple-drive selection, editable values and a final review before saving YAML. Sole devices are selected automatically only when unambiguous. CM update permission defaults No, is distinct from robotics, and enables an optional Squiz barcode question; setup itself performs no media moves or CM writes.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
#include "cli_config.h"
#include "json_upload.h"
#include <algorithm>
#include <clocale>
#include <cstdio>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#include <curses.h>
#undef erase
#undef clear
#undef move
namespace squiz::cli {
namespace {
class Cancelled final:public std::exception {};
bool enter(int key){return key=='\n' || key=='\r' || key==KEY_ENTER;}
std::vector<std::string> wrap(const std::string& text,int width){
    std::vector<std::string> lines;std::istringstream input(text);std::string paragraph;
    while(std::getline(input,paragraph)){
        if(paragraph.empty()){lines.emplace_back();continue;}
        while(paragraph.size()>static_cast<size_t>(width)){
            auto split=paragraph.rfind(' ',static_cast<size_t>(width));if(split==std::string::npos || !split)split=width;
            lines.push_back(paragraph.substr(0,split));paragraph=paragraph.substr(split+(paragraph[split]==' '?1:0));
        }
        lines.push_back(paragraph);
    }
    return lines;
}
/** @brief Prefix setting help with the exact YAML path; non-setting dialogs omit it. */
std::string setting_help(const std::string& key,const std::string& text){
    return key.empty()?text:"YAML key: "+key+"\n\n"+text;
}
class Screen {
    int height_{},width_{};bool active_{};
public:
    Screen(){
#ifdef _WIN32
        DWORD mode{};if(!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),&mode) || !GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE),&mode))
#else
        if(!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
#endif
            throw std::runtime_error("The configuration wizard needs an interactive terminal; use -c PATH for saved YAML");
        std::setlocale(LC_ALL,"");
        if(!initscr())throw std::runtime_error("Cannot initialize the terminal wizard");active_=true;
        cbreak();noecho();keypad(stdscr,TRUE);curs_set(0);
        if(has_colors()){
            start_color();const auto white=static_cast<short>(COLORS>=16?COLOR_WHITE+8:COLOR_WHITE);
            init_pair(1,white,COLOR_BLUE);
            init_pair(2,COLORS>=16?static_cast<short>(COLOR_BLUE+8):COLOR_BLUE,COLOR_BLACK);
            init_pair(3,white,COLOR_BLACK);
        }
    }
    ~Screen(){if(active_)endwin();}
    void put(int y,int x,const std::string& value,int style=A_NORMAL){
        if(y<0 || y>=height_ || x<0 || x>=width_-1)return;
        wattrset(stdscr,style);mvwaddnstr(stdscr,y,x,value.c_str(),width_-x-2);wattrset(stdscr,A_NORMAL);
    }
    int detail_style() const{return has_colors()?COLOR_PAIR(2)|A_BOLD:A_NORMAL;}
    int heading_style() const{return has_colors()?COLOR_PAIR(3)|A_BOLD:A_BOLD;}
    bool frame(const std::string& title,const std::string& footer){
        getmaxyx(stdscr,height_,width_);werase(stdscr);
        if(height_<18 || width_<60){put(0,0,"Resize this terminal to at least 60 columns x 18 rows.");put(2,0,"Esc cancels setup.");wrefresh(stdscr);return false;}
        box(stdscr,0,0);put(1,2,"LTO-Squiz " LTO_SQUIZ_VERSION " - Configuration",has_colors()?COLOR_PAIR(1)|A_BOLD:A_BOLD);
        put(3,2,title,heading_style());put(height_-2,2,footer,detail_style());return true;
    }
    int body(const std::string& text){
        int row=5;for(const auto& line:wrap(text,width_-6)){if(row>=height_-5)break;put(row++,3,line,detail_style());}return row+1;
    }
    int key(){const auto result=wgetch(stdscr);if(result==27)throw Cancelled();
#ifdef _WIN32
        if(result==KEY_RESIZE)resize_term(0,0);
#endif
        return result;}
    void status(const std::string& title,const std::string& text){
        frame(title,"Please wait - no media moves or CM writes");body(text);wrefresh(stdscr);
    }
    size_t select(const std::string& title,const std::string& text,const std::vector<std::string>& entries,size_t initial=0,const std::string& yaml_key={}){
        if(entries.empty())throw std::runtime_error("No choices available");size_t selected=std::min(initial,entries.size()-1),first{};
        for(;;){
            if(!frame(title,"Up/Down: choose   Enter: continue   Esc: cancel")){key();continue;}
            const auto top=body(setting_help(yaml_key,text));const auto count=static_cast<size_t>(std::max(1,height_-top-3));
            if(selected<first)first=selected;if(selected>=first+count)first=selected-count+1;
            for(size_t i=first;i<entries.size() && i<first+count;++i)put(top+static_cast<int>(i-first),3,(i==selected?"> ":"  ")+entries[i],detail_style()|(i==selected?A_REVERSE:A_NORMAL));
            curs_set(0);wrefresh(stdscr);const auto k=key();
            if(k==KEY_UP && selected) --selected;else if(k==KEY_DOWN && selected+1<entries.size())++selected;
            else if(k==KEY_HOME)selected=0;else if(k==KEY_END)selected=entries.size()-1;else if(enter(k))return selected;
        }
    }
    void message(const std::string& title,const std::string& text,const std::string& yaml_key={}){select(title,text,{"Continue"},0,yaml_key);}
    bool confirm(const std::string& title,const std::string& text,bool fallback=false,const std::string& yaml_key={}){return select(title,text,{"No","Yes"},fallback?1:0,yaml_key)==1;}
    std::vector<size_t> multiple(const std::string& title,const std::vector<std::string>& entries,const std::string& yaml_key={}){
        std::vector<bool> checked(entries.size());checked[0]=true;size_t cursor{},first{};
        for(;;){
            if(!frame(title,"Up/Down: move   Space: select   Enter: continue   Esc: cancel")){key();continue;}
            const auto top=body(setting_help(yaml_key,"Select one or more tape drives. Selected drives take turns scanning tapes."));
            const auto count=static_cast<size_t>(std::max(1,height_-top-3));
            if(cursor<first)first=cursor;if(cursor>=first+count)first=cursor-count+1;
            for(size_t i=first;i<entries.size() && i<first+count;++i)
                put(top+static_cast<int>(i-first),3,(checked[i]?"[x] ":"[ ] ")+entries[i],detail_style()|(i==cursor?A_REVERSE:A_NORMAL));
            wrefresh(stdscr);const auto k=key();
            if(k==KEY_UP && cursor)--cursor;else if(k==KEY_DOWN && cursor+1<entries.size())++cursor;
            else if(k==' ')checked[cursor]=!checked[cursor];else if(enter(k)){
                std::vector<size_t> values;for(size_t i=0;i<checked.size();++i)if(checked[i])values.push_back(i);
                if(!values.empty())return values;beep();
            }
        }
    }
    std::string input(const std::string& title,const std::string& text,std::string value={},const std::string& yaml_key={}){
        size_t cursor=value.size();
        for(;;){
            if(!frame(title,"Type to edit   Ctrl+U: clear   Home/End   Enter: accept   Esc: cancel")){key();continue;}
            const auto row=body(setting_help(yaml_key,text));const auto available=static_cast<size_t>(std::max(1,width_-10));
            const auto first=cursor>=available?cursor-available+1:0;
            put(row,3,"> "+value.substr(first,available),detail_style()|A_UNDERLINE);curs_set(1);wmove(stdscr,row,5+static_cast<int>(cursor-first));
            wrefresh(stdscr);const auto k=key();
            if(enter(k)){curs_set(0);return value;}
            if(k==KEY_LEFT && cursor)--cursor;else if(k==KEY_RIGHT && cursor<value.size())++cursor;
            else if(k==KEY_HOME || k==1)cursor=0;else if(k==KEY_END || k==5)cursor=value.size();
            else if((k==KEY_BACKSPACE || k==127 || k==8) && cursor){value.erase(--cursor,1);}
            else if(k==KEY_DC && cursor<value.size())value.erase(cursor,1);
            else if(k==21){value.clear();cursor=0;}
            else if(k>=32 && k<=255 && value.size()<4096){value.insert(cursor++,1,static_cast<char>(k));}
        }
    }
    bool review(const std::string& text){
        size_t first{};
        for(;;){
            if(!frame("Review configuration - are these settings OK?","Up/Down: scroll   Enter: approve   N: cancel without saving   Esc: cancel")){key();continue;}
            struct ReviewLine {std::string text;size_t label_length;};
            std::vector<ReviewLine> lines;std::istringstream input(text);std::string paragraph;
            while(std::getline(input,paragraph)){
                if(paragraph.empty()){lines.push_back({{},0});continue;}
                const auto separator=paragraph.find(": ");
                const auto label_end=separator==std::string::npos?paragraph.size():separator+2;size_t consumed{};
                for(const auto& line:wrap(paragraph,width_-6)){
                    lines.push_back({line,consumed<label_end?std::min(line.size(),label_end-consumed):0});
                    consumed+=line.size();if(consumed<paragraph.size() && paragraph[consumed]==' ')++consumed;
                }
            }
            const auto count=static_cast<size_t>(height_-8);
            first=std::min(first,lines.size()>count?lines.size()-count:0);
            for(size_t i=first;i<lines.size() && i<first+count;++i){
                const auto& line=lines[i];const auto row=5+static_cast<int>(i-first);
                put(row,3,line.text.substr(0,line.label_length),heading_style());
                put(row,3+static_cast<int>(line.label_length),line.text.substr(line.label_length),detail_style());
            }
            curs_set(0);wrefresh(stdscr);const auto k=key();
            if(enter(k) || k=='y' || k=='Y')return true;if(k=='n' || k=='N')return false;
            if(k==KEY_DOWN && first+count<lines.size())++first;else if(k==KEY_UP && first)--first;
            else if(k==KEY_NPAGE)first=std::min(first+count,lines.size()>count?lines.size()-count:0);
            else if(k==KEY_PPAGE)first=first>count?first-count:0;
        }
    }
};
std::string describe(const DiscoveredDevice& d){
    auto label=d.path;if(!d.info.vendor.empty())label+="  "+d.info.vendor+" "+d.info.product;
    if(!d.info.serial.empty())label+="  ["+d.info.serial+"]";
    if(!d.error.empty())label+="  (identification unavailable)";return label;
}
/** @brief Review every serialized/default setting with its exact YAML key and value. */
std::string summary(const Config& c){
    std::ostringstream out;
    const auto row=[&](const std::string& label,const std::string& key,const std::string& value){out<<label<<" ["<<key<<"]: "<<value<<'\n';};
    const auto boolean=[](bool value){return value?"true":"false";};
    row("Config schema","version","1");
    row("Library","changer",c.changer.empty()?"'' (stand-alone drives)":c.changer);
    row("Robot element","transport_element",std::to_string(c.transport_element));
    for(size_t i=0;i<c.drives.size();++i){const auto& d=c.drives[i];const auto prefix="drives["+std::to_string(i)+"].";
        row("Drive",prefix+"device",d.device);
        row("Drive bay",prefix+"element",d.element<0?"Not applicable (omitted)":std::to_string(d.element));
        row("Confirmed mapping",prefix+"confirmed_mapping",boolean(d.confirmed_mapping));}
    row("Squiz barcode","cm_update.barcode",c.cm_barcode?*c.cm_barcode:"Not set (omitted; preserve/use cartridge label)");
    row("Allow full header loading","allow_full_load",std::string(boolean(c.allow_full_load))+(c.allow_full_load?" (fallback permitted; mount history may change)":" (CM-only required)"));
    row("CM read-only","read_only",std::string(boolean(c.read_only))+(c.read_only?" (Squiz CM writes disabled)":" (Squiz CM writes enabled)"));
    row("Media movement","move_media",boolean(c.move_media));
    row("Unload at startup","allow_startup_unload",boolean(c.allow_startup_unload));
    row("Barcode filter","barcode_filter",c.barcode_filter);
    row("Report directory","output_dir",c.output_dir);
    row("Log file","log_file",c.log_file.empty()?"'' (console only)":c.log_file);
    row("Timeout seconds","timeout",std::to_string(c.timeout));
    row("Continue after recovered errors","continue_on_error",boolean(c.continue_on_error));
    row("Unassigned tapes URL","http.unassigned_url",c.unassigned_url.empty()?"'' (disabled)":c.unassigned_url);
    row("Upload URL","http.url",c.url.empty()?"'' (disabled)":c.url);
    row("HTTP user","http.user",c.user.empty()?"''":c.user);
    row("Password environment variable","http.password_env",c.password_env);
    row("CA bundle","http.ca_bundle",c.ca_bundle.empty()?"'' (system trust)":c.ca_bundle);
    return out.str();
}
}
int configure_interactive(){
    try{
        Screen screen;screen.status("Finding tape hardware","Discovering libraries and tape drives. Setup only creates configuration; it never starts a scan.");
        const auto found=discover_devices();std::vector<DiscoveredDevice> changers,drives;
        for(const auto& d:found)(d.info.type==8?changers:drives).push_back(d);
        if(drives.empty()){screen.message("No tape drives found","Connect a tape drive and install its driver, then run this helper again.");return 1;}
        Config c;std::vector<scsi::Element> elements;
        if(!changers.empty()){
            size_t pick{};
            if(changers.size()==1)screen.message("Library selected automatically","Only one library was found:\n\n"+describe(changers[0]),"changer");
            else {std::vector<std::string> choices;for(const auto& d:changers)choices.push_back(describe(d));choices.push_back("Stand-alone drives (no library)");
                pick=screen.select("Select library","Choose the library to scan, or stand-alone drives.",choices,0,"changer");}
            if(pick<changers.size()){
                c.changer=changers[pick].path;screen.status("Reading library layout","Identifying robot and drive bays. No media will be moved.");
                auto device=scsi::open_device(c.changer);elements=scsi::inventory(*device);
                try{const auto ids=scsi::inventory(*device,true);for(auto& e:elements)for(const auto& id:ids)if(e.address==id.address)e.identifiers=id.identifiers;}
                catch(const scsi::Error& e){if(e.sense.key!=5)throw;}
                std::vector<scsi::Element> robots;for(const auto& e:elements)if(e.type==1)robots.push_back(e);
                if(robots.empty())throw std::runtime_error("The library reports no robot element");
                if(robots.size()==1)c.transport_element=robots.front().address;
                else {std::vector<std::string> choices;for(const auto& e:robots)choices.push_back("Robot element "+std::to_string(e.address));
                    c.transport_element=robots[screen.select("Select robot","Choose the robot to use.",choices,0,"transport_element")].address;}
            }
        }
        std::vector<size_t> selected;
        if(drives.size()==1){selected={0};screen.message("Tape drive selected automatically","Only one tape drive was found:\n\n"+describe(drives[0]),"drives[].device");}
        else {std::vector<std::string> choices;for(const auto& d:drives)choices.push_back(describe(d));selected=screen.multiple("Select tape drives",choices,"drives[].device");}
        std::set<int> assigned;
        for(auto i:selected){DriveConfig d;d.device=drives[i].path;
            if(!c.changer.empty()){
                std::vector<scsi::Element> bays;for(const auto& e:elements)if(e.type==4 && !assigned.count(e.address))bays.push_back(e);
                if(bays.empty())throw std::runtime_error("Not enough library drive bays for the selected drives");
                const auto match=std::find_if(bays.begin(),bays.end(),[&](const auto& e){return scsi::matches(drives[i].info,e);});
                if(match!=bays.end())d.element=match->address;
                else if(bays.size()==1 && drives.size()==1 && changers.size()==1){
                    d.element=bays[0].address;d.confirmed_mapping=true;
                    screen.message("Drive bay selected automatically","This library has one drive bay and this computer has one tape drive.\n\n"+d.device+" -> library drive bay (element "+std::to_string(d.element)+").","drives[].element, drives[].confirmed_mapping");
                }else {std::vector<std::string> choices;for(const auto& e:bays)choices.push_back("Drive bay - element "+std::to_string(e.address)+(e.full?" (occupied)":" (empty)"));
                    const auto pick=screen.select("Match tape drive to library bay","Which physical drive bay belongs to "+d.device+"? This tells the robot where to load tapes.",choices,0,"drives[].element, drives[].confirmed_mapping");
                    d.element=bays[pick].address;d.confirmed_mapping=true;}
                assigned.insert(d.element);
            }
            c.drives.push_back(d);
        }
        if(!c.changer.empty())c.allow_startup_unload=screen.confirm("May Squiz unload an already-loaded tape?",
            "Move it to an empty storage slot before scanning the library, preferring its original slot when available. Only enable this when backup jobs are stopped.\n\n"
            "Squiz must obtain exclusive access and SCSI reservations. It may release this host connection's removal lock; other initiators' locks and reservations remain in force.",false,"allow_startup_unload");
        c.allow_full_load=screen.confirm("May Squiz fully load/thread tapes if CM-only is unsupported?",
            "Some drives, including IBM firmware with fixed AUTOLOAD MODE, require full loading to read CM. Yes permits this fallback; it may change mount counts and recent-drive history.\n\n"
            "No requires CM-only support and stops before inserting the next tape if unavailable. This is separate from returning an already-loaded tape and from writing Squiz user data.",false,"allow_full_load");
        for(;;){c.barcode_filter=screen.input("Barcode filter","* selects all tapes. !(CLN*)* excludes cleaning labels.",c.barcode_filter,"barcode_filter");
            try{scsi::barcode_matches("",c.barcode_filter);break;}catch(const std::exception& e){screen.message("Invalid barcode filter",e.what());}}
        for(;;){c.output_dir=screen.input("JSON report directory","Save cartridge reports in this directory. Relative paths are based on the YAML file.",c.output_dir,"output_dir");
            if(!c.output_dir.empty())break;screen.message("Directory required","Enter a directory for the JSON reports.");}
        c.log_file=screen.input("Log file","Leave blank for console logging only.",{},"log_file");
        c.read_only=!screen.confirm("Is it OK if we update the CM chip with user data?",
            "Yes sets read_only: false; No sets read_only: true.\n\nThis will not interfere with backup user data (no existing userdata will be updated unless it is from squiz).\n\n"
            "Updating userdata helps squiz track tapes, but it does leave a trail and should not be done on other people's tapes.",false,"read_only");
        if(!c.read_only && c.changer.empty()){
            const auto value=screen.input("Squiz barcode (optional)","At most 10 ASCII characters. Leave blank to preserve existing Squiz data or use the physical/MAM barcode for a new record.",{},"cm_update.barcode");
            if(!value.empty())c.cm_barcode=value;
        }
        c.continue_on_error=screen.confirm("Continue after recovered scan errors?","Proceed to the next tape after a read or upload failure only when the current tape has been safely returned. Movement errors always stop the run.",false,"continue_on_error");
        for(;;){c.url=screen.input("HTTPS upload URL","Leave blank to save JSON locally without HTTP upload.",c.url,"http.url");
            try{validate_upload_url(c.url);break;}catch(const std::exception& e){screen.message("Invalid endpoint",e.what());}}
        for(;;){
            c.unassigned_url=screen.input("Unassigned tapes URL","Optional HTTPS URL to list tapes after scanning, normally ending in /api/v1/tapes/unassigned. Use the same host and port as uploads. Leave blank to skip.",c.unassigned_url,"http.unassigned_url");
            try{validate_inventory_url(c.unassigned_url,c.url);break;}
            catch(const std::exception& e){screen.message("Invalid endpoint",e.what());}
        }
        if(!c.url.empty() || !c.unassigned_url.empty()){
            for(;;){
                c.user=screen.input("HTTP user ID","Shared login for configured services.",c.user,"http.user");
                if(c.unassigned_url.empty() || (!c.user.empty() && c.user.find(':')==std::string::npos))break;
                screen.message("Invalid login","Enter a user ID without a colon.");
            }
            for(;;){c.password_env=screen.input("HTTP password environment variable","Enter the variable name, not the password. Passwords are never stored in YAML.",c.password_env,"http.password_env");if(!c.password_env.empty())break;}
            c.ca_bundle=screen.input("CA certificate bundle","Leave blank for system trust.",{},"http.ca_bundle");
        }
        if(!screen.review(summary(c)))return 0;
        for(;;){const auto value=screen.input("Where should the YAML configuration be saved?","This is the last setup step. Saving YAML does not start scanning.","lto-squiz.yaml");
            if(value.empty())continue;const auto path=std::filesystem::u8path(value);
            if(std::filesystem::exists(path) && !screen.confirm("Replace existing YAML?",path.u8string()+" already exists."))continue;
            try{save_config(c,path);screen.message("Configuration saved",path.u8string()+"\n\nRun with:\nlto-squiz -c \""+path.u8string()+"\"");return 0;}
            catch(const std::exception& e){screen.message("Could not save YAML",e.what());}
        }
    }catch(const Cancelled&){return 0;}
}
}
