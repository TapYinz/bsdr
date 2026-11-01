// SPDX-License-Identifier: Apache-2.0
// BSDR simulated interface beta. Terminal rendering follows btop's architecture:
// separate data, layout, border controls, input routing, and cached output rows.
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include <optional>
#include <poll.h>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include <vector>
#include "rtl_input.hpp"
#include "manual_profile.hpp"
#include "control_calibration.hpp"
#ifdef BSDR_NATIVE
#include "native/receiver.hpp"
#include "native/audio_test.hpp"
#endif
#include <filesystem>
#include <fstream>
#include <map>

using namespace std;
using Clock = chrono::steady_clock;
static volatile sig_atomic_t stopped = 0;
static void stop(int) { stopped = 1; }

enum class Kind { Number, Text, Choice };
struct Setting {
    int panel;
    string name, value, unit;
    Kind kind;
    double minimum = 0, maximum = 0;
    bool decimal = false, negative = false;
    vector<string> choices;
    char key = 0;
    size_t keyPos = 0;
};

static vector<Setting> defaults() {
    return {
        {0,"Frequency","853.50000","MHz",Kind::Number,24,1766,true,false,{}},
        {0,"Gain","28.0","dB",Kind::Number,0,49.6,true,false,{}},
        {0,"Squelch","-45","dB",Kind::Number,-120,0,false,true,{}},
        {0,"Sample rate","2.4","Msps",Kind::Number,0.25,3.2,true,false,{}},
        {1,"Filter","","",Kind::Text,0,0,false,false,{}},
        {1,"Sort","Name","",Kind::Choice,0,0,false,false,{"Name","Status","Frequency"}},
        {1,"Volume","65","%",Kind::Number,0,100,false,false,{}},
        {1,"Mute","Off","",Kind::Choice,0,0,false,false,{"Off","On"}},
        {1,"Recording","Off","",Kind::Choice,0,0,false,false,{"Off","On"}},
        {1,"Hold","Off","",Kind::Choice,0,0,false,false,{"Off","On"}},
        {2,"Pause","Off","",Kind::Choice,0,0,false,false,{"Off","On"}},
        {2,"Limit","100","",Kind::Number,10,500,false,false,{}},
        {1,"Talkgroup","205","",Kind::Number,1,65535,false,false,{}},
        {1,"Name","","",Kind::Text,0,0,false,false,{}},
        {4,"Profile","None","",Kind::Choice,0,0,false,false,{"None"}}
    };
}

static void assignKeys(vector<Setting>& settings) {
    set<char> used{'p'};
    for (auto& s : settings) {
        bool assigned = false;
        for (size_t p=0;p<s.name.size();++p) {
            char c = static_cast<char>(tolower(static_cast<unsigned char>(s.name[p])));
            if (c < 'a' || c > 'z' || used.contains(c) || c=='q') continue;
            used.insert(c); s.key=c; s.keyPos=p; assigned=true; break;
        }
        if (!assigned) throw runtime_error("No unused shortcut in " + s.name);
    }
}

struct AliasEntry { string name; bool listening=true; };

struct Editor { size_t setting, cursor; string pending, error; bool replace = true; };
struct Model {
    vector<Setting> settings = defaults();
    optional<Editor> editor;
    int focus=0, page=0, selected=0;
    bool liveInput=false, nativeInput=false, settingsOpen=false, replayInput=false, trunkFollowing=true;
    bool audioTestRequested=false,audioTestActive=false,decoderToggleRequested=false;
    string decoderState="Stopped";
    string detectedSampleRate="...";
    map<int,AliasEntry> aliases;
    map<int,bool> aliasPreferences;
    int aliasSelected=0,siteSelected=0;
    string channelHint="Select a profile/site / p Start calibrates if no control is saved";
    vector<ManualProfile> profiles;
    map<string,string> controlChoices;
    const SiteReference* selectedSite() const {
        const auto& list=sites();return list.empty()?nullptr:&list[clamp(siteSelected,0,static_cast<int>(list.size())-1)];
    }
    string chosenControl() const {
        const auto* p=profile();const auto* site=selectedSite();if(!p || !site)return "";
        if(!site->start.empty())return site->start;
        auto it=controlChoices.find(controlChoiceKey(*p,*site));
        if(it!=controlChoices.end() && find(site->controls.begin(),site->controls.end(),it->second)!=site->controls.end())return it->second;
        return "";
    }
    void previewSite(int index) {
        if(decoderState=="Calibrating" && index!=siteSelected) {channelHint="Cancel calibration with p before changing site";return;}
        siteSelected=index;
        if(nativeInput && decoderState=="Stopped" && profile())settings[0].value=chosenControl();
    }
    bool profileLoadRequested=false,profileSelectorOpen=false,profileSelectionChanged=false;
    int profileSelectorIndex=0;
    const ManualProfile* profile() const {
        for(const auto& p:profiles)if(p.name==value("Profile"))return &p;
        return nullptr;
    }
    const vector<SiteReference>& sites() const {
        static const vector<SiteReference> empty;
        const auto* p=profile();return p?p->sites:empty;
    }
    double frequencyMHz() const {return value("Frequency").empty()?0:stod(value("Frequency"));}
    int talkgroup() const {return value("Talkgroup").empty()?0:stoi(value("Talkgroup"));}
    bool hasSiteDirectory() const {return !sites().empty();}
    string audioTestStatus;
    bool disabled(size_t index) const {return nativeInput?index==3:liveInput && (index==2 || (index>=6 && index<10));}
    Model() { assignKeys(settings); }
    const string& value(const string& name) const {
        for (const auto& s: settings) if(s.name==name) return s.value;
        throw runtime_error("Unknown setting");
    }
    bool begin(size_t index) {
        if(editor || index>=settings.size()) return false;
        if(disabled(index)) return false;
        if(index==14) {
            focus=1;page=3;settingsOpen=false;profileSelectorOpen=true;
            profileSelectorIndex=static_cast<int>(find(settings[14].choices.begin(),settings[14].choices.end(),settings[14].value)-settings[14].choices.begin());
            return true;
        }
        if(profileSelectorOpen)return false;
        if(!settingsOpen) {
            focus=settings[index].panel==0?0:1;
            if(settings[index].panel>0) page=settings[index].panel-1;
        }
        editor=Editor{index,settings[index].value.size(),settings[index].value,"",true};
        return true;
    }
    // A prefix can be incomplete while typing, but must be valid to commit.
    bool prefix(const Setting& s, const string& text) const {
        if(s.kind!=Kind::Number) return true;
        int dots=0;
        for(size_t i=0;i<text.size();++i) {
            char c=text[i];
            if(c>='0' && c<='9') continue;
            if(c=='-' && i==0 && s.negative) continue;
            if(c=='.' && s.decimal && ++dots==1) continue;
            return false;
        }
        return true;
    }
    bool commit() {
        if(!editor) return false;
        auto& e=*editor; auto& s=settings[e.setting];
        if(s.kind==Kind::Number) {
            try {
                size_t end=0;
                double n=stod(e.pending,&end);
                if(!prefix(s,e.pending) || end!=e.pending.size() || !isfinite(n)) throw invalid_argument("format");
                if(n<s.minimum || n>s.maximum) {
                    ostringstream range; range<<"Use "<<s.minimum<<" to "<<s.maximum;
                    e.error=range.str(); return false;
                }
                if(liveInput && s.name=="Sample rate" && n>0.3 && n<=0.9) {
                    e.error="Use 0.25-0.3 or >0.9-3.2 Msps";return false;
                }
            } catch (...) { e.error="Enter a valid number"; return false; }
        }
        if(s.name=="Name" && !e.pending.empty() && talkgroup()==0) {e.error="Enter a talkgroup ID first";return false;}
        bool profileChanged=s.name=="Profile";
        if(profileChanged && decoderState=="Calibrating") {e.error="Cancel calibration with p before changing Profile";return false;}
        s.value=e.pending; editor.reset();
        if(profileChanged) {previewSite(0);channelHint="p Start uses saved control or calibrates all candidates";}
        return true;
    }
    bool key(const string& key) {
        if(editor) {
            auto& e=*editor; const auto& s=settings[e.setting];
            if(key=="escape") { editor.reset(); return true; }
            if(key=="enter") return commit();
            if(key=="tab" || key=="backtab") return false;
            if(s.kind==Kind::Choice) {
                if(key=="left" || key=="right" || key=="up" || key=="down" || key==" ") {
                    auto it=find(s.choices.begin(),s.choices.end(),e.pending);
                    int i=static_cast<int>(it-s.choices.begin());
                    int d=(key=="left" || key=="up")?-1:1;
                    e.pending=s.choices[(i+d+static_cast<int>(s.choices.size()))%s.choices.size()];
                    e.error.clear(); return true;
                }
                return false;
            }
            if(key=="left") { if(e.cursor) --e.cursor; e.replace=false; }
            else if(key=="right") { if(e.cursor<e.pending.size()) ++e.cursor; e.replace=false; }
            else if(key=="home") { e.cursor=0; e.replace=false; }
            else if(key=="end") { e.cursor=e.pending.size(); e.replace=false; }
            else if(key=="backspace") {
                if(e.replace) { e.pending.clear(); e.cursor=0; }
                else if(e.cursor) { e.pending.erase(--e.cursor,1); }
                e.replace=false;
            } else if(key=="delete") {
                if(e.cursor<e.pending.size()) e.pending.erase(e.cursor,1);
                e.replace=false;
            } else if(key.size()==1 && key[0]>=32 && key[0]<=126) {
                string candidate=e.replace ? "" : e.pending;
                size_t cursor=e.replace ? 0 : e.cursor;
                if(candidate.size()>=48) return false;
                candidate.insert(cursor,key);
                if(!prefix(s,candidate)) return false;
                e.pending=candidate; e.cursor=cursor+1; e.replace=false;
            } else return false;
            e.error.clear(); return true;
        }
        if(key=="p" && nativeInput && !settingsOpen) {decoderToggleRequested=true;return true;}
        if(key==string(1,settings[14].key))return begin(14);
        if(profileSelectorOpen) {
            if(key=="escape") {profileSelectorOpen=false;return true;}
            if(key=="up" || key=="down") {
                profileSelectorIndex=clamp(profileSelectorIndex+(key=="down"?1:-1),0,static_cast<int>(settings[14].choices.size())-1);return true;
            }
            if(key=="enter") {
                if(decoderState=="Calibrating") {channelHint="Cancel calibration with p before changing Profile";return false;}
                settings[14].value=settings[14].choices[profileSelectorIndex];previewSite(0);
                profileSelectorOpen=false;profileSelectionChanged=true;
                channelHint="p Start uses saved control or calibrates all candidates";return true;
            }
            if(key=="left" || key=="right" || key=="f9")profileSelectorOpen=false;
            else return false;
        }
        if(key=="f10" && !settingsOpen) {audioTestRequested=true;return true;}
        if(key=="f9" || (settingsOpen && key=="escape")) { settingsOpen=!settingsOpen; return true; }
        if(settingsOpen && (key=="tab" || key=="backtab" || key=="left" || key=="right" || key=="1" || key=="2")) return false;
        if(key=="tab" || key=="backtab") { focus=1-focus; return true; }
        if(key=="1" || key=="2") { focus=key[0]-'1'; return true; }
        if(key=="left" || key=="right") { page=(page+(key=="right"?1:3))%4; focus=1; return true; }
        if(page==3 && !settingsOpen) {
            if(key=="enter") {profileLoadRequested=true;return true;}
            if(key=="up" || key=="down") {
                focus=1;int last=hasSiteDirectory()?static_cast<int>(sites().size())-1:0;
                previewSite(clamp(siteSelected+(key=="down"?1:-1),0,last));return true;
            }
        }
        if(focus==1 && page==2 && !settingsOpen) {
            if(key=="down") {aliasSelected=min(aliasSelected+1,max(0,static_cast<int>(aliases.size())-1));return true;}
            if(key=="up") {aliasSelected=max(0,aliasSelected-1);return true;}
            if((key=="enter" || key==" ") && !aliases.empty()) {
                auto it=aliases.begin();advance(it,clamp(aliasSelected,0,static_cast<int>(aliases.size())-1));
                it->second.listening=!it->second.listening;
                aliasPreferences[it->first]=it->second.listening;return true;
            }
        }
        if(focus==1 && page==0 && key=="down") { ++selected; return true; }
        if(focus==1 && page==0 && key=="up") { selected=max(0,selected-1); return true; }
        if(key.size()==1) {
            char c=static_cast<char>(tolower(static_cast<unsigned char>(key[0])));
            for(size_t i=0;i<settings.size();++i) if((i<12 || settingsOpen) && (settingsOpen || settings[i].panel==(focus==0?0:page+1)) && settings[i].key==c) return begin(i);
        }
        return false;
    }
};

// State colors independently expressed from SDRTrunk's ChannelMetadataPanel.setColors().
struct State { const char* name; int fg,bg; };
static const array<State,9> states{{
    {"ACTIVE",0x0000ff,0x00ffff}, {"CALL",0xffff00,0x0000ff},
    {"CONTROL",0x0000ff,0xffc800}, {"DATA",0x0000ff,0x00ff00},
    {"ENCRYPTED",0xffffff,0xff00ff}, {"FADE",0x404040,0xc0c0c0},
    {"IDLE",0x404040,0xffffff}, {"RESET",0xffff00,0xffafaf},
    {"TEARDOWN",0xffffff,0x404040}
}};
struct Row { string name; double offset; int from,to,state; string protocol="P25-P1"; };
struct Event { string time,text; int state; };
struct Simulation {
    vector<Row> rows{
        {"PSERN Control",-.725,0,0,2}, {"North Dispatch",.7875,104231,205,1},
        {"Fire Dispatch",.3125,120402,1101,0}, {"Public Works",-.2625,131820,451,3},
        {"Tac 2",.5375,104218,207,4}, {"Transit",-.4875,153041,3201,5},
        {"South Dispatch",.0625,104633,209,6}, {"Utilities",-.0625,140022,615,7},
        {"County Services",.6625,141119,903,8}
    };
    deque<Event> events;
    int tick=0;
    static string timestamp() {
        time_t now=time(nullptr); tm out{}; localtime_r(&now,&out);
        char text[16]; strftime(text,sizeof(text),"%H:%M:%S",&out); return text;
    }
    void log(string text,int state=0) {
        events.push_front({timestamp(),std::move(text),state});
        while(events.size()>500) events.pop_back();
    }
    Simulation() {
        log("Simulated receiver ready. No hardware or audio is connected.",2);
        log("Demo traffic loaded; status cells follow SDRTrunk colors.",1);
    }
    void advance(const Model& m) {
        ++tick;
        if(m.value("Hold")=="On") return;
        for(size_t i=1;i<rows.size();++i) {
            auto& row=rows[i]; int old=row.state;
            row.state=static_cast<int>((tick/2+i-1)%states.size());
            if(row.state!=old && m.value("Pause")=="Off")
                log(row.name+"  "+states[old].name+" -> "+states[row.state].name,row.state);
        }
        size_t limit=static_cast<size_t>(stoi(m.value("Limit")));
        while(events.size()>limit) events.pop_back();
    }
};

static constexpr int background=0x0c1015, foreground=0xc8d2dc;
static constexpr int dim=0x748596, border=0x384858, accent=0x6cd4cb, gold=0xf2c879;
struct Cell {
    string text=" "; int fg=foreground,bg=background; bool bold=false,underline=false;
};
struct Surface {
    int width,height;
    vector<Cell> cells;
    Surface(int w,int h):width(w),height(h),cells(static_cast<size_t>(w*h)){}
    void put(int x,int y,const string& glyph,int fg=foreground,int bg=background,bool bold=false,bool underline=false) {
        if(x>=0 && x<width && y>=0 && y<height) cells[static_cast<size_t>(y*width+x)]={glyph,fg,bg,bold,underline};
    }
    void text(int x,int y,const string& text,int fg=foreground,int bg=background,bool bold=false) {
        for(char c:text) { if(x>=width) break; put(x++,y,string(1,c),fg,bg,bold); }
    }
    void fill(int x,int y,int n,int fg=foreground,int bg=background) { for(int i=0;i<n;++i) put(x+i,y," ",fg,bg); }
    void line(int y,int color) { for(int x=1;x<width-1;++x) put(x,y,"─",color); }
    void box(int y,int h,bool focused,const string& title) {
        int color=focused?accent:border;
        line(y,color); line(y+h-1,color);
        put(0,y,"╭",color); put(width-1,y,"╮",color);
        put(0,y+h-1,"╰",color); put(width-1,y+h-1,"╯",color);
        for(int i=y+1;i<y+h-1;++i) { put(0,i,"│",color); put(width-1,i,"│",color); }
        text(2,y," "+title+" ",focused?accent:dim,background,true);
    }
    static string colors(const Cell& c) {
        auto rgb=[](int v){ return to_string((v>>16)&255)+";"+to_string((v>>8)&255)+";"+to_string(v&255); };
        return "\033[0;"+string(c.bold?"1;":"")+string(c.underline?"4;":"")+"38;2;"+rgb(c.fg)+";48;2;"+rgb(c.bg)+"m";
    }
    vector<string> encoded() const {
        vector<string> lines;
        for(int y=0;y<height;++y) {
            string line; optional<Cell> previous;
            for(int x=0;x<width;++x) {
                const auto& c=cells[static_cast<size_t>(y*width+x)];
                if(!previous || c.fg!=previous->fg || c.bg!=previous->bg || c.bold!=previous->bold || c.underline!=previous->underline)
                    line+=colors(c);
                line+=c.text; previous=c;
            }
            lines.push_back(std::move(line));
        }
        return lines;
    }
};
struct Rect { int y,h; };
struct Hit { int x,y,w; size_t setting; };
// Display-relative scaling: the native FFT is unnormalised dB, not dBFS.
// Estimate the noise robustly so one narrow spur cannot flatten the whole plot.
struct SpectrumScale {
    double bottom=-90,top=0,center=0,span=0;
    uint64_t frame=0;
    bool ready=false;
    Clock::time_point updated{};
    void reset() {ready=false;frame=0;}
    void update(const IQSpectrum& spectrum,double frequency,double bandwidth) {
        bool retuned=!ready || center!=frequency || span!=bandwidth;
        if(!retuned && frame==spectrum.frames)return;
        vector<double> values;
        for(double db:spectrum.db)if(isfinite(db))values.push_back(db);
        if(values.empty()) {reset();return;}
        sort(values.begin(),values.end());
        double noise=values[static_cast<size_t>((values.size()-1)*.35)];
        double signal=values[static_cast<size_t>((values.size()-1)*.995)];
        double targetBottom=noise-2;
        double targetTop=max(noise+28,signal+4);
        auto now=Clock::now();
        if(retuned) {bottom=targetBottom;top=targetTop;}
        else {
            double dt=chrono::duration<double>(now-updated).count();
            bottom+=(targetBottom-bottom)*(1-exp(-dt/.8));
            double response=targetTop>top?.25:2.;
            top+=(targetTop-top)*(1-exp(-dt/response));
        }
        top=max(top,bottom+24);
        frame=spectrum.frames;center=frequency;span=bandwidth;updated=now;ready=true;
    }
    int level(double db) const {
        if(!ready || !isfinite(db))return 0;
        return clamp(static_cast<int>(round((db-bottom)/(top-bottom)*24)),0,24);
    }
};
struct View {
    SpectrumScale spectrumScale;
    array<Rect,2> panels{};
    vector<Hit> hits;
    optional<Hit> navigation,audioTestButton,decoderButton;
    vector<Hit> siteRows;
    vector<Hit> aliasButtons;
    vector<string> previous;
    int lastWidth=0,lastHeight=0;
    bool cursorShown=false;
    int cursorX=0,cursorY=0;
    int fps=30,p25Phase=0;
    void control(Surface& s,const Model& m,size_t index,int& x,int y,int limit,int fieldLimit=24) {
        const auto& item=m.settings[index];
        bool editing=m.editor && m.editor->setting==index;
        string value=editing?m.editor->pending:item.value;
        bool disabled=m.disabled(index);
        if(disabled) value=m.nativeInput && index==3?m.detectedSampleRate:"N/A";
        if(value.empty() && !editing) value=index==0?"Not set":index==12?"Not set":"All";
        int fieldCap=min(item.panel==0?14:24,fieldLimit);
        int fieldWidth=editing?min(fieldCap,max(10,static_cast<int>(value.size()+2))):min(fieldCap,static_cast<int>(value.size()));
        int size=static_cast<int>(item.name.size()+item.unit.size())+fieldWidth+5+(item.unit.empty()?0:1);
        if(x+size>=limit) return;
        int start=x;
        s.text(x++,y," ");
        for(size_t i=0;i<item.name.size();++i)
            s.put(x++,y,string(1,item.name[i]),i==item.keyPos && !disabled?gold:dim,background,i==item.keyPos && !disabled,i==item.keyPos && !disabled);
        s.text(x,y,": ",dim); x+=2;
        if(editing) {
            int bg=m.editor->error.empty()?0x203d49:0x652d38;
            s.fill(x,y,fieldWidth,foreground,bg);
            size_t offset=m.editor->cursor>=static_cast<size_t>(fieldWidth)?m.editor->cursor-static_cast<size_t>(fieldWidth)+1:0;
            s.text(x,y,value.substr(offset,static_cast<size_t>(fieldWidth)),foreground,bg,true);
            cursorShown=true; cursorX=x+static_cast<int>(m.editor->cursor-offset); cursorY=y;
            if(item.kind==Kind::Choice) cursorX=x;
        } else {
            string displayed=value.substr(0,static_cast<size_t>(fieldWidth));
            if(value.size()>static_cast<size_t>(fieldWidth) && !displayed.empty()) displayed.back()='~';
            s.text(x,y,displayed,accent);
        }
        x+=fieldWidth;
        if(!item.unit.empty()) { s.text(x++,y," "); s.text(x,y,item.unit,dim); x+=static_cast<int>(item.unit.size()); }
        s.text(x++,y," ");
        hits.push_back({start,y,x-start,index});
        ++x;
    }
    Surface renderSettings(Model& m,int w,int h) {
        Surface s(w,h);
        s.box(0,h-1,true,"Settings");
        string back=" F9 / Esc Back ";
        int bx=w-static_cast<int>(back.size())-2;
        s.text(bx,0,back,gold,background,true);
        navigation=Hit{bx,0,static_cast<int>(back.size()),0};
        s.text(3,2,"Select a highlighted letter to edit its setting.",dim);
        int split=w/2;
        auto group=[&](const string& title,initializer_list<size_t> children,int column,int row) {
            int left=column==0?2:split+1, right=column==0?split-1:w-2;
            int y=3+row;
            s.text(left+1,y,title,accent,background,true);
            for(size_t index:children) {
                int cx=left;
                int room=max(1,right-left-static_cast<int>(m.settings[index].name.size()+m.settings[index].unit.size())-7);
                control(s,m,index,cx,++y,right,min(14,room));
            }
        };
        group("Receiver",{0,1,3,14},0,0);
        group("Audio",{6,7,8},0,6);
        group("Decoder",{2,9},1,0);
        group("Display",{4,5},1,4);
        group("Events",{10,11},1,8);
        group("Aliases",{12,13},1,12);
        string help="F9 / Esc back  highlighted letter edit  q quit";
        if(m.editor) {
            const auto& e=*m.editor;
            help=e.error.empty()?"EDIT "+m.settings[e.setting].name+" / Enter apply / Esc cancel / arrows move or choose":e.error+" / Enter retry / Esc cancel";
        }
        s.text(1,h-1,help.substr(0,static_cast<size_t>(w-2)),m.editor?gold:dim);
        // Restrict the settings surface to its own grey/red palette.
        for(auto& cell:s.cells) {
            if(cell.fg==foreground) cell.fg=0xd4d4d8;
            else if(cell.fg==dim) cell.fg=0xaaaaaf;
            else if(cell.fg==accent) cell.fg=0xe65d65;
            else if(cell.fg==gold) cell.fg=0xff858b;
            else if(cell.fg==border) cell.fg=0x67676e;
            if(cell.bg==background) cell.bg=0x252529;
            else if(cell.bg==0x203d49) cell.bg=0x573239;
            else if(cell.bg==0x652d38) cell.bg=0x792c37;
        }
        return s;
    }
    Surface render(Model& m,const Simulation& simulation,int w,int h,const RtlInput* radio=nullptr) {
        if(m.nativeInput) {
            m.detectedSampleRate="...";
            // The published wideband span is the actual capture sample rate.
            if(radio && radio->fresh() && radio->spanMHz()>0) {
                char rate[32];snprintf(rate,sizeof rate,"%.6f",radio->spanMHz());
                m.detectedSampleRate=rate;
                while(m.detectedSampleRate.ends_with("0"))m.detectedSampleRate.pop_back();
                if(m.detectedSampleRate.ends_with("."))m.detectedSampleRate.pop_back();
            }
        }
        Surface s(w,h); hits.clear(); aliasButtons.clear(); siteRows.clear(); navigation.reset(); audioTestButton.reset(); decoderButton.reset(); cursorShown=false;
        if(w<80 || h<20) {
            s.text(1,1,"BSDR beta - SIMULATION",accent,background,true);
            s.text(1,3,"Please resize to at least 80 columns by 20 rows.");
            s.text(1,5,"Your pending edit is preserved. Ctrl+C exits.",dim);
            return s;
        }
        if(m.settingsOpen) return renderSettings(m,w,h);
        int spectrumHeight=w<115?8:7;
        panels={Rect{0,spectrumHeight},Rect{spectrumHeight,h-spectrumHeight-1}};
        s.box(0,spectrumHeight,m.focus==0,m.replayInput?"1 P25 / IQ REPLAY":radio?"1 RTL-SDR / REAL INPUT":"1 RTL-SDR / SIMULATED");
        const auto& play=panels[1]; const auto& events=panels[1];
        s.box(play.y,play.h,m.focus==1,m.profileSelectorOpen?"2 Select Profile":m.page==3?"2 Profile Setup":m.page==0?"2 Now Playing":m.page==1?"2 Events":"2 Aliases");
        string frameLabel=string(radio?" RTL / ":" SIM / ")+to_string(fps)+" FPS ";
        s.text(w-static_cast<int>(frameLabel.size())-2,1,frameLabel,dim);
        string settingsButton=" F9 Settings ";
        int settingsX=w-static_cast<int>(settingsButton.size())-2;
        s.text(settingsX,0,settingsButton,accent,background,true);
        s.put(settingsX+1,0,"F",gold,background,true,true);
        s.put(settingsX+2,0,"9",gold,background,true,true);
        navigation=Hit{settingsX,0,static_cast<int>(settingsButton.size()),0};
        string testButton=m.audioTestActive?" F10 Testing... ":" F10 Audio Test ";
        int testX=settingsX-static_cast<int>(testButton.size())-1;
        s.text(testX,0,testButton,accent,background,true);
        s.put(testX+1,0,"F",gold,background,true,true);
        s.put(testX+2,0,"1",gold,background,true,true);
        s.put(testX+3,0,"0",gold,background,true,true);
        audioTestButton=Hit{testX,0,static_cast<int>(testButton.size()),0};
        if(m.nativeInput) {
            string action=m.decoderState=="Calibrating"?"Cancel":m.decoderState=="Stopping"?"Wait":(m.decoderState=="Stopped" || m.decoderState=="Failed")?"Start":"Stop";
            string button=" p "+action+" ";
            int bx=testX-static_cast<int>(button.size())-1;
            s.text(bx,0,button,accent,background,true);
            s.put(bx+1,0,"p",gold,background,true,true);
            decoderButton=Hit{bx,0,static_cast<int>(button.size()),0};
        }
        double center=m.frequencyMHz();
        double span=stod(m.value("Sample rate"));
        if(radio && radio->frequencyMHz()>0) center=radio->frequencyMHz();
        if(radio && radio->spanMHz()>0) span=radio->spanMHz();
        if(radio && radio->fresh())spectrumScale.update(radio->spectrum,center,span);
        else spectrumScale.reset();
        // Animate from real time; decoder events keep their separate 1.3s clock.
        double seconds=chrono::duration<double>(Clock::now().time_since_epoch()).count();
        for(int x=2;x<w-2;++x) {
            double p=static_cast<double>(x-2)/(w-4);
            double power=.15+.05*sin(x*1.73+seconds*5);
            for(size_t i=0;i<simulation.rows.size();++i) {
                double peak=.5+simulation.rows[i].offset/span;
                double amplitude=.65+.15*sin(seconds*2.5+static_cast<double>(i)*1.7);
                power+=amplitude*exp(-pow((p-peak)*110,2));
            }
            int n=clamp(static_cast<int>(power*21),1,24);
            if(radio) {
                n=0;
                if(radio->fresh()) {
                    const auto& db=radio->spectrum.db;
                    size_t a=static_cast<size_t>(x-2)*db.size()/static_cast<size_t>(w-4);
                    size_t b=static_cast<size_t>(x-1)*db.size()/static_cast<size_t>(w-4);
                    double peak=-120;
                    for(size_t bin=a;bin<std::max(a+1,b) && bin<db.size();++bin) peak=std::max(peak,db[bin]);
                    n=spectrumScale.level(peak);
                }
            }
            static const array<string,9> blocks={" ","▁","▂","▃","▄","▅","▆","▇","█"};
            for(int r=0;r<3;++r) s.put(x,4-r,blocks[clamp(n-r*8,0,8)],r==2?gold:accent);
        }
        if(radio || !m.audioTestStatus.empty()) {
            string message=!m.audioTestStatus.empty()?m.audioTestStatus:radio->message;
            if(radio && radio->fresh() && spectrumScale.ready && m.audioTestStatus.empty()) {
                char scale[64];snprintf(scale,sizeof scale," / Auto %.0f..%.0f dB",spectrumScale.bottom,spectrumScale.top);
                message+=scale;
            }
            s.text(2,1,message.substr(0,static_cast<size_t>(w-4-frameLabel.size())),(radio && radio->fresh())?accent:gold);
        }
        if(center<=0)s.text(3,5,"No receive frequency configured",dim);
        for(int i=0;center>0 && i<5;++i) {
            char text[32]; snprintf(text,sizeof(text),"%.4f",center+span*(i/4.0-.5));
            int x=clamp(2+(w-12)*i/4,2,w-12); s.text(x,5,text,dim);
        }
        int x=2;
        for(size_t i=0;i<4;++i) control(s,m,i,x,spectrumHeight-1,w-2);
        // Narrow consoles wrap receiver controls above the lower border.
        for(size_t i=0;i<4;++i) if(none_of(hits.begin(),hits.end(),[&](const Hit& hit){return hit.setting==i;})) {
            int top=2; for(const auto& hit:hits) if(hit.y==spectrumHeight-2) top=max(top,hit.x+hit.w+1);
            control(s,m,i,top,spectrumHeight-2,w-2);
        }
        if(m.page==0) {
        x=19; control(s,m,4,x,play.y,w-2); control(s,m,5,x,play.y,w-2);
        x=2; for(size_t i=6;i<10;++i) control(s,m,i,x,play.y+play.h-1,w-2);
        bool wide=w>=115;
        s.text(3,play.y+1,wide?"STATUS       DECODER     FREQUENCY MHz   FROM       TO       NAME / ALIAS":"STATUS       FREQUENCY MHz   TGID     NAME / ALIAS",dim,background,true);
        vector<const Row*> rows;
        string filter=m.value("Filter");
        transform(filter.begin(),filter.end(),filter.begin(),[](unsigned char c){return tolower(c);});
        for(const auto& row:simulation.rows) {
            string name=row.name; transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return tolower(c);});
            if(name.find(filter)!=string::npos) rows.push_back(&row);
        }
        stable_sort(rows.begin(),rows.end(),[&](const Row* a,const Row* b){
            if(m.value("Sort")=="Status") return string(states[a->state].name)<states[b->state].name;
            if(m.value("Sort")=="Frequency") return a->offset<b->offset;
            return a->name<b->name;
        });
        if(!rows.empty()) m.selected=clamp(m.selected,0,static_cast<int>(rows.size())-1); else m.selected=0;
        int count=max(1,play.h-4);
        int start=m.selected>=count?m.selected-count+1:0;
        for(int i=start;i<min(static_cast<int>(rows.size()),start+count);++i) {
            const auto& row=*rows[i]; int y=play.y+2+i-start;
            bool selected=i==m.selected;
            int bg=selected?0x182e3b:background;
            s.fill(1,y,w-2,foreground,bg);
            if(selected) s.text(1,y,">",accent,bg,true);
            const auto& state=states[row.state];
            s.fill(3,y,11,state.fg,state.bg); s.text(4,y,state.name,state.fg,state.bg,true);
            char text[180];
            if(wide) snprintf(text,sizeof(text),"%-10s %10.5f      %-8d   %-6d   %s",row.protocol.c_str(),center+row.offset,row.from,row.to,row.name.c_str());
            else snprintf(text,sizeof(text),"%10.5f      %-6d   %s",center+row.offset,row.to,row.name.c_str());
            s.text(16,y,string(text).substr(0,static_cast<size_t>(w-18)),foreground,bg);
        }
        if(rows.empty()) s.text(4,play.y+3,m.nativeInput?"Waiting for decoded P25 calls":"No matching simulated entries",dim);
        if(radio && !m.nativeInput) s.text(4,play.y+3,"Live spectrum only / decoder not connected",dim);
        string summary=to_string(rows.size())+" entries / simulated audio "+(m.value("Mute")=="On"?"muted":"only");
        if(w>120) summary+=" / recording "+m.value("Recording")+" / hold "+m.value("Hold");
        s.text(3,play.y+play.h-2,m.nativeInput?(string("Native P25 / ")+(m.replayInput?"IQ replay":"RF input")+(m.trunkFollowing?" / trunk following":" / conventional")):radio?"RTL-SDR RF input / no decoded calls or audio":summary,dim);
        } else if(m.page==1) {
        x=13; control(s,m,10,x,events.y,w-2); control(s,m,11,x,events.y,w-2);
        for(int i=0;i<min(events.h-2,static_cast<int>(simulation.events.size()));++i) {
            const auto& event=simulation.events[static_cast<size_t>(i)];
            s.text(3,events.y+1+i,event.time,dim);
            s.text(13,events.y+1+i,event.text.substr(0,static_cast<size_t>(w-16)),event.state==1?accent:foreground);
        }
        }
        if(m.page==2) {
            s.text(3,play.y+1,"ALIAS",dim,background,true);
            s.text(w-27,play.y+1,"MUTE STATUS",dim,background,true);
            s.text(w-13,play.y+1,"PLAY",dim,background,true);
            int count=max(1,play.h-3);
            m.aliasSelected=clamp(m.aliasSelected,0,max(0,static_cast<int>(m.aliases.size())-1));
            int start=max(0,m.aliasSelected-count+1),index=0;
            for(const auto& [id,alias]:m.aliases) {
                (void)id;
                if(index>=start && index<start+count) {
                    int y=play.y+2+index-start;
                    int bg=index==m.aliasSelected?0x182e3b:background;
                    s.fill(1,y,w-2,foreground,bg);
                    if(index==m.aliasSelected)s.text(1,y,">",accent,bg,true);
                    s.text(3,y,alias.name.substr(0,static_cast<size_t>(w-32)),foreground,bg);
                    s.text(w-27,y,alias.listening?"Unmuted":"Muted",alias.listening?accent:gold,bg,true);
                    string button=alias.listening?"[Stop]":"[Play]";
                    s.text(w-13,y,button,alias.listening?accent:gold,bg,true);
                    aliasButtons.push_back(Hit{w-13,y,6,static_cast<size_t>(index)});
                }
                ++index;
            }
            if(m.aliases.empty())s.text(3,play.y+3,"No aliases. Add Talkgroup and Name in F9 Settings.",dim);
        }
        if(m.page==3 && m.profileSelectorOpen) {
            s.text(3,play.y+1,"MANUAL LISTENING PROFILES",accent,background,true);
            s.text(3,play.y+2,"Up/Down choose / Enter select / Esc back",dim);
            const auto& choices=m.settings[14].choices;
            int count=max(1,play.h-5),start=max(0,m.profileSelectorIndex-count+1);
            for(int i=start;i<min(static_cast<int>(choices.size()),start+count);++i) {
                int y=play.y+3+i-start,bg=i==m.profileSelectorIndex?0x182e3b:background;
                s.fill(1,y,w-2,foreground,bg);
                if(i==m.profileSelectorIndex)s.text(1,y,">",accent,bg,true);
                string line=choices[i]+(choices[i]==m.value("Profile")?"  [selected]":"");
                for(const auto& p:m.profiles)if(p.name==choices[i])line+=" / "+p.system+" / "+p.category;
                s.text(3,y,line.substr(0,static_cast<size_t>(w-6)),foreground,bg);
            }
            s.text(3,play.y+play.h-2,m.channelHint.substr(0,static_cast<size_t>(w-6)),dim);
        }
        if(m.page==3 && !m.profileSelectorOpen) {
            x=2;control(s,m,14,x,play.y+1,w-2);
            int split=w/2;
            const auto* profile=m.profile();
            if(profile) {
                string metadata="System: "+profile->system+" / "+profile->category+" / P25";
                s.text(3,play.y+2,metadata.substr(0,static_cast<size_t>(w-6)),dim);
                s.text(3,play.y+3,"SITES BY NAME",dim,background,true);
                s.text(split,play.y+3,"CONTROL FREQUENCIES / MHz",dim,background,true);
                const auto& sites=m.sites();m.siteSelected=clamp(m.siteSelected,0,static_cast<int>(sites.size())-1);
                int count=max(1,play.h-6),start=max(0,m.siteSelected-count+1);
                for(int i=start;i<min(static_cast<int>(sites.size()),start+count);++i) {
                    int y=play.y+4+i-start;int bg=i==m.siteSelected?0x182e3b:background;
                    s.fill(1,y,split-2,foreground,bg);
                    if(i==m.siteSelected)s.text(1,y,">",accent,bg,true);
                    s.text(3,y,sites[i].name.substr(0,static_cast<size_t>(split-5)),foreground,bg);
                    siteRows.push_back(Hit{1,y,split-2,static_cast<size_t>(i)});
                }
                const auto& site=sites[m.siteSelected];
                vector<pair<string,int>> details={
                    {"Control: "+(m.chosenControl().empty()?string("not chosen"):m.chosenControl()),accent},
                    {"Primary / backup: unspecified",dim},
                    {"Control candidates:",foreground}
                };
                for(size_t i=0;i<site.controls.size();i+=2)
                    details.push_back({site.controls[i]+(i+1<site.controls.size()?"  "+site.controls[i+1]:""),accent});
                if(!site.lastHeard.empty())details.push_back({"Last verified: "+site.lastHeard,gold});
                details.push_back({"Calibration: "+to_string(profile->calibrationSeconds)+"s / candidate",dim});
                details.push_back({"Tags (info): "+(profile->tags.empty()?string("not set"):profile->tags),dim});
                int y=play.y+4;
                for(const auto& [line,color]:details) {
                    if(y>=play.y+play.h-2)break;
                    s.text(split,y++,line.substr(0,static_cast<size_t>(w-split-2)),color);
                }
            } else {
                s.text(3,play.y+3,"Manual profiles / select with the highlighted Profile letter.",foreground);
                s.text(3,play.y+5,"Put editable .ini files in ~/.config/bsdr/profiles/",dim);
                s.text(3,play.y+6,"Or open one using: bsdr --profile /path/to/profile.ini",dim);
                s.text(3,play.y+8,"Profiles describe systems and sites; aliases name talkgroups.",dim);
            }
            s.text(3,play.y+play.h-2,m.channelHint.substr(0,static_cast<size_t>(w-6)),dim);
        }
        s.text(w-12,play.y+play.h-1," < "+to_string((m.page+1)%4+1)+"/4 > ",accent);
        string help=m.page==3?"Up/Down site  p Start/Cancel  e Profile  Left/Right page  q quit":m.page==2?"Up/Down select  Enter/Space Play/Stop  Left/Right page  q quit":"Left/Right page  Tab panel  e Profiles  q quit";
        if(m.editor) {
            const auto& e=*m.editor;
            help=e.error.empty()?"EDIT "+m.settings[e.setting].name+" / Enter apply / Esc cancel / arrows move or choose":e.error+" / Enter retry / Esc cancel";
        }
        s.text(1,h-1,help.substr(0,static_cast<size_t>(w-2)),m.editor?gold:dim);
        return s;
    }
    void output(const Surface& surface) {
        auto lines=surface.encoded(); string out="\033[?25l";
        bool resized=lastWidth!=surface.width || lastHeight!=surface.height;
        if(resized) out+="\033[2J";
        for(size_t y=0;y<lines.size();++y) if(resized || y>=previous.size() || previous[y]!=lines[y])
            out+="\033["+to_string(y+1)+";1H"+lines[y];
        if(cursorShown) out+="\033["+to_string(cursorY+1)+";"+to_string(cursorX+1)+"H\033[?25h";
        cout<<out<<flush; previous=std::move(lines); lastWidth=surface.width; lastHeight=surface.height;
    }
};

struct Terminal {
    termios saved{};
    Terminal() {
        if(tcgetattr(STDIN_FILENO,&saved)!=0) throw runtime_error("Run BSDR in an interactive terminal");
        termios raw=saved; cfmakeraw(&raw); raw.c_lflag|=ISIG;
        if(tcsetattr(STDIN_FILENO,TCSAFLUSH,&raw)!=0) throw runtime_error("Cannot configure terminal");
        cout<<"\033[?1049h\033[?7l\033[?25l\033[?1000h\033[?1006h"<<flush;
    }
    ~Terminal() {
        cout<<"\033[0m\033[?1006l\033[?1000l\033[?25h\033[?7h\033[?1049l"<<flush;
        tcsetattr(STDIN_FILENO,TCSAFLUSH,&saved);
    }
};

static string nextKey(string& buffer,bool expireEscape=false) {
    if(buffer.empty()) return "";
    if(buffer[0]=='\033') {
        if(buffer.size()==1) { if(!expireEscape) return ""; buffer.erase(0,1); return "escape"; }
        if(buffer[1]=='O') {
            if(buffer.size()<3) { if(expireEscape) buffer.clear(); return ""; }
            buffer.erase(0,3); return "ignored";
        }
        if(buffer[1]=='[' && buffer.size()>=3 && buffer[2]=='[') {
            // Legacy Linux F1-F5: consume the entire sequence so its final
            // letter cannot accidentally activate a setting mnemonic.
            if(buffer.size()<4) {if(expireEscape)buffer.clear();return "";}
            buffer.erase(0,4);return "ignored";
        }
        if(buffer[1]=='[') {
            size_t end=2;
            while(end<buffer.size() && !(buffer[end]>=0x40 && buffer[end]<=0x7e)) ++end;
            if(end==buffer.size()) { if(expireEscape) buffer.clear(); return ""; }
            string sequence=buffer.substr(0,end+1); buffer.erase(0,end+1);
            if(sequence.starts_with("\033[<")) return "mouse"+sequence.substr(3);
            if(sequence=="\033[20~") return "f9";
            if(sequence=="\033[21~") return "f10";
            if(sequence=="\033[23~") return "f11";
            if(sequence=="\033[A") return "up";
            if(sequence=="\033[B") return "down";
            if(sequence=="\033[C") return "right";
            if(sequence=="\033[D") return "left";
            if(sequence=="\033[H" || sequence=="\033[1~") return "home";
            if(sequence=="\033[F" || sequence=="\033[4~") return "end";
            if(sequence=="\033[3~") return "delete";
            if(sequence=="\033[Z") return "backtab";
            return "ignored";
        }
        buffer.erase(0,1); return "escape";
    }
    char c=buffer[0]; buffer.erase(0,1);
    if(c=='\r' || c=='\n') return "enter";
    if(c=='\t') return "tab";
    if(c==127 || c==8) return "backspace";
    return string(1,c);
}

static void selfTest() {
    IQSpectrum quiet;quiet.db.assign(1024,-35);quiet.frames=1;
    for(size_t i=500;i<510;++i)quiet.db[i]=-10;
    quiet.db[0]=50; // A single spur must not consume the display's range.
    SpectrumScale scale;scale.update(quiet,854.5625,1.536);
    assert(scale.level(-35)<=3 && scale.level(-10)>=18);
    assert(scale.top<10 && scale.level(50)==24);
    quiet.db.assign(1024,-75);++quiet.frames;
    scale.update(quiet,853.3,1.536); // A retune resets the old noise estimate.
    assert(scale.level(-75)<=3 && scale.level(-50)>=18);
    scale.reset();assert(scale.level(-20)==0);
    struct ReportedRateInput : RtlInput {
        bool available=true;
        ReportedRateInput():RtlInput("","","") {}
        bool fresh() const override {return available;}
        double spanMHz() const override {return 2.048;}
    } rateInput;
    Model rateModel;rateModel.nativeInput=true;
    View rateView;Simulation rateSimulation;
    rateView.render(rateModel,rateSimulation,100,24,&rateInput);
    assert(rateModel.detectedSampleRate=="2.048" && !rateModel.begin(3));
    rateInput.available=false;rateView.render(rateModel,rateSimulation,100,24,&rateInput);
    assert(rateModel.detectedSampleRate=="...");
    vector<ControlScore> scores={{"851.0"},{"852.0"},{"853.0"}};
    scores[0].anchor=100;scores[0].observe(99,100,0,101);assert(!scores[0].valid());
    scores[0].observe(101,3,1,102);scores[0].observe(101,3,1,102);assert(scores[0].observations==1);
    scores[0].observe(102,5,1,103);assert(bestControl(scores)==0);
    scores[1].anchor=100;scores[1].observe(101,5,0,102);scores[1].observe(102,8,0,103);assert(bestControl(scores)==1);
    scores[2].anchor=100;scores[2].observe(101,1,0,102);assert(bestControl(scores)==1);
    assert(!bestControl(vector<ControlScore>{{"854.0"}}));
    Model m;
    assert(m.settings[14].key=='e');
    assert(m.settings[0].key=='f' && m.settings[2].key=='s' && m.settings[3].key=='a');
    set<char> shortcuts;
    for(const auto& s:m.settings) assert(shortcuts.insert(s.key).second);
    assert(m.key("f10") && m.audioTestRequested);
    m.audioTestRequested=false;
    assert(m.key("f") && m.editor && !m.begin(1));
    assert(!m.key("f10") && !m.audioTestRequested);
    m.key("9"); m.key("9"); assert(!m.key("x"));
    assert(m.value("Frequency")=="853.50000");
    assert(!m.key("tab") && m.focus==0);
    m.key("."); assert(!m.key(".")); m.key("5");
    assert(m.commit() && m.value("Frequency")=="99.5");
    m.key("s"); m.key("-"); m.key("6"); m.key("0");
    assert(m.commit() && m.value("Squelch")=="-60");
    m.key("s"); m.key("1"); assert(!m.commit() && m.editor);
    m.key("escape"); assert(m.value("Squelch")=="-60");
    m.key("2"); m.key("v"); assert(!m.key(".") && !m.key("a"));
    m.key("1");m.key("0");m.key("1"); assert(!m.commit());
    m.key("escape"); assert(m.value("Volume")=="65");
    m.key("m");m.key("right"); assert(m.value("Mute")=="Off");
    assert(m.commit() && m.value("Mute")=="On");
    m.key("i");m.key("q"); assert(m.editor && m.editor->pending=="q"); m.key("escape");
    Simulation simulation; View view;
    for(auto [w,h]:vector<pair<int,int>>{{80,20},{80,24},{100,30},{180,40},{220,60}}) {
        for(int page=0;page<3;++page) {
        m.settingsOpen=page==2; m.page=page==2?0:page;
        auto rendered=view.render(m,simulation,w,h);
        assert(view.hits.size()==(page==0?10:page==1?6:15));
        if(page!=2) {
            assert(view.audioTestButton && view.navigation);
            assert(view.audioTestButton->x+view.audioTestButton->w<=view.navigation->x);
            assert(rendered.cells[view.navigation->x+2].text=="9");
            assert(rendered.cells[view.audioTestButton->x+2].text=="1" && rendered.cells[view.audioTestButton->x+3].text=="0");
            for(const auto& hit:view.hits) assert(hit.y!=0 || hit.x+hit.w<=view.audioTestButton->x);
        }
        for(size_t i=0;i<view.hits.size();++i) for(size_t j=i+1;j<view.hits.size();++j) {
            const auto& a=view.hits[i];const auto& b=view.hits[j];
            assert(a.y!=b.y || a.x+a.w<=b.x || b.x+b.w<=a.x);
        }
    }
    }
    m.settingsOpen=false; m.focus=1; m.page=1;
    assert(m.key("f9") && m.settingsOpen);
    assert(m.key("f") && m.settingsOpen && m.page==1 && m.focus==1);
    assert(!m.begin(6) && !m.key("f9")); m.key("escape");
    assert(m.settingsOpen && m.key("escape") && !m.settingsOpen);
    assert(m.page==1 && m.focus==1);
    assert(m.key("f9") && m.key("f9") && !m.settingsOpen);
    m.focus=1; m.page=0; m.begin(4); m.editor->pending=string(48,'x');m.editor->cursor=48;
    view.render(m,simulation,80,24);
    assert(view.cursorShown && view.cursorX<79);
    assert(m.commit());
    view.render(m,simulation,80,24);
    assert(view.hits.size()==10);
    assert(m.key("right") && m.page==1 && m.focus==1);
    assert(m.key("u") && m.editor);
    m.key("right"); assert(m.page==1 && m.editor->pending=="On");
    m.key("escape"); assert(m.value("Pause")=="Off");
    m.key("left"); assert(m.page==0);
    string keys="\033["; assert(nextKey(keys).empty()); keys+="A"; assert(nextKey(keys)=="up");
    keys="\033["; assert(nextKey(keys).empty()); keys+="20~"; assert(nextKey(keys)=="f9");
    keys="\033[20~"; assert(nextKey(keys)=="f9");
    keys="\033[";assert(nextKey(keys).empty());keys+="21~";assert(nextKey(keys)=="f10");
    keys="\033[21~";assert(nextKey(keys)=="f10");
    keys="\033[23~";assert(nextKey(keys)=="f11");
    for(const string sequence:{"\033[[A","\033[[B","\033[[C","\033[[D","\033[[E","\033OP","\033OQ","\033OR","\033OS","\033[11~","\033[12~","\033[13~","\033[14~","\033[15~","\033[17~","\033[18~","\033[19~"}) {
        keys=sequence; assert(nextKey(keys)=="ignored" && keys.empty());
    }
    for(int f=1;f<=8;++f) assert(!m.key("f"+to_string(f)));
    keys="\033"; assert(nextKey(keys).empty()); assert(nextKey(keys,true)=="escape");
    // Bin-centered complex tone verifies FFT direction, frequency centering,
    // scaling, and ring alignment across fragmented/odd reads.
    IQSpectrum iq;
    vector<unsigned char> tone((IQSpectrum::count*3+1)*2+1);
    for(size_t i=0;i<tone.size()/2;++i) {
        double phase=2*std::numbers::pi*128*i/IQSpectrum::count;
        tone[i*2]=static_cast<unsigned char>(lround(127.5+100*cos(phase)));
        tone[i*2+1]=static_cast<unsigned char>(lround(127.5+100*sin(phase)));
    }
    iq.append(tone.data(),17);iq.append(tone.data()+17,tone.size()-17);
    assert(iq.transform());
    auto peak=static_cast<size_t>(max_element(iq.db.begin(),iq.db.end())-iq.db.begin());
    assert(peak==IQSpectrum::count/2+128);
    assert(iq.db[peak]>-3 && iq.db[peak]<-1);
    m.nativeInput=true; m.editor.reset(); m.settingsOpen=false;
    assert(m.key("p") && m.decoderToggleRequested);m.decoderToggleRequested=false;
    assert(m.begin(0) && !m.key("p") && !m.decoderToggleRequested);m.key("escape");
    for(const string state:{"Starting","Running","Stopping","Stopped","Failed"}) {
        m.decoderState=state;auto screen=view.render(m,simulation,80,20);
        assert(view.decoderButton && view.audioTestButton);
        assert(view.decoderButton->x>=28);
        assert(view.decoderButton->x+view.decoderButton->w<=view.audioTestButton->x);
    }
    m.nativeInput=false;m.liveInput=true;
    assert(!m.begin(2) && !m.begin(8));
    m.aliases={{109,{"Seattle Fire",true}},{205,{"Seattle Police",false}}};
    m.focus=1;m.page=2;
    assert(m.key("enter") && !m.aliases[109].listening && !m.aliasPreferences[109]);
    assert(m.key("f9") && m.settingsOpen);
    auto unchanged=m.aliasPreferences;assert(!m.key("enter") && m.aliasPreferences==unchanged);
    assert(m.key("escape") && !m.settingsOpen);
    assert(m.key("down") && m.aliasSelected==1);
    assert(m.key(" ") && m.aliases[205].listening && m.aliasPreferences[205]);
    assert(m.key("right") && m.page==3 && m.key("left") && m.page==2);
    auto aliasScreen=view.render(m,simulation,80,20);
    assert(view.aliasButtons.size()==2 && view.hits.size()==4);
    assert(m.begin(0));auto prefs=m.aliasPreferences;
    assert(!m.key(" ") && m.aliasPreferences==prefs); // number editor does not trigger alias actions
    m.key("escape");
    cout<<"BSDR model/layout/input self-test passed\n";
}

int main(int argc,char** argv) {
    int fps=30,p25Phase=0;
    bool live=false,decode=false,trunk=true,replay=false,loop=false;
    string input,groups,aliasFile,p25System,profileFile;
    string device="0";
    for(int i=1;i<argc;++i) {
        string arg=argv[i];
        if(arg=="--rtl") {live=true;decode=false;continue;}
        if(arg=="--decode") {live=true;decode=true;continue;}
        if(arg=="--demo") {live=false;decode=false;continue;}
        if(arg=="--conventional") {trunk=false;continue;}
        if(arg=="--replay" && i+1<argc) {input=argv[++i];decode=live=replay=true;trunk=false;continue;}
        if(arg=="--loop") {loop=true;continue;}
        if(arg=="--p25-system" && i+1<argc) {
            p25System=argv[++i];
            if(p25System.size()!=11 || !all_of(p25System.begin(),p25System.end(),[](unsigned char c){return isxdigit(c);})) {
                cerr<<"--p25-system requires 11 hex digits: WACN(5)+SYSID(3)+NAC(3)\n";return 2;
            }
            continue;
        }
        if(arg=="--p25-phase" && i+1<argc) {
            string value=argv[++i];
            if(value!="auto" && value!="1" && value!="2") {cerr<<"--p25-phase requires auto, 1 or 2\n";return 2;}
            p25Phase=value=="auto"?0:value=="1"?1:2;continue;
        }
        if(arg=="--input" && i+1<argc) {input=argv[++i];continue;}
        if(arg=="--profile" && i+1<argc) {profileFile=argv[++i];continue;}
        if(arg=="--groups" && i+1<argc) {groups=argv[++i];continue;}
        if(arg=="--aliases" && i+1<argc) {aliasFile=argv[++i];continue;}
        if(arg=="--device" && i+1<argc) {device=argv[++i];continue;}
        if(arg=="--fps" && i+1<argc) {
            string value=argv[++i];
            try {
                size_t end=0; fps=stoi(value,&end);
                if(end!=value.size() || fps<1 || fps>60) throw invalid_argument("fps");
            } catch(...) { cerr<<"--fps requires an integer from 1 to 60\n"; return 2; }
            continue;
        }
        if(arg=="--self-test") { selfTest(); return 0; }
        if(arg=="--help" || arg=="--version") {
            cout<<"BSDR beta 0.2 - terminal SDR receiver\n"
                <<"--decode: native P25, initially stopped; p starts/stops; --conventional: fixed channel\n"
                <<"--demo: simulated UI; --input FILE: audio replay; --replay IQ_JSON [--loop]\n"
                <<"--p25-system HEX11: optional manual WACN+SYSID+NAC for direct Phase 2 input\n"
                <<"--p25-phase auto|1|2: combined trunking (default), or direct carrier phase\n"
                <<"--profile INI: preview a manual P25 listening profile on Profile Setup\n"
                <<"--groups CSV: native talkgroup policy; --aliases TSV: BSDR talkgroup names\n"
                <<"--fps N: spectrum refresh target, 1-60 (default 30)\n"
                <<"--rtl: spectrum-only capture; --device INDEX (native) or INDEX_OR_SERIAL (--rtl)\n"
                <<"F9: full-screen Settings; F10: Audio Test; p: decoder start/stop; Esc: cancel edit or return\n"
                <<"Tab/Shift+Tab or 1/2: panel; Left/Right: page; highlighted letter: edit\n"
                <<"Enter: apply; Esc: cancel; arrows: cursor/choice/row; q: quit\n"
                <<"Live mode requires receiver hardware or a replay file.\n";
            return 0;
        }
        cerr<<"Unknown option: "<<arg<<"\n"; return 2;
    }
    try {
        Model model; Simulation simulation; View view; view.fps=fps;
        // Installed examples are previews, never implicitly selected or tuned.
        if(decode || !profileFile.empty()) {
            string home=getenv("HOME")?getenv("HOME"):".";
            auto configHome=std::filesystem::path(getenv("XDG_CONFIG_HOME")?getenv("XDG_CONFIG_HOME"):home+"/.config");
            auto dataHome=std::filesystem::path(getenv("XDG_DATA_HOME")?getenv("XDG_DATA_HOME"):home+"/.local/share");
            map<string,ManualProfile> found;
            for(const auto& dir:{dataHome/"bsdr/profiles",configHome/"bsdr/profiles"}) {
                if(!std::filesystem::exists(dir))continue;
                vector<std::filesystem::path> files;
                for(const auto& entry:std::filesystem::directory_iterator(dir))if(entry.is_regular_file() && entry.path().extension()==".ini")files.push_back(entry.path());
                sort(files.begin(),files.end());
                set<string> names;
                for(const auto& file:files) {
                    auto p=readManualProfile(file);
                    if(p.name=="None" || !names.insert(p.name).second)throw runtime_error("Duplicate or reserved profile name: "+p.name);
                    found[p.name]=std::move(p);
                }
            }
            string chosen;
            if(!profileFile.empty()) {auto p=readManualProfile(profileFile);chosen=p.name;if(chosen=="None")throw runtime_error("Reserved profile name: None");found[p.name]=std::move(p);}
            for(auto& [name,p]:found) {model.settings[14].choices.push_back(name);model.profiles.push_back(std::move(p));}
            if(!chosen.empty()) {model.settings[14].value=chosen;model.page=3;}
        }
        std::filesystem::path configPath;
        std::filesystem::path controlsPath;
        auto saveControls=[&] {
            if(controlsPath.empty())return;
            std::filesystem::create_directories(controlsPath.parent_path());
            auto tmp=controlsPath;tmp+=".tmp";std::ofstream out(tmp);
            for(const auto& [key,f]:model.controlChoices)out<<key<<'\t'<<f<<'\n';
            out.close();if(!out)throw runtime_error("Cannot save learned controls: "+tmp.string());
            std::filesystem::rename(tmp,controlsPath);
        };
        auto saveSettings=[&] {
            if(configPath.empty()) return;
            std::filesystem::create_directories(configPath.parent_path());
            auto tmp=configPath;tmp+=".tmp";
            std::ofstream out(tmp);
            for(const auto& setting:model.settings) out<<setting.name<<'\t'<<setting.value<<'\n';
            if(model.profile() && model.selectedSite())out<<"Profile site\t"<<model.profile()->name<<'\t'<<model.selectedSite()->name<<'\n';
            out.close();if(out) std::filesystem::rename(tmp,configPath);
        };
        unique_ptr<RtlInput> radio;
#ifdef BSDR_NATIVE
        NativeReceiver* decoder=nullptr;
        AudioTest audioTest;
#endif
        if(decode) {
#ifdef BSDR_NATIVE
            model.liveInput=true; model.nativeInput=true;model.replayInput=replay;model.trunkFollowing=trunk;
            model.settings[0].value="";model.settings[12].value="";model.page=3; model.settings[3].value="1.536";
            model.settings[1].value="28";model.settings[1].decimal=false;model.settings[1].maximum=49;
            string configHome=getenv("XDG_CONFIG_HOME")?getenv("XDG_CONFIG_HOME"):string(getenv("HOME"))+"/.config";
            configPath=std::filesystem::path(configHome)/"bsdr/settings.tsv";
            std::ifstream saved(configPath); string line,savedSiteProfile,savedSiteName;
            while(std::getline(saved,line)) {
                if(line.starts_with("Profile site\t") && line.size()<=1024) {
                    auto split=line.find('\t',13);
                    if(split!=string::npos) {savedSiteProfile=line.substr(13,split-13);savedSiteName=line.substr(split+1);}
                    continue;
                }
                auto tab=line.find('\t');if(tab==string::npos || line.size()>100) continue;
                for(size_t i=0;i<model.settings.size();++i) {
                    auto& item=model.settings[i];string value=line.substr(tab+1);
                    if(item.name!=line.substr(0,tab) || i==3 || i==8 || i==9 || (i==14 && !profileFile.empty())) continue;
                    if(item.kind==Kind::Choice && find(item.choices.begin(),item.choices.end(),value)==item.choices.end()) continue;
                    model.editor=Editor{i,value.size(),value,"",false};model.commit();model.editor.reset();
                }
            }
            controlsPath=configPath.parent_path()/"control-channels.tsv";
            std::ifstream controls(controlsPath);
            while(std::getline(controls,line)) {
                auto split=line.rfind('\t');if(split==string::npos || line.size()>4096)continue;
                auto frequency=line.substr(split+1);
                try {profileFrequency(frequency);model.controlChoices[line.substr(0,split)]=frequency;}catch(...){}
            }
            // Restore the chosen site only within its own profile.
            if(const auto* p=model.profile();p && p->name==savedSiteProfile) {
                for(size_t i=0;i<p->sites.size();++i)if(p->sites[i].name==savedSiteName)model.siteSelected=static_cast<int>(i);
            }
            // An unrelated profile's global Frequency is never a learned site control.
            if(model.profile())model.settings[0].value=model.chosenControl();
            simulation.rows.clear();simulation.events.clear();
            NativeConfig config;config.device=device;config.input=input;config.groups=groups;config.trunk=trunk;config.signalHandler=stop;
            config.replay=replay;config.loop=loop;config.p25Phase=p25Phase;config.p25System=p25System;
            config.frequency=model.value("Frequency");config.gain=model.value("Gain");config.squelch=model.value("Squelch");
            config.volume=stoi(model.value("Volume"));config.muted=model.value("Mute")=="On";
            const char* stateHome=getenv("XDG_STATE_HOME");
            string home=getenv("HOME")?getenv("HOME"):".";
            auto stateDir=std::filesystem::path(stateHome?stateHome:home+"/.local/state")/"bsdr";
            std::filesystem::create_directories(stateDir/"recordings");
            config.recordings=(stateDir/"recordings").string();
            config.frameLog=(stateDir/"frames.log").string();
            int log=open((stateDir/"decoder.log").c_str(),O_WRONLY|O_CREAT|O_APPEND,0600);
            if(log>=0) {dup2(log,STDERR_FILENO);close(log);}
            radio=make_unique<NativeReceiver>(config); decoder=static_cast<NativeReceiver*>(radio.get());
            simulation.log("Native P25 ready / p Start to begin receiving",2);
#else
            throw runtime_error("Native decoder is not linked. Build with beta/native/build.sh");
#endif
        } else if(live) {
            model.liveInput=true;simulation.rows.clear();simulation.events.clear();
            simulation.log("RTL-SDR input enabled; waiting for USB IQ. No decoder/audio yet.",2);
            const char* command=getenv("BSDR_RTL_SDR");
            const char* log=getenv("BSDR_RTL_LOG");
            radio=make_unique<RtlInput>(command?command:"rtl_sdr",device,log?log:"/tmp/bsdr-rtl.log");
        }
        if(aliasFile.empty() && !configPath.empty()) aliasFile=(configPath.parent_path()/"aliases.tsv").string();
        auto& aliases=model.aliases;
        if(!aliasFile.empty()) {
            std::ifstream source(aliasFile);string line;
            while(std::getline(source,line)) {
                auto split=line.find('\t');if(split==string::npos) continue;
                try {aliases[stoi(line.substr(0,split))].name=line.substr(split+1);} catch(...) {}
            }
        }
        auto saveAliases=[&] {
            if(aliasFile.empty()) return;
            auto path=std::filesystem::path(aliasFile);
            if(!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
            auto tmp=path;tmp+=".tmp";
            std::ofstream out(tmp);
            for(const auto& [id,alias]:aliases) out<<id<<'\t'<<alias.name<<'\n';
            out.close();if(out) std::filesystem::rename(tmp,path);
        };
        if(aliases.contains(model.talkgroup())) model.settings[13].value=aliases[model.talkgroup()].name;
        auto listeningPath=std::filesystem::path(aliasFile);listeningPath+=".listening.tsv";
        if(!aliasFile.empty()) {
            std::ifstream in(listeningPath);int id,listen;
            while(in>>id>>listen) if(id>0 && id<=65535 && (listen==0 || listen==1)) {
                model.aliasPreferences[id]=listen!=0;
                if(aliases.contains(id))aliases[id].listening=listen!=0;
            }
        }
        auto savedPreferences=model.aliasPreferences;
        auto saveListening=[&] {
            if(aliasFile.empty())return;
            if(!listeningPath.parent_path().empty())std::filesystem::create_directories(listeningPath.parent_path());
            auto tmp=listeningPath;tmp+=".tmp";std::ofstream out(tmp);
            for(auto [id,listen]:model.aliasPreferences)out<<id<<'\t'<<listen<<'\n';
            out.close();if(out)std::filesystem::rename(tmp,listeningPath);
        };
#ifdef BSDR_NATIVE
        string calibrationKey,calibrationSite;
        unsigned appliedSession=0;
        map<int,bool> appliedPreferences;
#endif
        Terminal terminal;
        signal(SIGINT,stop);signal(SIGTERM,stop);signal(SIGHUP,stop);
        auto nextTick=Clock::now()+chrono::milliseconds(1300);
        auto framePeriod=chrono::microseconds(1000000/fps);
        auto nextFrame=Clock::now();
        auto lastInput=Clock::now(); string buffer;
        auto audioStatusUntil=Clock::time_point{};
        while(!stopped) {
            if(savedPreferences!=model.aliasPreferences) {saveListening();savedPreferences=model.aliasPreferences;}
            if(model.profileSelectionChanged) {model.profileSelectionChanged=false;saveSettings();}
            if(model.profileLoadRequested) {
                model.profileLoadRequested=false;
                const auto& sites=model.sites();
                if(model.nativeInput && model.decoderState!="Stopped")model.channelHint="Stop the decoder with p before loading a site";
                else if(sites.empty())model.channelHint="Choose a manual profile first";
                else {
                    const auto& site=sites[clamp(model.siteSelected,0,static_cast<int>(sites.size())-1)];
                    auto chosen=model.chosenControl();
                    if(chosen.empty()) {
                        model.settings[0].value="";saveSettings();
                        model.channelHint="No saved control / p Start scans all candidates";
                    } else {
#ifdef BSDR_NATIVE
                        string error=decoder?decoder->apply("Frequency",chosen,0):"";
                        if(!error.empty())model.channelHint=error;
                        else
#endif
                        {
                            model.settings[0].value=chosen;saveSettings();
                            model.channelHint="Loaded "+site.name+" / "+chosen+" MHz / p Start";
                        }
                    }
                }
            }
#ifdef BSDR_NATIVE
            if(decoder && decoder->session()!=appliedSession) {
                appliedSession=decoder->session();appliedPreferences.clear();
            }
            if(decoder)for(auto [id,listen]:model.aliasPreferences) {
                if((!appliedPreferences.contains(id) || appliedPreferences[id]!=listen) && decoder->listen(id,listen))
                    appliedPreferences[id]=listen;
            }
            if(decoder)if(auto result=decoder->takeCalibrationResult()) {
                for(const auto& score:decoder->controlScores())simulation.log("Calibration "+score.frequency+" MHz / "+to_string(score.observations)+" valid observations / "+to_string(score.good)+" good / "+to_string(score.bad)+" bad",2);
                if(result->empty()) {
                    model.channelHint="Calibration failed / no valid P25 control found / p retry";
                    model.settings[0].value="";saveSettings();
                    simulation.log(model.channelHint,4);
                } else {
                    model.controlChoices[calibrationKey]=*result;saveControls();
                    model.settings[0].value=*result;saveSettings();
                    model.channelHint="Calibrated "+calibrationSite+" / "+*result+" MHz";
                    simulation.log(model.channelHint,2);
                    decoder->toggle(*result,model.value("Gain"),model.value("Squelch"),stoi(model.value("Volume")),model.value("Mute")=="On");
                }
                calibrationKey.clear();calibrationSite.clear();
            }
            if(model.decoderToggleRequested) {
                model.decoderToggleRequested=false;
                if(decoder && decoder->calibrating()) {
                    decoder->cancelCalibration();model.channelHint="Calibration cancelled / no control saved";
                } else if(decoder && decoder->decoderState()!="Stopped" && decoder->decoderState()!="Failed") {
                    decoder->toggle(model.value("Frequency"),model.value("Gain"),model.value("Squelch"),stoi(model.value("Volume")),model.value("Mute")=="On");
                } else if(decoder && input.empty() && model.profile() && model.selectedSite()) {
                    const auto* profile=model.profile();const auto* site=model.selectedSite();
                    auto chosen=model.chosenControl();model.settings[0].value=chosen;saveSettings();
                    if(chosen.empty()) {
                        calibrationKey=controlChoiceKey(*profile,*site);calibrationSite=site->name;
                        if(decoder->beginCalibration(site->controls,profile->calibrationSeconds,model.value("Gain"),model.value("Squelch"))) {
                            model.page=3;model.focus=1;model.channelHint="Control calibration / "+to_string(profile->calibrationSeconds)+"s per candidate / p Cancel";
                            simulation.log("Calibrating "+profile->system+" / "+site->name,2);
                        }
                    } else {
                        saveSettings();
                        decoder->toggle(chosen,model.value("Gain"),model.value("Squelch"),stoi(model.value("Volume")),model.value("Mute")=="On");
                    }
                } else if(decoder && input.empty() && model.value("Frequency").empty()) {
                    model.page=3;model.focus=1;model.channelHint="No frequency configured / select a profile and site";
                } else if(decoder && decoder->toggle(model.value("Frequency"),model.value("Gain"),model.value("Squelch"),stoi(model.value("Volume")),model.value("Mute")=="On")) {
                    simulation.log("Decoder: "+decoder->decoderState(),2);
                    model.audioTestStatus.clear();
                }
            }
            if(decoder)model.decoderState=decoder->decoderState();
#endif
            if(model.audioTestRequested) {
                model.audioTestRequested=false;
#ifdef BSDR_NATIVE
                if(audioTest.start(stoi(model.value("Volume")),model.value("Mute")=="On")) model.audioTestStatus="Audio Test: playing two short tones";
#else
                model.audioTestStatus="Audio Test requires the native BSDR build";
#endif
                audioStatusUntil=Clock::now()+chrono::seconds(8);
            }
#ifdef BSDR_NATIVE
            model.audioTestActive=audioTest.active();
            if(auto result=audioTest.takeResult();!result.empty()) {
                model.audioTestStatus=result;audioStatusUntil=Clock::now()+chrono::seconds(8);
                if(model.value("Pause")=="Off") simulation.log(result,0);
            }
#endif
            if(Clock::now()>audioStatusUntil && !model.audioTestActive) model.audioTestStatus.clear();
            if(model.nativeInput) {signal(SIGINT,stop);signal(SIGTERM,stop);signal(SIGHUP,stop);}
            if(radio) {
                string previous=radio->message;
                radio->update(model.value("Frequency"),model.value("Sample rate"),model.value("Gain"));
                if(previous!=radio->message && model.value("Pause")=="Off") simulation.log(radio->message,2);
                while(simulation.events.size()>static_cast<size_t>(stoi(model.value("Limit")))) simulation.events.pop_back();
            }
            winsize dimensions{}; ioctl(STDOUT_FILENO,TIOCGWINSZ,&dimensions);
            int w=clamp(static_cast<int>(dimensions.ws_col),1,1000),h=clamp(static_cast<int>(dimensions.ws_row),1,300);
            if(Clock::now()>=nextFrame) {
                if(radio) radio->process();
#ifdef BSDR_NATIVE
                if(decoder) {
                    vector<Row> rows;
                    double center=decoder->frequencyMHz()>0?decoder->frequencyMHz():model.frequencyMHz();
                    for(const auto& call:decoder->calls) {
                        string name=aliases.contains(call.target)?aliases[call.target].name:call.name;
                        rows.push_back({name,call.frequency>0?call.frequency-center:0,call.source,call.target,call.state,call.protocol});
                    }
                    string change;
                    for(const auto& row:rows) change+=row.name+":"+to_string(row.state)+";";
                    static string lastCalls,lastNotice;
                    if(change!=lastCalls && model.value("Pause")=="Off") {
                        for(const auto& row:rows) simulation.log(row.name+" / "+states[row.state].name,row.state);
                        lastCalls=change;
                    }
                    if(decoder->notice!=lastNotice && !decoder->notice.empty() && model.value("Pause")=="Off") simulation.log(decoder->notice,0);
                    lastNotice=decoder->notice;simulation.rows=std::move(rows);
                }
#endif
                view.output(view.render(model,simulation,w,h,radio.get()));
                nextFrame+=framePeriod;
                if(nextFrame<Clock::now()) nextFrame=Clock::now()+framePeriod;
            }
            pollfd fd{STDIN_FILENO,POLLIN,0};
            int wait=clamp(static_cast<int>(chrono::duration_cast<chrono::milliseconds>(nextFrame-Clock::now()).count())+1,1,40);
            int result=poll(&fd,1,wait);
            if(result>0 && (fd.revents&(POLLHUP|POLLERR|POLLNVAL))) break;
            if(result>0 && (fd.revents&POLLIN)) {
                char data[256]; ssize_t count=read(STDIN_FILENO,data,sizeof(data));
                if(count<=0) break;
                buffer.append(data,static_cast<size_t>(count)); lastInput=Clock::now();
            }
            while(!buffer.empty()) {
                auto key=nextKey(buffer,Clock::now()-lastInput>chrono::milliseconds(40));
                if(key.empty()) break;
                if(key=="q" && !model.editor) { stopped=1; break; }
                if(key.starts_with("mouse")) {
                    int button=0,x=0,y=0;char action=0;
                    if(sscanf(key.c_str(),"mouse%d;%d;%d%c",&button,&x,&y,&action)==4 && button==0 && action=='M' && !model.editor) {
                        --x;--y;
                        if(view.decoderButton && y==view.decoderButton->y && x>=view.decoderButton->x && x<view.decoderButton->x+view.decoderButton->w) {model.key("p");continue;}
                        if(view.audioTestButton && y==view.audioTestButton->y && x>=view.audioTestButton->x && x<view.audioTestButton->x+view.audioTestButton->w) {model.key("f10");continue;}
                        if(view.navigation && y==view.navigation->y && x>=view.navigation->x && x<view.navigation->x+view.navigation->w) {model.key("f9");continue;}
                        bool siteClicked=false;
                        for(const auto& hit:view.siteRows)if(y==hit.y && x>=hit.x && x<hit.x+hit.w) {
                            model.previewSite(static_cast<int>(hit.setting));model.focus=1;siteClicked=true;break;
                        }
                        if(siteClicked)continue;
                        bool aliasClicked=false;
                        for(const auto& hit:view.aliasButtons)if(y==hit.y && x>=hit.x && x<hit.x+hit.w) {
                            model.focus=1;model.aliasSelected=static_cast<int>(hit.setting);model.key("enter");aliasClicked=true;break;
                        }
                        if(aliasClicked)continue;
                        for(int i=0;i<2 && !model.settingsOpen;++i) if(y>=view.panels[i].y && y<view.panels[i].y+view.panels[i].h) model.focus=i;
                        for(const auto& hit:view.hits) if(y==hit.y && x>=hit.x && x<hit.x+hit.w) {model.begin(hit.setting);break;}
                    }
                } else {
                    optional<size_t> editing=model.editor?optional<size_t>(model.editor->setting):nullopt;
                    string previousValue=editing?model.settings[*editing].value:"";
                    model.key(key);
                    if(editing && !model.editor && key=="enter") {
                        const auto& s=model.settings[*editing];
#ifdef BSDR_NATIVE
                        if(decoder && s.value!=previousValue) {
                            uint32_t tg=0;
                            // Hold follows the selected displayed talkgroup; use the current call when unambiguous.
                            vector<const Row*> visible;
                            for(const auto& row:simulation.rows) {
                                string name=row.name,filter=model.value("Filter");
                                transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return tolower(c);});
                                transform(filter.begin(),filter.end(),filter.begin(),[](unsigned char c){return tolower(c);});
                                if(name.find(filter)!=string::npos) visible.push_back(&row);
                            }
                            stable_sort(visible.begin(),visible.end(),[&](const Row* a,const Row* b){
                                if(model.value("Sort")=="Status") return string(states[a->state].name)<states[b->state].name;
                                if(model.value("Sort")=="Frequency") return a->offset<b->offset;
                                return a->name<b->name;
                            });
                            if(!visible.empty()) tg=visible[clamp(model.selected,0,static_cast<int>(visible.size())-1)]->to;
                            string error=decoder->apply(s.name,s.value,tg);
                            if(!error.empty()) {model.settings[*editing].value=previousValue;simulation.log(error,4);continue;}
                        }
#endif
                        if(s.name=="Talkgroup") {
                            int id=stoi(s.value);model.settings[13].value=aliases.contains(id)?aliases[id].name:"";
                        } else if(s.name=="Name") {
                            int id=model.talkgroup();
                            if(s.value.empty()) aliases.erase(id);
                            else {aliases[id].name=s.value;if(model.aliasPreferences.contains(id))aliases[id].listening=model.aliasPreferences[id];}
                            saveAliases();
                        }
                        if(s.name=="Frequency" && model.profile() && model.selectedSite()) {
                            const auto* site=model.selectedSite();
                            if(find(site->controls.begin(),site->controls.end(),s.value)!=site->controls.end()) {
                                model.controlChoices[controlChoiceKey(*model.profile(),*site)]=s.value;saveControls();
                            }
                        }
                        saveSettings();
                        simulation.log(string(radio?"Setting requested: ":"SIM setting applied: ")+s.name+" = "+s.value,0);
                        if(radio && !model.nativeInput && (*editing==0 || *editing==1 || *editing==3)) radio->restart();
                    }
                }
            }
            if(Clock::now()>=nextTick) {
                if(!radio) simulation.advance(model);
                nextTick=Clock::now()+chrono::milliseconds(1300);
            }
        }
    } catch(const exception& e) { cerr<<"BSDR: "<<e.what()<<"\n";return 1; }
}
