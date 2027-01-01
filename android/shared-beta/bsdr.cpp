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
#include <iomanip>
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
#include "profile_workflow.hpp"
#include "demo_spectrum.hpp"
#include "control_calibration.hpp"
#ifdef BSDR_NATIVE
#include "native/receiver.hpp"
#ifndef BSDR_ANDROID
#include "native/multi/receiver.hpp"
#endif
#include "native/audio_test.hpp"
#endif
#include <filesystem>
#include <fstream>
#include <map>

#include "adaptive_refresh.hpp"
#include "native/capture_rate.hpp"
using namespace std;
using Clock = chrono::steady_clock;
static void androidFeedback(const char* kind,int count=1){
#ifdef BSDR_ANDROID
    if(count>0)cout<<"\033]777;haptic;"<<kind<<';'<<min(count,4)<<'\007'<<flush;
#else
    (void)kind;(void)count;
#endif
}
static int volumeNotches(int before,int after){return after>=before?after/5-before/5:(before+4)/5-(after+4)/5;}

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
        {4,"Profile","None","",Kind::Choice,0,0,false,false,{"None"}},
        {-1,"Calibration time","8","s",Kind::Number,1,60,false,false,{}},
        {-1,"Panel order","1243","",Kind::Number,1234,4321,false,false,{}}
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

struct AliasEntry { string name; bool listening=false; };

struct Editor { size_t setting, cursor; string pending, error; bool replace = true; };
struct Model {
    vector<Setting> settings = defaults();
    optional<Editor> editor;
    bool auxiliaryPanelOpen=false;
    int focus=0, page=0, selected=0, callScroll=0;
    int singleMode=0;
    bool offline=false,demoVisible=false,demoActive=false,demoRequested=false;
    bool demoVisibilityRequested=false;
    // Demo is a virtual entry after None, never a saved RF profile or site.
    bool demoHighlighted() const {return demoVisible && profileSelectorIndex==1;}
    int profileChoice() const {return profileSelectorIndex-(demoVisible && profileSelectorIndex>0?1:0);}

    bool liveInput=false, nativeInput=false, settingsOpen=false, replayInput=false, trunkFollowing=true;
    bool audioTestRequested=false,audioTestActive=false,decoderToggleRequested=false;
    bool audioAccessDialog=false,audioAccessSelected=false,audioAccessRequested=false;
    string audioAccessAction,audioAccessCard;
    bool recalibrateRequested=false,recalibrationPending=false;
    bool calibrationTimeOverride=false;
    int calibrationSeconds() const {
        return calibrationTimeOverride?stoi(value("Calibration time")):(profile()?profile()->calibrationSeconds:8);
    }
    bool inSettings(size_t index) const {if(singleMode)return index==1 || index==2;return index==12 || index==13 || index==15 || (!touchDashboard && index==16) || (touchDashboard && (index==1 || index==2 || index==10 || index==11));}
    string decoderState="Stopped";
    static constexpr double defaultAutoMsps=1.536;
    string detectedSampleRate="...";
    string autoRateLabel() const {
        if(!touchDashboard || replayInput || settings[3].value!="Auto" || (editor && editor->setting==3))return "";
        char fallback[24];
        snprintf(fallback,sizeof fallback,"%.3f",defaultAutoMsps);
        const string rate=nativeInput && detectedSampleRate!="..."?detectedSampleRate:string(fallback);
        return " Sample rate: "+rate+" Msps (auto) ";
    }
    ProfileWizard wizard;
    bool importLegacy=false,multiMode=false,externalInput=false;
    int volumeDelta=0;optional<int> volumeTarget;bool muteToggleRequested=false;
    string receptionStatus;
    bool configurationBusy() const {return nativeInput && (recalibrationPending || (decoderState!="Stopped" && decoderState!="Failed"));}
    map<int,AliasEntry> aliases;
    map<int,bool> aliasPreferences;
    map<int,bool> aliasPolicy;
    bool policyAvailable=false;
    string visiblePageOrder() const {if(touchDashboard)return "2";auto order=value("Panel order");if(combinedListening)order.erase(remove(order.begin(),order.end(),'4'),order.end());return order;}
    int pagePosition() const {return static_cast<int>(visiblePageOrder().find(combinedListening && page==2?'2':"2341"[page]));}
    void turnPage(int direction) {
        auto order=visiblePageOrder();int count=static_cast<int>(order.size());int pos=(pagePosition()+direction+count)%count;
        page=static_cast<int>(string("2341").find(order[pos]));focus=1;aliasFocus=false;
    }
    bool touchDashboard=false;
    bool wizardPaused=false,wizardFromPicker=false;
    bool headerEditing() const {
        return touchDashboard && !settingsOpen && editor &&
            (editor->setting==4 || editor->setting==5 || editor->setting==9);
    }
    int touchEditorMode() const {if(wizard.active)return (wizardPaused || wizard.selectingSite)?-1:wizard.field;if(profileSelectorOpen && !settingsOpen)return -3;if(editor){auto index=editor->setting;if(touchDashboard){if(settings[index].kind==Kind::Choice)return 10;if(settings[index].kind==Kind::Text)return 0;if(settings[index].kind==Kind::Number)return index==1?7:index==2?8:9;}if(!settingsOpen && index<=2)return index==0?9:static_cast<int>(index)+6;}return -2;}

    bool combinedListening=false,aliasFocus=false,recordingToggleRequested=false;
    bool eventsExpanded=false;
    static constexpr array<int,10> touchSettings{1,2,-2,-3,15,-1,12,13,10,11};
    int aliasSelected=0,siteSelected=0,eventScroll=0,settingsMenuScroll=0;
    string channelHint="Select a profile/site / Enter Start calibrates if no control is saved";
    vector<ManualProfile> profiles;
    map<string,string> controlChoices,controlNotes;
    string groupPolicy;
    int infoKind=0,infoScroll=0,infoSite=0,infoReturnPage=3;
    string infoProfile;
    const SiteReference* selectedSite() const {
        const auto& list=sites();return list.empty()?nullptr:&list[clamp(siteSelected,0,static_cast<int>(list.size())-1)];
    }
    string controlFor(const ManualProfile& p,const SiteReference& site) const {
        auto key=controlChoiceKey(p,site);
        auto it=controlChoices.find(key);auto note=controlNotes.find(key);
        if(it!=controlChoices.end() && note!=controlNotes.end() && note->second==it->second+"\trecalibrated" &&
           find(site.controls.begin(),site.controls.end(),it->second)!=site.controls.end())return it->second;
        if(!site.start.empty())return site.start;
        if(it!=controlChoices.end() && find(site.controls.begin(),site.controls.end(),it->second)!=site.controls.end())return it->second;
        return "";
    }
    string chosenControl() const {
        const auto* p=profile();const auto* site=selectedSite();return p && site?controlFor(*p,*site):"";
    }
    const ManualProfile* infoTarget() const {
        for(const auto& p:profiles)if(p.name==infoProfile)return &p;
        return nullptr;
    }
    void closeInfo() {infoKind=0;page=infoReturnPage;}
    void openInfo() {
        infoReturnPage=page;
        infoProfile=profileSelectorOpen && profileChoice()<static_cast<int>(settings[14].choices.size())?settings[14].choices[profileChoice()]:value("Profile");
        infoKind=profileSelectorOpen || page!=3?1:2;
        infoSite=infoProfile==value("Profile")?siteSelected:0;
        infoScroll=0;page=3;focus=1;
    }
    vector<string> infoLines() const {
        if(profileSelectorOpen && demoHighlighted())return {"Demo","Simulated calls and aliases. No radio or audio required."};
        const auto* p=infoTarget();
        if(!p)return {"No profile information configured.","Select a profile with e, then press ? for info."};
        const auto& site=p->sites[clamp(infoSite,0,static_cast<int>(p->sites.size())-1)];
        vector<string> lines;
        auto show=[](const string& value){return value.empty()?string("Not configured"):value;};
        lines.push_back(infoKind==2?"Site: "+site.name:"Profile: "+p->name);
        lines.push_back("System: "+p->system+" / P25");
        lines.push_back("WHO YOU MAY HEAR");
        lines.push_back(infoKind==2?"System-wide examples; not confirmed carriage on this site.":"Listed examples, not a complete system roster.");
        if(p->audience.empty())lines.push_back("Not configured.");
        string agency="\n";
        for(const auto& entry:p->audience) {
            if(entry.agency!=agency) {agency=entry.agency;lines.push_back(show(agency));}
            string enc=entry.encryption=="clear"?"Clear":entry.encryption=="partial"?"Partial encryption":entry.encryption=="encrypted"?"Encrypted":"Encryption unknown";
            lines.push_back("TG "+to_string(entry.id)+" / "+entry.name+" ["+enc+"]");
            if(!entry.description.empty())lines.push_back("  "+entry.description);
            if(!entry.tag.empty())lines.push_back("  Tag: "+entry.tag);
        }
        lines.push_back("Listings are not live reception. Encrypted traffic cannot provide clear audio.");
        lines.push_back("Listening: system aliases; enable choices on the Aliases page.");
        if(!groupPolicy.empty())lines.push_back("External --groups policy: "+groupPolicy);
        lines.push_back("New reference talkgroups appear in Aliases muted. Tags are informational.");
        if(infoKind==2) {
            auto control=controlFor(*p,site);
            lines.push_back("CONTROL DETAILS");
            lines.push_back("Chosen control: "+(control.empty()?string("Not chosen"):control+" MHz"));
            string origin=control.empty()?"Not chosen":!site.start.empty()?"Manual profile override":"Unknown (older saved choice)";
            auto note=controlNotes.find(controlChoiceKey(*p,site));
            if(!control.empty() && note!=controlNotes.end() && note->second.starts_with(control+"\t") && (site.start.empty() || note->second.ends_with("\trecalibrated")))
                origin=note->second.ends_with("\trecalibrated")?"Control recalibration":note->second.ends_with("\tcalibrated")?"Control calibration":"Manual entry";
            lines.push_back("Control origin: "+origin);
            lines.push_back("Control candidates:");for(const auto& f:site.controls)lines.push_back("  "+f+" MHz");
            lines.push_back("Primary / backup roles: Unknown");
            lines.push_back("Expected identity: "+(site.identity.empty()?string("Not configured"):site.identity));
            lines.push_back("Calibration: "+to_string(calibrationTimeOverride?stoi(value("Calibration time")):p->calibrationSeconds)+" seconds per candidate");
            lines.push_back("Historical last heard: "+(site.lastHeard.empty()?string("Not configured"):site.lastHeard+" MHz (not live status)"));
            lines.push_back("Site location: Unknown / not in this profile");
            lines.push_back("Distance: Unknown / location matching not configured");
        } else {
            lines.push_back("PROFILE DETAILS");
            lines.push_back("Area: "+show(p->area));lines.push_back("Category: "+show(p->category));
            lines.push_back("Tags: "+show(p->tags));lines.push_back("Sites: "+to_string(p->sites.size()));
            for(const auto& item:p->sites)lines.push_back("  "+item.name);
        }
        lines.push_back("Source: "+show(p->source));lines.push_back("Data checked: "+show(p->checked));
        lines.push_back("Config file: "+p->path);
        auto path=std::filesystem::path(p->path);path.replace_extension(".audience.tsv");
        lines.push_back("Audience file: "+path.string());
        return lines;
    }
    int siteCursor=-1;
    bool siteStartPending=false,stopForSelection=false;
    bool liveSiteSelection() const {return touchDashboard && nativeInput && !offline && !externalInput && !replayInput && !singleMode;}
    int highlightedSite() const {return siteCursor<0?siteSelected:siteCursor;}
    void showNowPlaying() {
        page=0;focus=1;aliasFocus=false;eventsExpanded=false;
    }
    // Only a verified result is saved. A temporary tune lets control recovery
    // keep listening when the scan found no usable P25 frames.
    string playbackAfterScan(const string& result) const {
        if(!result.empty() || !liveSiteSelection())return result;
        const auto saved=chosenControl();
        if(!saved.empty())return saved;
        const auto* site=selectedSite();
        return site && !site->controls.empty()?site->controls.front():string{};
    }
    void tapSite(int index) {
        focus=1;
        if(!liveSiteSelection() && !(touchDashboard && offline && !demoActive)){previewSite(index);return;}
        showNowPlaying();
        if(offline){previewSite(index);profileLoadRequested=true;return;}
        siteCursor=-1;
        if(configurationBusy() && index==siteSelected && decoderState!="Stopping" && !profileSelectionChanged)return;
        stopForSelection|=configurationBusy();
        siteSelected=index;
        settings[0].value=chosenControl();
        siteStartPending=true;
        channelHint.clear();
    }
    void previewSite(int index) {
        siteCursor=-1;
        if(configurationBusy() && index!=siteSelected) {channelHint="Stop reception with Enter before changing site";return;}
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
    bool disabled(size_t index) const {return nativeInput?(index==3 && (!combinedListening || configurationBusy() || replayInput)):liveInput && (index==2 || (index>=6 && index<10));}
    void enableTouchLayout(){
#ifdef BSDR_ANDROID
        touchDashboard=true;
#endif
        combinedListening=true;settings[3].kind=Kind::Choice;settings[3].choices=bsdrSampleRates();settings[3].value="Auto";}
    string adjustedValue(size_t index,int steps) const {
        if(index>=4)throw invalid_argument("Receiver setting required");
        if(index==3){auto rates=bsdrSampleRates();auto it=find(rates.begin(),rates.end(),value("Sample rate"));int pos=it==rates.end()?0:static_cast<int>(it-rates.begin());return rates[clamp(pos+steps,0,static_cast<int>(rates.size())-1)];}
        if(index==0 && profile() && selectedSite()){
            auto controls=selectedSite()->controls;sort(controls.begin(),controls.end(),[](const string& a,const string& b){return stod(a)<stod(b);});
            if(controls.empty())throw invalid_argument("No control frequencies configured");
            int pos=value("Frequency").empty() && steps>0?-1:0;double current=value("Frequency").empty()?0:stod(value("Frequency"));for(size_t i=0;i<controls.size();++i)if(stod(controls[i])<=current)pos=static_cast<int>(i);
            return controls[clamp(pos+steps,0,static_cast<int>(controls.size())-1)];
        }
        if(settings[index].value.empty())throw invalid_argument("Set a receive frequency first");
        double n=clamp(stod(settings[index].value)+steps*(index==0?0.0125:1.0),settings[index].minimum,settings[index].maximum);
        ostringstream out;out<<fixed<<setprecision(index==0?5:index==1&&settings[index].decimal?1:0)<<n;return out.str();
    }
    Model() { assignKeys(settings); }
    const string& value(const string& name) const {
        for (const auto& s: settings) if(s.name==name) return s.value;
        throw runtime_error("Unknown setting");
    }
    bool begin(size_t index) {
#ifdef BSDR_ANDROID
        if(touchDashboard && index==8){recordingToggleRequested=true;return true;}
#endif
        if(editor || index>=settings.size() || (touchDashboard && index==0)) return false;
        if(disabled(index) || (settingsOpen && !inSettings(index))) return false;
        if(index==15)settings[index].value=to_string(calibrationSeconds());
        if(index==14) {
            focus=1;page=3;settingsOpen=false;infoKind=0;profileSelectorOpen=true;
            profileSelectorIndex=static_cast<int>(find(settings[14].choices.begin(),settings[14].choices.end(),settings[14].value)-settings[14].choices.begin());
            if(demoVisible && (profileSelectorIndex>0 || demoActive))++profileSelectorIndex;
            return true;
        }
        if(profileSelectorOpen && !settingsOpen)return false;
        if(!settingsOpen) {
            focus=settings[index].panel==0?0:1;
            if(settings[index].panel>0) page=settings[index].panel-1;
        }
        editor=Editor{index,settings[index].value.size(),settings[index].value,"",true};
        return true;
    }
    bool selectProfileChoice() {
        if(demoHighlighted()){
            if(configurationBusy() && !liveSiteSelection())return false;
            stopForSelection=configurationBusy();siteStartPending=false;siteCursor=-1;
            demoRequested=!demoActive;profileSelectorOpen=false;page=0;focus=1;return true;
        }
        int action=profileChoice()-static_cast<int>(settings[14].choices.size());
        if(action==2){page=combinedListening?0:2;aliasFocus=combinedListening;focus=1;profileSelectorOpen=false;return true;}
        if(configurationBusy() && (action>=0 || !liveSiteSelection())) {channelHint="Stop reception before editing profiles";return false;}
        if(action<0 && liveSiteSelection() && settings[14].choices[profileChoice()]==value("Profile")){
            profileSelectorOpen=false;siteCursor=-1;page=3;focus=1;return true;
        }
        if(demoActive && action>=0){channelHint="Choose a radio profile or None before editing";return false;}
        if(action>=0) {
            if(action==0)wizard.begin(nullptr);
            else if(!profile()){channelHint="Select a profile first";return false;}
            else if(action==1)wizard.begin(profile(),static_cast<int>(sites().size()));
            else if(action==3)importLegacy=true;
            wizardFromPicker=wizard.active;
            profileSelectorOpen=false;return true;
        }
        settings[14].value=settings[14].choices[profileChoice()];
        siteCursor=-1;siteStartPending=false;siteSelected=0;
        if(nativeInput && (profile() || liveSiteSelection()))settings[0].value=chosenControl();
        profileSelectorOpen=false;profileSelectionChanged=true;
        channelHint=offline?"Tap to save selection / select Input to listen":"Tap to listen or scan the highlighted site";return true;
    }
    string primaryAction() const {
        if(recalibrationPending || decoderState=="Calibrating")return "Cancel";
        if(decoderState=="Stopping")return "Wait";
        if(decoderState!="Stopped" && decoderState!="Failed")return "Stop";
        if((profileSelectorOpen && !infoKind) || (!profile() && value("Frequency").empty() && !externalInput))return "Select";
        return "Start";
    }
    bool activatePrimary() {
        if(offline || !nativeInput || editor || wizard.active || settingsOpen)return false;
        const auto action=primaryAction();
        if(action=="Wait")return false;
        if(action=="Select") {
            if(profileSelectorOpen && !infoKind)return selectProfileChoice();
            begin(14);
            if(profiles.empty())profileSelectorIndex=static_cast<int>(settings[14].choices.size())+int(demoVisible);
            channelHint="Choose a profile or + New profile / Enter Select";
            return true;
        }
        if(action=="Start" && liveSiteSelection() && page==3 && selectedSite() && !profileSelectorOpen && !infoKind){
            tapSite(highlightedSite());return true;
        }
        decoderToggleRequested=true;return true;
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
        if(combinedListening && s.name=="Sample rate" && nativeInput && (configurationBusy() || replayInput)){e.error=replayInput?"Recorded IQ sample rate is fixed":"Stop reception before changing sample rate";return false;}
        if(s.name=="Frequency" && profile() && selectedSite()) {
            if(configurationBusy()){e.error="Stop reception before changing the profile control";return false;}
            auto match=find_if(selectedSite()->controls.begin(),selectedSite()->controls.end(),[&](const auto& f){return !e.pending.empty() && stod(f)==stod(e.pending);});
            if(match==selectedSite()->controls.end()){e.error="Use \x5c System Edit to add this control";return false;}
            e.pending=*match;
        }
        if(s.name=="Panel order") {
            string order=e.pending;sort(order.begin(),order.end());
            if(order!="1234") {e.error="Use each page once: 1, 2, 3, 4 (example 1234)";return false;}
        }
        if(s.name=="Name" && !e.pending.empty() && talkgroup()==0) {e.error="Enter a talkgroup ID first";return false;}
        bool profileChanged=s.name=="Profile";
        if(profileChanged && configurationBusy()) {e.error="Stop reception with Enter before changing Profile";return false;}
        if(s.name=="Calibration time")calibrationTimeOverride=true;
        s.value=e.pending; editor.reset();
        if(profileChanged) {previewSite(0);channelHint="Enter starts reception or scans candidates";}
        return true;
    }
    bool key(const string& key) {
        if(key.starts_with("volume-set:")){
            if(!combinedListening || editor || settingsOpen || wizard.active || audioAccessDialog)return false;
            int n=stoi(key.substr(11));if(n<0 || n>100)return false;volumeTarget=n;return true;
        }
        if(key=="volume-up" || key=="volume-down"){
            if(!combinedListening || editor || settingsOpen || wizard.active || audioAccessDialog)return false;
            volumeDelta+=key=="volume-up"?5:-5;return true;
        }
#ifdef BSDR_ANDROID
        if(key=="page-next" || key=="page-previous") {
            if(editor || wizard.active || settingsOpen || audioAccessDialog || infoKind || profileSelectorOpen)return false;
            focus=1;return this->key(key=="page-next"?"right":"left");
        }
#endif
        if(audioAccessDialog) {
            if(key=="escape") {audioAccessDialog=false;return true;}
            if(key=="left" || key=="right" || key=="tab" || key=="up" || key=="down") {audioAccessSelected=!audioAccessSelected;return true;}
            if(key=="enter") {audioAccessRequested=audioAccessSelected;audioAccessDialog=false;return true;}
            return false;
        }
        if(wizard.active){
            wizardPaused=false;
            if(touchDashboard && key=="escape" && wizardFromPicker)profileSelectorOpen=true;
            return wizard.key(key);
        }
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
        if(touchDashboard && (key=="f9" || (settingsOpen && key=="escape"))){
            settingsOpen=!settingsOpen;settingsMenuScroll=0;return true;
        }
        if(touchDashboard && settingsOpen && (key=="up" || key=="down")){
            settingsMenuScroll=clamp(settingsMenuScroll+(key=="down"?1:-1),0,int(touchSettings.size())-1);return true;
        }
        if((key==" " || (touchDashboard && key=="enter" && !profileSelectorOpen && !infoKind)) && nativeInput && !settingsOpen && (decoderState=="Calibrating" || recalibrationPending))return activatePrimary();
        if(!settingsOpen && key==string(1,settings[14].key))return begin(14);
        if(key=="?" && !settingsOpen) {if(infoKind)closeInfo();else openInfo();return true;}
        if(infoKind && !settingsOpen) {
            if(key=="escape") {closeInfo();return true;}
            if(key=="up" || key=="down") {infoScroll=max(0,infoScroll+(key=="down"?1:-1));return true;}
            if(key=="home" || key=="end") {infoScroll=key=="home"?0:1000000;return true;}
            if(key=="enter" || key==" ") {infoKind=infoKind==1?2:1;infoScroll=0;return true;}
            if(key=="left" || key=="right" || key=="f9")closeInfo();
            else if(key!="f10")return false;
        }
        if(key=="\\" && !settingsOpen) {
            if(configurationBusy()){channelHint="Stop reception with Enter before System Edit";return true;}
            if(!profile()){channelHint="Select a profile before System Edit";return true;}
            wizardFromPicker=false;wizard.beginSystem(profile(),siteSelected);profileSelectorOpen=false;return true;
        }
        if(touchDashboard && page==3 && !settingsOpen && !infoKind && key=="escape"){
            if(!profileSelectorOpen)return begin(14);
            profileSelectorOpen=false;page=0;focus=1;return true;
        }
        if(profileSelectorOpen && !settingsOpen) {
            if(key=="escape") {profileSelectorOpen=false;return true;}
            if(key=="up" || key=="down") {
                profileSelectorIndex=clamp(profileSelectorIndex+(key=="down"?1:-1),0,static_cast<int>(settings[14].choices.size())+3+int(demoVisible));return true;
            }
            if(key=="enter")return selectProfileChoice();
            if(key==" ")return nativeInput && !offline?activatePrimary():selectProfileChoice();
            if(key=="left" || key=="right" || key=="f9")profileSelectorOpen=false;
            else return false;
        }
        if(key=="f10" && (!settingsOpen || touchDashboard)) {audioTestRequested=true;return true;}
        if(key=="f9" || (settingsOpen && key=="escape")) { settingsOpen=!settingsOpen;settingsMenuScroll=0; return true; }
        if(settingsOpen && (key=="tab" || key=="backtab" || key=="left" || key=="right" || key=="1" || key=="2")) return false;
        if(key=="tab" || key=="backtab") { focus=1-focus; return true; }
        if(key=="1" || key=="2") { focus=key[0]-'1'; return true; }
        if(key=="left" || key=="right") { turnPage(key=="right"?1:-1); return true; }
        if(!settingsOpen && focus==0 && (key=="up" || key=="down")) {volumeDelta+=key=="up"?5:-5;return true;}
        if(page==3 && !settingsOpen) {
            if(key=="c" && nativeInput && !offline) {
                if(liveSiteSelection() && decoderState!="Calibrating" && !recalibrationPending && siteCursor>=0){
                    siteSelected=siteCursor;siteCursor=-1;settings[0].value=chosenControl();
                }
                recalibrateRequested=true;return true;
            }
            if(key=="enter") {
                if(liveSiteSelection() && selectedSite()){tapSite(highlightedSite());return true;}
                if(siteCursor>=0 && siteCursor!=siteSelected){tapSite(siteCursor);return true;}
                if(touchDashboard && nativeInput && !offline)return activatePrimary();
                profileLoadRequested=true;return true;
            }
            if(key=="up" || key=="down") {
                focus=1;int last=hasSiteDirectory()?static_cast<int>(sites().size())-1:0;
                int next=clamp(highlightedSite()+(key=="down"?1:-1),0,last);
                if(liveSiteSelection() && (configurationBusy() || siteStartPending))siteCursor=next;
                else previewSite(next);
                return true;
            }
        }
        if(focus==1 && (page==2 || (combinedListening && page==0 && aliasFocus)) && !settingsOpen) {
            if(key=="down") {aliasSelected=min(aliasSelected+1,max(0,static_cast<int>(aliases.size())-1));return true;}
            if(key=="up") {aliasSelected=max(0,aliasSelected-1);return true;}
            if((key=="enter" || key==" ") && aliases.empty())return true;
            if((key=="enter" || key==" ") && !aliases.empty()) {
                auto it=aliases.begin();advance(it,clamp(aliasSelected,0,static_cast<int>(aliases.size())-1));
                it->second.listening=!it->second.listening;
                aliasPreferences[it->first]=it->second.listening;return true;
            }
        }
        if((key==" " || (touchDashboard && key=="enter")) && nativeInput && !settingsOpen)return activatePrimary();
        if(touchDashboard && focus==1 && page==0 && (key=="up" || key=="down")) {
            callScroll=max(0,callScroll+(key=="down"?1:-1));return true;
        }
        if(focus==1 && page==0 && key=="down") { ++selected; return true; }
        if(focus==1 && page==0 && key=="up") { selected=max(0,selected-1); return true; }
        if(key.size()==1) {
            char c=static_cast<char>(tolower(static_cast<unsigned char>(key[0])));
            for(size_t i=0;i<settings.size();++i) if((settingsOpen?inSettings(i):(i<12 && settings[i].panel==(focus==0?0:page+1))) && settings[i].key==c) {
                if(touchDashboard && (i==1 || i==2))settingsOpen=true;
                return begin(i);
            }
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
    uint64_t revision=0;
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
        ++revision;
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
#ifdef BSDR_ANDROID
#include "android_session.hpp"
#endif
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
    void scrollArrows(int x,int top,int visible,int first,int total) {
        if(visible<=0 || total<=visible)return;
        if(first>0)put(x,top,"▲",gold,background,true);
        if(first+visible<total)put(x,top+visible-1,"▼",gold,background,true);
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
    double normalized(double db) const {
        if(!ready || !isfinite(db))return 0;
        return clamp((db-bottom)/(top-bottom),0.0,1.0);
    }
    int level(double db) const {return static_cast<int>(round(normalized(db)*24));}
};
struct View {
    SpectrumScale spectrumScale;
    DemoSpectrum demoSpectrum;
#ifdef BSDR_ANDROID
    string canvasSpectrum;int spectrumTop=0,spectrumBottom=0;
    int callHeader=0,callBottom=0,callEdge=0,callCount=0;
#endif
    array<Rect,2> panels{};
    vector<Hit> hits;
    optional<Hit> profileShortcut,siteShortcut,demoVisibility,textSizeButton;
    bool textSizeLocked=false,textSizeRequested=false;
    int aliasFontTop=0,aliasFontBottom=0,aliasLeft=0,aliasCount=0;Rect dashboardEvents{0,0};
    optional<Hit> navigation,audioTestButton,recordingButton,volumeButton,decoderButton,systemEditButton,wizardCancelButton,infoButton,recalibrateButton,audioAccessCancel,audioAccessApply;
    vector<Hit> siteRows,profileChoiceRows,wizardSiteRows;
    vector<Hit> aliasButtons;
    bool stackedListening=false;int aliasSplitRow=0,listeningWidth=0;
    bool aliasAt(int x,int y) const {return stackedListening?y>=aliasSplitRow:x>=listeningWidth/2;}
    vector<string> previous;
    int lastWidth=0,lastHeight=0,previousProfileMode=-4;
    bool pickerBelow=false,previousPickerBelow=false;
    bool cursorShown=false;
    optional<Hit> editField;
    int cursorX=0,cursorY=0;
    int fps=30,p25Phase=0;
    bool compactReceiverControls=false,recordingOn=false;
    void control(Surface& s,const Model& m,size_t index,int& x,int y,int limit,int fieldLimit=24) {
        const auto& item=m.settings[index];
        const bool narrow=m.touchDashboard && compactReceiverControls && index<3;
        const bool rate=m.touchDashboard && index==3;
        const bool readOnly=m.touchDashboard && index==0;
        const string label=narrow && index==0?"Freq":item.name;
        bool editing=m.editor && m.editor->setting==index;
        string value=editing?m.editor->pending:item.value;
        bool disabled=m.disabled(index);
        if(disabled) value=m.nativeInput && index==3?m.detectedSampleRate:"N/A";
        if(value.empty() && !editing) value=index==0?"Not set":index==12?"Not set":"All";
        int fieldCap=min(item.panel==0?14:24,fieldLimit);
        int fieldWidth=editing?min(fieldCap,max(item.panel==0 && m.combinedListening?6:10,static_cast<int>(value.size()+2))):min(fieldCap,static_cast<int>(value.size()));
        int size=static_cast<int>(label.size()+item.unit.size())+fieldWidth+5+(item.unit.empty()?0:1);
        if(compactReceiverControls && index<4)--size;
        if(narrow && index==1 && fieldWidth==4)--size;
        if(readOnly){
            // Exclude the extra inter-control gap from the centered readout.
            const int drawnWidth=size-(compactReceiverControls?0:1);
            x=(s.width-drawnWidth)/2;
        }
        if(compactReceiverControls && index<4 ? x+size>limit : x+size>=limit) return;
        int start=x;
        s.text(x++,y," ");
        for(size_t i=0;i<label.size();++i){
            bool shortcut=i==item.keyPos && !disabled && !rate && !readOnly;
            s.put(x++,y,string(1,label[i]),shortcut?gold:dim,background,shortcut,shortcut);
        }
        s.text(x,y,": ",dim); x+=2;
        if(editing) {
            int bg=m.editor->error.empty()?0x203d49:0x652d38;
            editField=Hit{x,y,fieldWidth,index};
            s.fill(x,y,fieldWidth,foreground,bg);
            size_t offset=m.editor->cursor>=static_cast<size_t>(fieldWidth)?m.editor->cursor-static_cast<size_t>(fieldWidth)+1:0;
            s.text(x,y,value.substr(offset,static_cast<size_t>(fieldWidth)),foreground,bg,true);
            cursorShown=true; cursorX=x+static_cast<int>(m.editor->cursor-offset); cursorY=y;
            if(item.kind==Kind::Choice) cursorX=x;
        } else {
            string displayed=value.substr(0,static_cast<size_t>(fieldWidth));
            if(value.size()>static_cast<size_t>(fieldWidth) && !displayed.empty()) displayed.back()='~';
            s.text(x,y,displayed,rate?dim:accent);
        }
        x+=fieldWidth;
        if(!item.unit.empty()) { if(!(narrow && index==1 && fieldWidth==4))s.text(x++,y," "); s.text(x,y,item.unit,dim); x+=static_cast<int>(item.unit.size()); }
        s.text(x++,y," ");
        if(rate){
            for(int col=start;col<x;++col){
                auto& cell=s.cells[y*s.width+col];
                if(cell.bg==background)cell.bg=0x0d1116;
            }
        }
        if(!readOnly)hits.push_back({start,y,x-start,index});
        ++x;
    }
    int filterStart=0,filterOffset=0;
    void headerControl(Surface& s,const Model& m,size_t index,int start,int end,int y,string value){
        const auto& item=m.settings[index];
        const string label=index==4 && s.width<=56?"Flt":item.name;
        const bool editing=m.headerEditing() && m.editor->setting==index;
        const int bg=editing?0x203d49:background;
        int x=start;
        s.fill(start,y,end-start,foreground,bg);
        for(size_t i=0;i<label.size();++i)
            s.put(x++,y,string(1,label[i]),i==item.keyPos?gold:dim,bg,i==item.keyPos,i==item.keyPos);
        s.text(x++,y,":",dim,bg);
        int width=end-x;
        if(width<1)return;
        Hit hit{start,y,end-start,index};
        hits.push_back(hit);
        if(editing){
            editField=hit;
            if(index==4){
                filterOffset=max(0,int(m.editor->cursor)-width+1);
                value=value.substr(filterOffset,width);
                cursorShown=true;cursorY=y;cursorX=x+int(m.editor->cursor)-filterOffset;
            }
        }else if(index==4 && int(value.size())>width)value=value.substr(0,width-1)+"~";
        s.text(x,y,value.substr(0,width),editing?gold:accent,bg,editing);
    }
    int controlWidth(const Model& m,size_t index) const {
        const auto& item=m.settings[index];bool editing=m.editor && m.editor->setting==index;
        string value=editing?m.editor->pending:item.value;
        if(m.disabled(index))value=m.nativeInput && index==3?m.detectedSampleRate:"N/A";
        if(value.empty()&&!editing)value=index==0||index==12?"Not set":"All";
        int cap=item.panel==0?14:24;
        int width=editing?min(cap,max(item.panel==0 && m.combinedListening?6:10,static_cast<int>(value.size()+2))):min(cap,static_cast<int>(value.size()));
        return static_cast<int>(item.name.size()+item.unit.size())+width+5+(item.unit.empty()?0:1)-(compactReceiverControls && index<4?1:0);
    }
    Surface renderSettings(Model& m,int w,int h) {
        Surface s(w,h);
        if(m.touchDashboard){
            s.box(0,h,true,"2 Settings");string close=" Close ";s.text(w-10,0,close,accent,background,true);navigation=Hit{w-10,0,static_cast<int>(close.size()),0};
            auto entries=Model::touchSettings;int total=entries.size();
            if(m.singleMode){entries[4]=-1;total=5;}
            const int columns=w>=96?2:1;
            const int lines=(total+columns-1)/columns,visible=max(1,(h-3)/2);
            auto& scroll=m.settingsMenuScroll;
            scroll=clamp(scroll,0,max(0,lines-visible));
            if(m.editor){
                auto found=find(entries.begin(),entries.begin()+total,static_cast<int>(m.editor->setting));
                if(found!=entries.begin()+total){
                    int pos=(found-entries.begin())/columns;
                    scroll=clamp(scroll,max(0,pos-visible+1),pos);
                }
            }
            m.settings[15].value=to_string(m.calibrationSeconds());
            for(int i=scroll*columns;i<min(total,(scroll+visible)*columns);++i){
                int row=3+2*(i/columns-scroll),left=(i%columns)*(w/columns),right=left+w/columns;
                if(entries[i]==-2){
                    s.text(left+3,row,"Show Demo profile",dim);
                    s.text(left+22,row,m.demoVisible?"[On]":"[Off]",accent,background,true);
                    demoVisibility=Hit{left+1,row,right-left-2,0};
                }else if(entries[i]==-3){
                    s.text(left+3,row,"Text Size = ",dim);
                    s.text(left+15,row,textSizeLocked?"[Locked]":"[Unlocked]",accent,background,true);
                    textSizeButton=Hit{left+1,row,right-left-2,0};
                }else if(entries[i]==-1){
                    string label=m.audioTestActive?" Testing... ":" Audio Test ";
                    s.text(left+3,row,label,accent,background,true);
                    audioTestButton=Hit{left+3,row,static_cast<int>(label.size()),0};
                }else{
                    int x=left+2;
                    control(s,m,entries[i],x,row,right-2);
                }
            }
            s.scrollArrows(w-2,3,h-4,scroll*2,2*lines-1);
            s.text(3,h-1,(m.audioTestStatus.empty()?string("Swipe up/down for settings"):m.audioTestStatus).substr(0,w-15),dim);
        }else{
        s.box(0,h-1,true,"Settings");
        string back=" F9 / Esc Back ";
        int bx=w-static_cast<int>(back.size())-2;
        s.text(bx,0,back,gold,background,true);
        navigation=Hit{bx,0,static_cast<int>(back.size()),0};
        s.text(3,2,"Select a highlighted letter to edit its setting.",dim);
        int split=w/2;
        auto group=[&](const string& title,initializer_list<size_t> children,int column,int row) {
            int left=w<80?2:column==0?2:split+1, right=w<80?w-2:column==0?split-1:w-2;
            int y=3+row+(w<80&&column==1?14:0);
            s.text(left+1,y,title,accent,background,true);
            for(size_t index:children) {
                int cx=left;
                int room=max(1,right-left-static_cast<int>(m.settings[index].name.size()+m.settings[index].unit.size())-7);
                control(s,m,index,cx,++y,right,min(14,room));
            }
        };
        m.settings[15].value=to_string(m.calibrationSeconds());
        group("Control calibration",{15},0,0);
        s.text(3,6,"Seconds per candidate (1-60).",dim);
        s.text(3,7,"Applies to the next scan.",dim);
        group("Aliases",{12,13},1,0);
        if(!m.touchDashboard){group("Display",{16},0,6);
        s.text(3,12,"Page IDs: 1 Profile / 2 Playing",dim);
        s.text(3,13,m.combinedListening?"3 Events / Aliases in Playing":"3 Events / 4 Aliases",dim);
        s.text(3,14,m.combinedListening?"4 is merged into Playing.":"Example: 1423 puts Aliases second.",dim);
        }
        if(m.touchDashboard){string test=m.audioTestActive?" Testing... ":" Audio Test ";s.text(3,10,test,accent,background,true);audioTestButton=Hit{3,10,static_cast<int>(test.size()),0};s.text(3,12,m.audioTestStatus.substr(0,w-6),dim);group("Events",{10,11},1,6);}
        string help="F9 / Esc back  highlighted letter edit  q quit";
        if(!m.settingsOpen && !m.infoKind && !m.profileSelectorOpen && m.focus==0)help="Up/Down Volume +/-5%  Tab lower panel  Enter "+m.primaryAction()+"  Left/Right page  q quit";
        if(m.wizard.active)help=m.wizard.selectingSite?"Up/Down choose site  Enter edit  Esc cancel":"Enter next/save  Up previous field  Shift+Tab back  Esc cancel";
        if(m.combinedListening && !m.editor && !m.settingsOpen && !m.wizard.active && !m.infoKind && !m.profileSelectorOpen)help="Graph swipe: Volume / Tap Volume: Mute / Settings swipe: Up + Down - / Lower swipe: Pages";
        if(m.editor) {
            const auto& e=*m.editor;
            help=e.error.empty()?"EDIT "+m.settings[e.setting].name+" / Enter apply / Esc cancel / arrows move or choose":e.error+" / Enter retry / Esc cancel";
        }
        s.text(1,h-1,help.substr(0,static_cast<size_t>(w-2)),m.editor?gold:dim);
        }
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
        auto surface=renderBody(m,simulation,w,h,radio);
#ifdef BSDR_ANDROID
        if(m.touchDashboard && !m.wizard.active && (!m.editor || m.headerEditing())){
            const int gearRow=panels[0].y+panels[0].h-1;
            surface.fill(w-8,gearRow,7);
            surface.put(w-5,gearRow,"⚙",accent);
        }
        playbackBusy=m.configurationBusy() || m.audioTestActive;
#endif
        return surface;
    }
    bool playbackBusy=false;
    Surface renderBody(Model& m,const Simulation& simulation,int w,int h,const RtlInput* radio){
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
        audioAccessCancel.reset();audioAccessApply.reset();
#ifdef BSDR_ANDROID
        pickerBelow=false;compactReceiverControls=false;canvasSpectrum.clear();spectrumTop=spectrumBottom=0;callHeader=callBottom=callEdge=callCount=0;
#endif
        recordingOn=m.value("Recording")=="On";
        Surface s(w,h);editField.reset();textSizeButton.reset();demoVisibility.reset();profileShortcut.reset();siteShortcut.reset();aliasLeft=aliasCount=aliasFontTop=aliasFontBottom=0;dashboardEvents={0,0}; hits.clear(); aliasButtons.clear(); siteRows.clear(); profileChoiceRows.clear();wizardSiteRows.clear();systemEditButton.reset();wizardCancelButton.reset(); recalibrateButton.reset(); infoButton.reset(); navigation.reset(); audioTestButton.reset(); recordingButton.reset(); volumeButton.reset(); decoderButton.reset(); cursorShown=false;
#ifdef BSDR_ANDROID
        const int minimumWidth=56;
#else
        const int minimumWidth=80;
#endif
        if(w<minimumWidth || h<20) {
            s.text(1,1,"BSDR beta - SIMULATION",accent,background,true);
            s.text(1,3,"Please resize to at least 80 columns by 20 rows.");
            s.text(1,5,"Your pending edit is preserved. Ctrl+C exits.",dim);
            return s;
        }
        if(m.combinedListening && m.page==2){m.page=0;m.aliasFocus=true;}
        if(m.settingsOpen && !m.touchDashboard) return renderSettings(m,w,h);
        bool portrait=false;
#ifdef BSDR_ANDROID
        portrait=h>w/2;
#endif
        compactReceiverControls=m.combinedListening&&portrait;
        stackedListening=m.combinedListening&&portrait;listeningWidth=w;
        int spectrumHeight=w<115?8:7;
#ifdef BSDR_ANDROID
        bool expanded=(m.touchDashboard && (m.page==3||m.wizard.active||m.profileSelectorOpen||m.infoKind))||m.auxiliaryPanelOpen||(m.editor && m.editor->setting<=2)||(m.wizard.active&&!m.wizard.selectingSite)||m.audioTestActive||!m.audioTestStatus.empty();
        spectrumHeight=max(5,m.touchDashboard?(h-1)/4:expanded?(h-1)/2:(h-1)/4);
        if(m.touchDashboard)spectrumHeight+=2;
#endif
        int panelGap=portrait?1:0;
        panels={Rect{0,spectrumHeight},Rect{spectrumHeight+panelGap,h-spectrumHeight-panelGap-1}};
        s.box(0,spectrumHeight,m.focus==0,m.combinedListening?(m.replayInput?"1 Input / IQ REPLAY":radio?"1 Input / RTL-SDR":"1 Input / DEMO"):(m.replayInput?"1 P25 / IQ REPLAY":radio?"1 RTL-SDR / REAL INPUT":"1 RTL-SDR / SIMULATED"));
#ifdef BSDR_ANDROID
        s.box(0,spectrumHeight,m.focus==0,"1");
        // TerminalView uses the padded label for both the outline and tap area.
        string inputLabel=" Input / ";
        inputLabel+=m.offline?"None":m.replayInput?(portrait?"IQ":"IQ REPLAY"):(radio || m.demoActive)?(portrait?"RTL":"RTL-SDR"):"None";
        inputLabel.resize(portrait?sizeof(" Input / DEMO ")-1:sizeof(" Input / IQ REPLAY ")-1,' ');
        s.text(8,0,inputLabel,accent,background,true);
#endif
        const auto& play=panels[1]; const auto& events=panels[1];
        bool profileMenu=m.touchDashboard&&(m.page==3||m.wizard.active||m.profileSelectorOpen||m.infoKind);
        const bool showEvents=m.touchDashboard && !profileMenu && !m.settingsOpen && (!m.editor || m.headerEditing()) && !m.audioAccessDialog;
        if(showEvents){
            int extra=m.eventsExpanded?min(play.h/3,max(0,play.h-9)):0;
            panels[1].h-=extra;
            dashboardEvents={h-1-extra,1+extra};
        }
        int displayPage=m.touchDashboard?0:m.page;
        Rect calls=play,aliasArea=play;
        if(stackedListening){calls.h=play.h/2;aliasArea.y=play.y+calls.h;aliasArea.h=play.h-calls.h;}
        if(m.touchDashboard && !stackedListening){++aliasArea.y;--aliasArea.h;}
        aliasSplitRow=aliasArea.y;
        s.box(play.y,play.h,m.focus==1,m.touchDashboard?"2 Now Playing":m.infoKind==1?"2 Profile Info":m.infoKind==2?"2 Site Info":m.profileSelectorOpen?"2 Select Profile":m.page==3?"2 Profile Setup":m.page==0?"2 Now Playing":m.page==1?"2 Events":"2 Aliases");
        if(m.touchDashboard){
            const int sitesX=w<=56?18:20;
            s.fill(16,play.y,sitesX-16);
            s.text(sitesX,play.y," Sites ",accent,background,true);
            siteShortcut=Hit{sitesX,play.y,7,0};
        }
        const int rateRow=portrait?3:2;
        string frameLabel=string(m.demoActive?" DEMO / ":m.offline?" IDLE / ":radio?" RTL / ":" SIM / ")+to_string(fps)+" FPS ";
        const int frameX=w-2-static_cast<int>(frameLabel.size());
        s.text(frameX,portrait?2:1,frameLabel,dim);
#ifdef BSDR_ANDROID
        string settingsButton=m.touchDashboard?"     ":" Settings ";
        string testButton=m.audioTestActive?" Testing... ":" Audio Test ";
        int settingsX=w-static_cast<int>(settingsButton.size())-(m.touchDashboard?4:2);
        int testX=settingsX-static_cast<int>(testButton.size())-1;int testY=0;
        s.text(settingsX,0,settingsButton,accent,background,true);
        if(m.touchDashboard){
            s.text(settingsX-1,0," Rec . ",accent,background,true);
            s.put(settingsX+4,0,".",recordingOn?0xe65d65:dim,background,true);
        }
        if(!m.touchDashboard)s.text(testX,testY,testButton,accent,background,true);
        if(!m.touchDashboard)navigation=Hit{settingsX,0,static_cast<int>(settingsButton.size()),0};
        if(!m.touchDashboard)audioTestButton=Hit{testX,testY,static_cast<int>(testButton.size()),0};
#else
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
#endif
        int beforeAudio=testX;
        if(m.combinedListening && !m.touchDashboard){
            string record=" Recording . ";int dotIndex=11;
#ifdef BSDR_ANDROID
            record=" Rec . ";dotIndex=5;
#endif
            int rx=testX-static_cast<int>(record.size())-1;int ry=0;
            s.text(rx,ry,record,accent,background,true);
            bool on=m.editor && m.editor->setting==8?m.editor->pending=="On":m.value("Recording")=="On";
            s.put(rx+dotIndex,ry,".",on?0xe65d65:dim,background,true);
            recordingButton=Hit{rx,ry,static_cast<int>(record.size()),8};beforeAudio=rx;
            if(m.editor && m.editor->setting==8){cursorShown=true;cursorX=rx+dotIndex;cursorY=ry;}
        }
        if(m.combinedListening){
            string level=m.editor && m.editor->setting==6?m.editor->pending:m.value("Volume");
            bool muted=m.editor && m.editor->setting==7?m.editor->pending=="On":m.value("Mute")=="On";
            string label=" Volume "+level+"%"+(muted?" M":"")+" ";int vx=2;int vy=portrait?2:1;
            if(m.touchDashboard){
                vx=(portrait?w-2:frameX)-static_cast<int>(label.size());
                vy=portrait?rateRow+1:1;
            }
            s.text(vx,vy,label,dim,m.touchDashboard?0x0d1116:background,false);volumeButton=Hit{vx,vy,static_cast<int>(label.size()),6};
            if(m.editor && (m.editor->setting==6 || m.editor->setting==7)){cursorShown=true;cursorY=vy;cursorX=m.editor->setting==6?vx+8+static_cast<int>(m.editor->cursor):vx+1;}
        }
        const bool siteActions=m.touchDashboard && !m.singleMode && m.page==3 && !m.settingsOpen && !m.infoKind && !m.profileSelectorOpen && !m.wizard.active;
        auto receiverAction=[&](int bx,int by){
            string action=m.primaryAction();
            string button=" Enter "+action;button.resize(14,' ');
            bool enabled=action!="Wait" && !m.editor && !m.wizard.active;
            s.text(bx,by,button,enabled?accent:dim,background,true);
            s.text(bx+1,by,"Enter",enabled?gold:dim,background,true);
            decoderButton=Hit{bx,by,static_cast<int>(button.size()),0};
        };
        if(m.nativeInput && !m.offline && !siteActions)
            receiverAction(m.touchDashboard?2:(portrait?w-17:beforeAudio-15),m.touchDashboard?spectrumHeight-1:(portrait?1:0));
        double center=m.frequencyMHz();
        double span=m.value("Sample rate")=="Auto"?Model::defaultAutoMsps:stod(m.value("Sample rate"));
        if(radio && radio->frequencyMHz()>0) center=radio->frequencyMHz();
        if(radio && radio->spanMHz()>0) span=radio->spanMHz();
        if(radio && radio->fresh())spectrumScale.update(radio->spectrum,center,span);
        else spectrumScale.reset();
#ifdef BSDR_ANDROID
        int receiverWidth=0;for(size_t index=0;index<4;++index)receiverWidth+=controlWidth(m,index);
        int spectrumAxis=spectrumHeight-1-(m.touchDashboard || receiverWidth<=w-5?1:2);
#endif
        // Animate from real time; decoder events keep their separate 1.3s clock.
        double seconds=chrono::duration<double>(Clock::now().time_since_epoch()).count();
        if(!radio)demoSpectrum.update(simulation.rows,seconds);
#ifdef BSDR_ANDROID
        // Send continuous display amplitudes independently of the terminal grid.
        // Pairwise FFT maxima retain narrow peaks when downsampling to 512 points.
        constexpr size_t points=512;static constexpr char hex[]="0123456789abcdef";
        canvasSpectrum.reserve(points*3);spectrumTop=portrait?3:2;spectrumBottom=spectrumAxis;
        if(!m.audioTestStatus.empty())spectrumTop=max(spectrumTop,5);
        for(size_t i=0;i<points;++i){
            double p=static_cast<double>(i)/(points-1),level=0;
            if(radio){
                if(radio->fresh() && !radio->spectrum.db.empty()){
                    const auto& db=radio->spectrum.db;size_t first=i*db.size()/points,last=(i+1)*db.size()/points;
                    double peak=-120;for(size_t bin=first;bin<min(db.size(),max(first+1,last));++bin)peak=max(peak,db[bin]);
                    level=spectrumScale.normalized(peak);
                }
            }else{
                level=demoSpectrum.level(p,span,i);
            }
            unsigned value=static_cast<unsigned>(round(level*4095));
            canvasSpectrum+=hex[value>>8];canvasSpectrum+=hex[(value>>4)&15];canvasSpectrum+=hex[value&15];
        }
#else
        for(int x=2;x<w-2;++x) {
            double p=static_cast<double>(x-2)/(w-4);
            int n=static_cast<int>(round(demoSpectrum.level(p,span,static_cast<size_t>(x-2))*24));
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
#endif
        const string autoRate=m.autoRateLabel();
        const int rateWidth=autoRate.empty()?controlWidth(m,3)-(portrait?0:1):static_cast<int>(autoRate.size());
        if(radio || !m.audioTestStatus.empty()) {
            string message=!m.audioTestStatus.empty()?m.audioTestStatus:radio->message;
            if(m.offline && !m.demoActive && m.audioTestStatus.empty())message="Select a device in Input";
            if(m.audioTestStatus.empty() && message=="Decoder stopped / Enter Start")message=m.touchDashboard?"Decoder stopped":"Decoder stopped / Enter "+m.primaryAction();
            if(radio && radio->fresh() && spectrumScale.ready && m.audioTestStatus.empty()) {
                char scale[64];snprintf(scale,sizeof scale," / Auto %.0f..%.0f dB",spectrumScale.bottom,spectrumScale.top);
                message+=scale;
            }
            if(!m.audioTestStatus.empty()) {
                // Keep the FPS label, frequency axis and receiver controls visible.
                for(int row=1;row<=(m.touchDashboard?max(1,spectrumHeight-3):4) && !message.empty();++row) {
                    size_t width=static_cast<size_t>(w-4)-(row==(portrait?2:1)?frameLabel.size():0);
                    if(m.touchDashboard && row==rateRow)width-=rateWidth;
                    if(volumeButton && row==volumeButton->y)width-=volumeButton->w;
                    size_t count=min(width,message.size());
                    if(message.size()>width) {
                        auto space=message.rfind(' ',width);
                        if(space!=string::npos && space>0)count=space;
                    }
                    string line=message.substr(0,count);
                    message.erase(0,count);
                    while(!message.empty() && message.front()==' ')message.erase(0,1);
                    if(row==4 && !message.empty())line=line.substr(0,width-3)+"...";
                    s.fill(2,row,static_cast<int>(width));
                    s.text(2,row,line,gold);
                }
            } else {
                const int messageX=m.combinedListening && !m.touchDashboard && !portrait?18:2;
                const int messageEnd=portrait?(m.touchDashboard?w-2:w-19):(m.touchDashboard && volumeButton?volumeButton->x:frameX);
                s.text(messageX,1,message.substr(0,max(0,messageEnd-messageX)),(radio && radio->fresh())?accent:gold);
            }
        }
        int axisRow=5;
#ifdef BSDR_ANDROID
        axisRow=spectrumAxis;
#endif
        if(center<=0)s.text(3,axisRow,"No receive frequency configured",dim);
        for(int i=0;center>0 && i<5;++i) {
            char text[32]; snprintf(text,sizeof(text),"%.4f",center+span*(i/4.0-.5));
            int x=clamp(2+(w-12)*i/4,2,w-12); s.text(x,axisRow,text,dim);
        }
        int x=2;
        if(m.touchDashboard){
            // The rate readout ends at the same right margin as the FPS label.
            int rateX=w-2-rateWidth;
            if(autoRate.empty())control(s,m,3,rateX,rateRow,w);
            else {
                s.text(rateX,rateRow,autoRate,dim,0x0d1116);
                hits.push_back({rateX,rateRow,rateWidth,3});
            }
            control(s,m,0,x,spectrumHeight-1,w-1,11);
        }else if(m.combinedListening){
            array<size_t,4> order=portrait?array<size_t,4>{0,3,2,1}:array<size_t,4>{0,1,2,3};
            array<int,4> widths;int total=0;for(size_t i=0;i<4;++i){widths[i]=controlWidth(m,order[i]);total+=widths[i];}
            auto place=[&](int first,int end,int row){int used=0;for(int i=first;i<end;++i)used+=widths[i];int gaps=max(0,w-5-used),prefix=0;
                for(int i=first;i<end;++i){int cx=2+prefix+gaps*(i-first)/max(1,end-first-1);control(s,m,order[i],cx,row,portrait?w-1:w-2);prefix+=widths[i];}};
            if(total<=w-5)place(0,4,spectrumHeight-1);
            else {place(0,2,spectrumHeight-1);place(2,4,spectrumHeight-2);}
        }else{
        for(size_t i=0;i<4;++i) control(s,m,i,x,spectrumHeight-1,w-2);
        // Narrow consoles wrap receiver controls above the lower border.
        for(size_t i=0;i<4;++i) if(none_of(hits.begin(),hits.end(),[&](const Hit& hit){return hit.setting==i;})) {
            int top=2; for(const auto& hit:hits) if(hit.y==spectrumHeight-2) top=max(top,hit.x+hit.w+1);
            control(s,m,i,top,spectrumHeight-2,w-2);
        }
        }
#ifdef BSDR_ANDROID
        if(m.touchDashboard && m.settingsOpen){
            // Keep the spectrum and gear visible. Translate menu-local targets into screen rows.
            siteShortcut.reset();decoderButton.reset();volumeButton.reset();hits.clear();
            auto menu=renderSettings(m,w,h-play.y);
            copy(menu.cells.begin(),menu.cells.end(),s.cells.begin()+play.y*w);
            for(auto& hit:hits)hit.y+=play.y;
            for(auto* button:{&navigation,&demoVisibility,&textSizeButton,&audioTestButton,&editField})
                if(*button)(*button)->y+=play.y;
            if(cursorShown)cursorY+=play.y;
            return s;
        }
        if(m.singleMode){
            // Panel 2 belongs to SingleTuner. Never leave hidden trunk controls active.
            dashboardEvents={0,0};siteShortcut.reset();
            for(int y=play.y;y<h;y++)s.fill(0,y,w,foreground,background);
            return s;
        }
#endif
        if(displayPage==0) {
        int callRight=m.combinedListening&&!stackedListening?w/2-1:w;
        if(m.touchDashboard){
            auto shown=[&](size_t index){return m.editor&&m.editor->setting==index?m.editor->pending:m.settings[index].value;};
            string filter=shown(4),sort=shown(5),hold=shown(9);
            if(filter.empty()&&(!m.editor||m.editor->setting!=4))filter="All";
            if(w<=56 && sort.size()>4)sort.resize(4);
            // Reserve the longest choice so the controls stay under the finger.
            const int holdX=w-9,sortX=holdX-(w<=56?10:15);
            int desired=(w<=56?4:7)+max(3,int(filter.size())+int(m.headerEditing() && m.editor->setting==4));
            filterStart=max(siteShortcut->x+siteShortcut->w+1,sortX-1-desired);
            headerControl(s,m,4,filterStart,sortX-1,calls.y,filter);
            headerControl(s,m,5,sortX,holdX-1,calls.y,sort);
            headerControl(s,m,9,holdX,w-1,calls.y,hold);
        }
        else{x=19;control(s,m,4,x,calls.y,callRight-2);control(s,m,5,x,calls.y,callRight-2);}
        x=2; for(size_t i=6;i<10;++i) if(!m.combinedListening || (i==9 && !m.touchDashboard))control(s,m,i,x,calls.y+calls.h-1,callRight-2);
        if(m.combinedListening && none_of(hits.begin(),hits.end(),[](const Hit& hit){return hit.setting==5;})) {int sx=19;control(s,m,5,sx,calls.y+calls.h-1,callRight-2);}
        bool wide=w>=115;
        if(!m.combinedListening)s.text(3,calls.y+1,wide?"STATUS       DECODER     FREQUENCY MHz   FROM       TO       NAME / ALIAS":"STATUS       FREQUENCY MHz   TGID     NAME / ALIAS",dim,background,true);
        if(m.combinedListening)s.text(2,calls.y+1,"STATUS     FREQ MHz   TGID   NAME",dim,background,true);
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
        int count=max(1,calls.h-4);
#ifdef BSDR_ANDROID
        if(m.combinedListening){count=max(1,static_cast<int>((calls.h-3)/1.2)-1);callHeader=calls.y+1;callBottom=calls.y+calls.h-2;callEdge=callRight-1;callCount=min(count,static_cast<int>(rows.size()));}
#endif
        int start=m.selected>=count?m.selected-count+1:0;
        if(m.touchDashboard)start=m.callScroll=clamp(m.callScroll,0,max(0,static_cast<int>(rows.size())-count));
        for(int i=start;i<min(static_cast<int>(rows.size()),start+count);++i) {
            const auto& row=*rows[i]; int y=calls.y+2+i-start;
            bool selected=!m.touchDashboard && i==m.selected;
            int bg=selected?0x182e3b:background;
            s.fill(1,y,callRight-2,foreground,bg);
            if(selected) s.text(1,y,">",accent,bg,true);
            const auto& state=states[row.state];
            if(m.combinedListening){
                s.fill(2,y,10,state.fg,state.bg);s.text(2,y,state.name,state.fg,state.bg,true);
                char freq[24];snprintf(freq,sizeof freq,"%9.5f",center+row.offset);s.text(13,y,freq,foreground,bg);
                s.text(24,y,to_string(row.to).substr(0,6),foreground,bg);s.text(31,y,row.name.substr(0,max(0,callRight-32)),foreground,bg);
                continue;
            }
            s.fill(3,y,11,state.fg,state.bg); s.text(4,y,state.name,state.fg,state.bg,true);
            char text[180];
            if(wide) snprintf(text,sizeof(text),"%-10s %10.5f      %-8d   %-6d   %s",row.protocol.c_str(),center+row.offset,row.from,row.to,row.name.c_str());
            else snprintf(text,sizeof(text),"%10.5f      %-6d   %s",center+row.offset,row.to,row.name.c_str());
            s.text(16,y,string(text).substr(0,static_cast<size_t>(w-18)),foreground,bg);
        }
        if(m.touchDashboard)s.scrollArrows(callRight-1,calls.y+2,count,start,rows.size());
        if(rows.empty()) s.text(4,calls.y+3,m.nativeInput?"Waiting for decoded P25 calls":"No matching simulated entries",dim);
        if(radio && !m.nativeInput) s.text(4,calls.y+3,"Live spectrum only / decoder not connected",dim);
        string summary=to_string(rows.size())+" entries / simulated audio "+(m.value("Mute")=="On"?"muted":"only");
        if(w>120) summary+=" / recording "+m.value("Recording")+" / hold "+m.value("Hold");
        string listeningSummary=m.nativeInput?(string("Native P25 / ")+(m.replayInput?"IQ replay":"RF input")+(m.trunkFollowing?" / trunk following":" / conventional")):radio?"RTL-SDR RF input / no decoded calls or audio":summary;
        s.text(3,calls.y+calls.h-2,listeningSummary.substr(0,max(0,callRight-5)),dim);
        } else if(m.page==1) {
        x=13; control(s,m,10,x,events.y,w-2); control(s,m,11,x,events.y,w-2);
        for(int i=0;i<min(events.h-2,static_cast<int>(simulation.events.size()));++i) {
            const auto& event=simulation.events[static_cast<size_t>(i)];
            s.text(3,events.y+1+i,event.time,dim);
            s.text(13,events.y+1+i,event.text.substr(0,static_cast<size_t>(w-16)),event.state==1?accent:foreground);
        }
        }
        if(m.page==2 || (m.combinedListening && displayPage==0)) {
            bool compact=m.combinedListening;int left=compact&&!stackedListening?w/2+2:3;
            int audioX=compact?w-23:w-30,muteX=compact?w-11:w-14;
            if(compact&&!stackedListening){for(int y=aliasArea.y+1;y<aliasArea.y+aliasArea.h-1;++y)s.put(w/2,y,"│",border);s.text(w/2+2,aliasArea.y," Aliases ",accent,background,true);}
            if(stackedListening){for(int col=1;col<w-1;++col)s.put(col,aliasArea.y,"─",border);s.text(2,aliasArea.y," Aliases ",accent,background,true);}
            s.text(left,aliasArea.y+1,"TG / ALIAS",dim,background,true);
            s.text(audioX,aliasArea.y+1,compact?"AUDIO":"AUDIO STATUS",dim,background,true);
            s.text(muteX,aliasArea.y+1,compact?"MUTE":"MUTE STATUS",dim,background,true);
            if(m.touchDashboard){aliasFontTop=aliasArea.y+1;aliasFontBottom=aliasArea.y+aliasArea.h-2;}
            int count=max(1,aliasArea.h-4);
            if(m.touchDashboard){aliasLeft=left;aliasCount=min(count,static_cast<int>(m.aliases.size()));}
            m.aliasSelected=clamp(m.aliasSelected,0,max(0,static_cast<int>(m.aliases.size())-1));
            int start=max(0,m.aliasSelected-count+1),index=0;
            for(const auto& [id,alias]:m.aliases) {

                if(index>=start && index<start+count) {
                    int y=aliasArea.y+2+index-start;
                    int bg=index==m.aliasSelected && (!compact || m.aliasFocus)?0x182e3b:background;
                    s.fill(compact?left-1:1,y,compact?w-left:w-2,foreground,bg);
                    if(index==m.aliasSelected && (!compact || m.aliasFocus))s.text(compact?left-1:1,y,">",accent,bg,true);
                    string label=(id?to_string(id)+" ":"*")+alias.name;
                    if(m.profile())for(const auto& entry:m.profile()->audience)if(entry.id==id && entry.encryption=="encrypted")label+=" [encrypted]";
                    s.text(left,y,label.substr(0,static_cast<size_t>(audioX-left-1)),foreground,bg);
                    string audio=alias.listening?"Idle":"-";
                    auto policy=m.aliasPolicy.find(id);
                    bool waiting=m.nativeInput && m.decoderState=="Running" &&
                        (!m.policyAvailable || policy==m.aliasPolicy.end() || policy->second!=alias.listening);
                    if(waiting)audio="Applying";
                    else if(alias.listening) {
                        if(m.value("Mute")=="On" || m.value("Volume")=="0")audio="Global mute";
                        else if(radio && radio->message.find("audio offline")!=string::npos)audio="Offline";
                        else if(m.nativeInput && m.decoderState!="Running")audio="Stopped";
                        else for(const auto& call:simulation.rows) {
                            bool matches=id?call.to==id:call.to>0 && !m.aliases.contains(call.to);
                            if(matches && (call.state==0 || call.state==1 || call.state==4)) {
                                audio=call.state==4?"Encrypted":"Call";break;
                            }
                        }
                    }
                    s.text(audioX,y,audio,audio=="Call"?accent:dim,bg,true);
                    s.text(muteX,y,alias.listening?"[Unmuted]":"[Muted]",alias.listening?accent:gold,bg,true);
                    aliasButtons.push_back(Hit{muteX,y,w-2-muteX,static_cast<size_t>(index)});
                }
                ++index;
            }
            if(m.touchDashboard)s.scrollArrows(w-2,aliasArea.y+2,count,start,m.aliases.size());
            if(m.aliases.empty())s.text(left,aliasArea.y+3,compact?"No aliases / add in Settings":"No aliases. Add Talkgroup and Name in F9 Settings.",dim);
            s.text(left,aliasArea.y+aliasArea.h-2,compact?"Tap Muted or Unmuted to toggle":"F9: add decimal Talkgroup + Name / Enter: toggle mute / Tab then Enter: Start",dim);
        }
        // Profile selection, site selection and Info share panel 2. Editing needs the keyboard below.
        pickerBelow=profileMenu && !m.wizard.active;
        Rect profileArea=profileMenu && !pickerBelow ? panels[0] : play;
        bool compactMenu=profileMenu && profileArea.h<9;
        if(profileMenu){
            for(int y=profileArea.y;y<profileArea.y+profileArea.h;++y)s.fill(0,y,w,foreground,background);
            s.box(profileArea.y,profileArea.h,true,siteActions?"2 Sites":pickerBelow?"2 Profiles":"1 Profiles");
            aliasButtons.clear();
            if(pickerBelow){
                // Hide the dashboard's Canvas overlays and touch targets under the list.
                callHeader=callBottom=callEdge=callCount=aliasFontTop=aliasFontBottom=0;
                dashboardEvents={0,0};siteShortcut.reset();
            }else{
                canvasSpectrum.clear();spectrumTop=spectrumBottom=0;
                navigation.reset();recordingButton.reset();volumeButton.reset();decoderButton.reset();audioTestButton.reset();
            }
            hits.erase(remove_if(hits.begin(),hits.end(),[&](const Hit& hit){
                return hit.y>=profileArea.y && hit.y<profileArea.y+profileArea.h;
            }),hits.end());
        }
        if(m.page==3 && m.profileSelectorOpen && !m.infoKind) {
            if(!compactMenu)s.text(3,profileArea.y+1,"MANUAL LISTENING PROFILES",accent,background,true);
            if(!compactMenu)s.text(3,profileArea.y+2,pickerBelow?"Swipe to highlight, tap anywhere to select":"Tap a row to select",dim);
            auto choices=m.settings[14].choices;
            if(m.demoVisible)choices.insert(choices.begin()+1,"Demo");
            for(const auto* action:{"+ New profile", "Add site to selected profile", "Talkgroups / choose what to hear", "Import legacy aliases into this system"})choices.push_back(action);
            int first=compactMenu?1:3;int count=max(1,profileArea.h-first-(compactMenu?1:2)),start=max(0,m.profileSelectorIndex-count+1);
            for(int i=start;i<min(static_cast<int>(choices.size()),start+count);++i) {
                int y=profileArea.y+first+i-start,bg=i==m.profileSelectorIndex?0x182e3b:background;
                s.fill(1,y,w-2,foreground,bg);
                if(i==m.profileSelectorIndex)s.text(1,y,">",accent,bg,true);
                bool demo=m.demoVisible && i==1;
                bool selected=demo?m.demoActive:!m.demoActive && choices[i]==m.value("Profile");
                string line=choices[i]+(selected?"  [selected]":"");
                if(demo)line+=" / simulated calls";
                if(!demo)for(const auto& p:m.profiles)if(p.name==choices[i])line+=" / "+p.system+" / "+p.category;
                s.text(3,y,line.substr(0,static_cast<size_t>(w-6)),foreground,bg);
                if(!pickerBelow)profileChoiceRows.push_back(Hit{1,y,w-2,static_cast<size_t>(i)});
            }
            s.scrollArrows(w-2,profileArea.y+first,count,start,choices.size());
            if(!compactMenu)s.text(3,profileArea.y+profileArea.h-2,m.channelHint.substr(0,static_cast<size_t>(w-6)),dim);
        }
        if(m.page==3 && !m.profileSelectorOpen && !m.infoKind) {
            x=2;control(s,m,14,x,profileArea.y+1,w-2);
            int split=w/2;
            const auto* profile=m.profile();
            if(compactMenu){
                if(profile){const auto& sites=m.sites();const int selected=clamp(m.highlightedSite(),0,static_cast<int>(sites.size())-1);int count=max(1,profileArea.h-3),start=max(0,selected-count+1);s.scrollArrows(split-1,profileArea.y+2,count,start,sites.size());for(int i=start;i<min(static_cast<int>(sites.size()),start+count);++i){int row=profileArea.y+2+i-start;int bg=i==selected?0x182e3b:background;s.text(3,row,(i==selected?"> ":"  ")+sites[i].name.substr(0,max(1,split-7)),foreground,bg);siteRows.push_back(Hit{1,row,split-2,static_cast<size_t>(i)});}s.text(split,profileArea.y+2,"Control: "+(m.controlFor(*profile,sites[selected]).empty()?string("not chosen"):m.controlFor(*profile,sites[selected])),accent);const auto* site=&sites[selected];if(site&&!site->controls.empty())s.text(split,profileArea.y+3,("Candidates: "+site->controls[0]).substr(0,w-split-2),dim);}
                else{s.text(3,profileArea.y+2,"Profiles > + New profile to begin",accent);s.text(3,profileArea.y+3,"Controls in MHz / talkgroups as decimal IDs",dim);}
            }else if(profile) {
                string metadata="System: "+profile->system+" / "+profile->category+" / P25";
                s.text(3,profileArea.y+2,metadata.substr(0,static_cast<size_t>(w-6)),dim);
                s.text(3,profileArea.y+3,"SITES BY NAME",dim,background,true);
                if(pickerBelow)s.text(17,profileArea.y+3,"/ Swipe, then tap to confirm",dim);
                const auto& sites=m.sites();
                const int selected=clamp(m.highlightedSite(),0,static_cast<int>(sites.size())-1);
                const auto& site=sites[selected];
                vector<pair<string,int>> details={
                    {"Control: "+(m.controlFor(*profile,sites[selected]).empty()?string("not chosen"):m.controlFor(*profile,sites[selected])),accent},
                    {m.receptionStatus.empty()?"Not verified on air":m.receptionStatus,dim},
                    {"Control candidates:",foreground}
                };
                const int detailX=portrait?3:split;
                const int width=w-detailX-2;
                string candidates;
                for(const auto& frequency:site.controls){
                    if(!candidates.empty() && (int(candidates.size()+2+frequency.size())>width ||
                        (!portrait && candidates.find("  ")!=string::npos))){
                        details.push_back({candidates,accent});
                        candidates.clear();
                    }
                    if(!candidates.empty())candidates+="  ";
                    candidates+=frequency;
                }
                if(!candidates.empty())details.push_back({candidates,accent});
                if(!site.lastHeard.empty())details.push_back({"Last verified: "+site.lastHeard,gold});
                details.push_back({"Calibration: "+to_string(m.calibrationSeconds())+"s / candidate",dim});
                int enabled=0;for(const auto& [id,a]:m.aliases)if(a.listening)++enabled;
                details.push_back({enabled?to_string(enabled)+" listening choices enabled":"Next: e > Talkgroups > enable listening",enabled?accent:gold});
                if(m.multiMode)details.push_back({"Multi: 2 voices within +/-660 kHz",gold});

                // Reserve the wrapped detail rows before sizing the portrait site list.
                vector<pair<string,int>> lines;
                for(const auto& [line,color]:details){
                    string rest=line;
                    while(!rest.empty()){
                        size_t n=min(rest.size(),size_t(width));
                        if(n<rest.size()){
                            auto space=rest.rfind(' ',n);
                            if(space!=string::npos && space>0)n=space;
                        }
                        lines.push_back({rest.substr(0,n),color});
                        rest.erase(0,n);
                        while(!rest.empty() && rest.front()==' ')rest.erase(0,1);
                    }
                }
                const int first=profileArea.y+4,end=profileArea.y+profileArea.h-2;
                const int edge=portrait?w-1:split;
                const int count=max(1,end-first-(portrait?int(lines.size())+2:0));
                const int start=max(0,selected-count+1);
                const int visible=min(int(sites.size())-start,count);
                for(int i=0;i<visible;++i){
                    int y=first+i,index=start+i,bg=index==selected?0x182e3b:background;
                    s.fill(1,y,edge-2,foreground,bg);
                    if(index==selected)s.text(1,y,">",accent,bg,true);
                    s.text(3,y,sites[index].name.substr(0,edge-5),foreground,bg);
                    siteRows.push_back(Hit{1,y,edge-2,static_cast<size_t>(index)});
                }
                s.scrollArrows(edge-1,first,count,start,sites.size());
                int y=portrait?first+visible+1:first-1;
                s.text(detailX,y++,"CONTROL / MHz",dim,background,true);
                for(const auto& [line,color]:lines){
                    if(y>=end)break;
                    s.text(detailX,y++,line,color);
                }
            } else {
                s.text(3,profileArea.y+3,"Select a manual listening profile.",foreground);
                s.text(3,profileArea.y+5,"Tap Profiles, then + New profile to begin.",accent);
                s.text(3,profileArea.y+6,"Enter controls in MHz and talkgroups as decimal IDs.",dim);
                s.text(3,profileArea.y+8,"Enable aliases, then press Start to listen.",dim);
            }
            if(!compactMenu)s.text(3,profileArea.y+profileArea.h-2,m.channelHint.substr(0,static_cast<size_t>(w-6)),dim);
        }
        if(m.infoKind) {
            vector<string> wrapped;
            int width=max(1,w-6);
            for(auto line:m.infoLines()) {
                while(static_cast<int>(line.size())>width) {
                    size_t split=line.rfind(' ',static_cast<size_t>(width));
                    if(split==string::npos || split==0)split=static_cast<size_t>(width);
                    wrapped.push_back(line.substr(0,split));line.erase(0,split);
                    while(!line.empty() && line[0]==' ')line.erase(0,1);
                }
                wrapped.push_back(line);
            }
            int count=max(1,profileArea.h-2);
            m.infoScroll=clamp(m.infoScroll,0,max(0,static_cast<int>(wrapped.size())-count));
            for(int i=0;i<count && m.infoScroll+i<static_cast<int>(wrapped.size());++i) {
                const auto& line=wrapped[m.infoScroll+i];
                bool heading=line=="WHO YOU MAY HEAR" || line=="CONTROL DETAILS" || line=="PROFILE DETAILS";
                int color=heading?accent:line.find("[Encrypted]")!=string::npos || line.find("[Partial encryption]")!=string::npos?gold:foreground;
                s.text(3,profileArea.y+1+i,line,color,background,heading);
            }
            s.scrollArrows(w-2,profileArea.y+1,count,m.infoScroll,wrapped.size());
            s.text(3,profileArea.y+profileArea.h-1," Lines "+to_string(m.infoScroll+1)+"-"+to_string(min(static_cast<int>(wrapped.size()),m.infoScroll+count))+"/"+to_string(wrapped.size())+" ",dim);
        }
        if(m.page==3) {
            int gap=w<=56?0:1;
            string button=m.infoKind?" Esc Back ":" ? Info ";int bx=w-static_cast<int>(button.size())-1-gap;
            const int infoRow=profileArea.y+(siteActions?profileArea.h-1:0);
            int left=siteActions?w-1:bx;
            if(m.combinedListening && !m.profileSelectorOpen && !m.infoKind && !m.wizard.active){
                string edit=" Edit ";left-=static_cast<int>(edit.size())+gap;
                s.text(left,profileArea.y,edit,accent,background,true);
                systemEditButton=Hit{left,profileArea.y,static_cast<int>(edit.size()),0};
            }
            s.text(bx,infoRow,button,accent,background,true);
            if(!m.infoKind)s.put(bx+1,infoRow,"?",gold,background,true,true);
            infoButton=Hit{bx,infoRow,static_cast<int>(button.size()),0};
            if(m.nativeInput && !m.offline && !m.infoKind && !m.profileSelectorOpen) {
                string label=" Recalibrate ";int rx=left-static_cast<int>(label.size())-gap;
                if(siteActions){
                    left=rx-14-gap;
                    receiverAction(left,profileArea.y);
                }
                bool available=m.profile() && !m.recalibrationPending && m.decoderState!="Calibrating";
                s.text(rx,profileArea.y,label,available?accent:dim,background,true);
                s.put(rx+3,profileArea.y,"c",available?gold:dim,background,true,true);
                recalibrateButton=Hit{rx,profileArea.y,static_cast<int>(label.size()),0};
            }
            if(siteActions){
                // Reserve the same header slot even when the RTL controls appear.
                const string label=" Profiles ";
                const int x=w<=56?11:12;
                s.text(x,profileArea.y,label,accent,background,true);
                profileShortcut=Hit{x,profileArea.y,static_cast<int>(label.size()),0};
            }
        }
        if(m.wizard.active) {
            s.box(profileArea.y,profileArea.h,true,m.touchDashboard?string("1 Profile Setup")+(compactMenu?" / "+to_string(m.wizard.field+1)+" of 7":""):"2 Profile Setup");
            for(int y=profileArea.y+1;y<profileArea.y+profileArea.h-1;++y)s.fill(1,y,w-2,foreground,background);
            hits.clear();siteRows.clear();aliasButtons.clear();infoButton.reset();recalibrateButton.reset();decoderButton.reset();audioTestButton.reset();navigation.reset();
            systemEditButton.reset();profileChoiceRows.clear();
            if(m.combinedListening){string cancel=" Cancel ";s.text(w-10,profileArea.y,cancel,accent,background,true);wizardCancelButton=Hit{w-10,profileArea.y,8,0};}
            const auto& z=m.wizard;
            if(z.selectingSite) {
                if(!compactMenu)s.text(3,profileArea.y+1,"SYSTEM EDIT / SITE SETUP",accent,background,true);
                if(!compactMenu)s.text(3,profileArea.y+2,z.draft.system+" / "+z.draft.name,foreground);
                int first=compactMenu?1:3;int count=max(1,profileArea.h-first-(compactMenu?1:2)),start=max(0,z.selectedSite-count+1);
                for(int i=start;i<=static_cast<int>(z.draft.sites.size()) && i<start+count;++i) {
                    int y=profileArea.y+first+i-start;bool selected=i==z.selectedSite;
                    string label=i==static_cast<int>(z.draft.sites.size())?"+ Add site":z.draft.sites[i].name;
                    s.text(3,y,(selected?"> ":"  ")+label,selected?gold:foreground,background,selected);
                    wizardSiteRows.push_back(Hit{1,y,w-2,static_cast<size_t>(i)});
                }
                s.scrollArrows(w-2,profileArea.y+first,count,start,z.draft.sites.size()+1);
                if(!compactMenu)s.text(3,profileArea.y+profileArea.h-2,"Up/Down choose site / Enter edit / Esc cancel",dim);
            } else {
            if(!compactMenu)s.text(3,profileArea.y+1,"PROFILE SETUP / "+to_string(z.field+1)+" of 7",accent,background,true);
            s.text(3,profileArea.y+(compactMenu?1:2),ProfileWizard::labels[z.field],foreground);
            auto value=z.values[z.field];if(value.size()>static_cast<size_t>(w-8))value=value.substr(value.size()-(w-8));
            editField=Hit{3,profileArea.y+(compactMenu?2:4),w-6,0};
            s.text(3,editField->y,"> "+value,gold);
            if(m.wizardPaused)s.text(3,editField->y+1,"Tap the field to resume",accent);
            if(z.error.empty() && !m.wizardPaused)s.text(3,profileArea.y+(compactMenu?3:6),z.field==3?"Range 24-1766 MHz / Example: 854.5625, 854.0125":z.field==6?"Blank = any P25 site / Example: BEE00/3AA/1/7":"Type to replace / Bksp edits / Prev goes back",dim);
            if(!compactMenu || !z.error.empty())s.text(3,profileArea.y+profileArea.h-2,(z.error.empty()?"Enter next/save / Esc cancels without saving":z.error).substr(0,w-6),z.error.empty()?dim:gold);
            }
        }
        if(!m.touchDashboard)s.text(w-12,profileArea.y+profileArea.h-1," < "+to_string(m.pagePosition()+1)+"/"+to_string(m.visiblePageOrder().size())+" > ",accent);
        string help=m.page==3?"Arrows site/page  Enter "+m.primaryAction()+"  c Recalibrate  ? Info  e Profile  \\ System Edit":m.page==2?"Up/Down select  Enter toggle mute  Left/Right page  q quit":"Left/Right page  Tab panel  e Profiles  q quit";
        if(m.infoKind)help="Up/Down scroll  Home/End  Enter "+string(m.infoKind==1?"Site Info":"Profile Info")+"  Esc back  q quit";
        else if(m.profileSelectorOpen)help="Up/Down choose  Enter select  ? Info  Esc back";
        if(!m.settingsOpen && !m.infoKind && !m.profileSelectorOpen && m.focus==0)help="Up/Down Volume +/-5%  Tab lower panel  Enter "+m.primaryAction()+"  Left/Right page  q quit";
        if(m.wizard.active)help=m.wizard.selectingSite?"Up/Down choose site  Enter edit  Esc cancel":"Enter next/save  Up previous field  Shift+Tab back  Esc cancel";
        if(m.combinedListening && !m.editor && !m.settingsOpen && !m.wizard.active && !m.infoKind && !m.profileSelectorOpen)help="Graph swipe: Volume / Tap Volume: Mute / Settings swipe: Up + Down - / Lower swipe: Pages";
        if(m.editor) {
            const auto& e=*m.editor;
            help=e.error.empty()?"EDIT "+m.settings[e.setting].name+" / Enter apply / Esc cancel / arrows move or choose":e.error+" / Enter retry / Esc cancel";
        }
        if(m.touchDashboard && !m.editor && !m.wizard.active && !m.infoKind && !m.profileSelectorOpen)help=m.settingsOpen?"Swipe settings / tap a field / Close returns":"Input > Rec: hold to start / tap to stop";
        if(m.audioAccessDialog) {
            for(int y=play.y+1;y<play.y+play.h-1;++y)s.fill(1,y,w-2);
            hits.clear();siteRows.clear();aliasButtons.clear();infoButton.reset();recalibrateButton.reset();decoderButton.reset();audioTestButton.reset();navigation.reset();
            vector<string> lines={"AUDIO ACCESS / "+m.audioAccessCard,
                m.audioAccessAction=="undo"?"Persistent access is configured. Undo restores active-session permissions.":"Audio access was denied while your seat session was inactive.",
                m.audioAccessAction=="undo"?"Background audio may stop again when switching to an unlogged-in TTY.":"Configure keeps this card's speaker AND microphone accessible to your account while inactive or logged out.",
                "Only this detected card is changed. Administrator password required after selection."};
            int y=play.y+1;
            for(auto line:lines) {
                while(!line.empty() && y<play.y+play.h-3) {
                    size_t width=static_cast<size_t>(w-6),count=min(width,line.size());
                    if(line.size()>width) {auto split=line.rfind(' ',width);if(split!=string::npos && split>0)count=split;}
                    s.text(3,y++,line.substr(0,count),gold);
                    line.erase(0,count);while(!line.empty() && line.front()==' ')line.erase(0,1);
                }
            }
            int row=play.y+play.h-2;
            string action=m.audioAccessAction=="undo"?" Undo persistent access ":" Configure persistent access ";
            s.text(3,row," Cancel ",m.audioAccessSelected?dim:gold,background,!m.audioAccessSelected);
            s.text(15,row,action,m.audioAccessSelected?gold:dim,background,m.audioAccessSelected);
            audioAccessCancel=Hit{3,row,8,0};audioAccessApply=Hit{15,row,static_cast<int>(action.size()),0};
            help="Arrows/Tab choose  Enter confirm  Esc cancel  q quit";
        }
        if(showEvents){
            const auto& area=dashboardEvents;
            m.eventScroll=clamp(m.eventScroll,0,max(0,static_cast<int>(simulation.events.size())-area.h));
            if(m.eventsExpanded)s.scrollArrows(w-1,area.y,area.h,m.eventScroll,simulation.events.size());
            s.text(1,area.y,m.eventsExpanded?"[-] Events":"[+] Events",accent,background,true);
            for(int i=0;i<area.h && i+m.eventScroll<static_cast<int>(simulation.events.size());++i){
                const auto& event=simulation.events[i+m.eventScroll];
                s.text(13,area.y+i,(event.time+" "+event.text).substr(0,w-14),event.state==1?accent:dim);
            }
        }else s.text(1,h-1,help.substr(0,static_cast<size_t>(w-2)),m.editor?gold:dim);
        if(m.touchDashboard && !m.settingsOpen && !profileMenu && m.editor && !m.headerEditing() && m.editor->setting>=4){
            int index=m.editor->setting;for(int row=0;row<panels[0].h;++row)s.fill(0,row,w,foreground,background);s.box(0,panels[0].h,true,"1 "+m.settings[index].name);int x=2;control(s,m,index,x,1,w-2);s.text(3,panels[0].h-1,"Enter set / Esc cancel",dim);canvasSpectrum.clear();spectrumTop=spectrumBottom=0;navigation.reset();recordingButton.reset();volumeButton.reset();decoderButton.reset();audioTestButton.reset();
        }
        return s;
    }
    void output(const Surface& surface,int profileMode=-2) {
        auto lines=surface.encoded(); string out="\033[?25l";
#ifdef BSDR_ANDROID
        out+="\033]777;busy;"+string(playbackBusy?"1":"0")+"\007";
        out+="\033]777;textlock;"+string(textSizeLocked?"1":"0")+"\007";
        out+="\033]777;recording;"+string(recordingOn?"1":"0")+"\007";
        out+="\033]777;aliases;"+to_string(aliasFontTop)+";"+to_string(aliasFontBottom)+";"+to_string(aliasLeft)+";"+to_string(aliasCount)+";"+to_string(surface.width)+";"+to_string(surface.height)+"\007";
        out+="\033]777;calls;"+to_string(surface.width)+";"+to_string(surface.height)+";"+to_string(callHeader)+";"+to_string(callBottom)+";"+to_string(callEdge)+";"+to_string(callCount)+";"+to_string(filterStart)+"\007";
        out+="\033]777;layout;"+to_string(surface.width)+";"+to_string(surface.height)+";"+to_string(panels[0].h)+";"+to_string(panels[1].y)+"\007";
        out+="\033]777;spectrum;"+to_string(surface.width)+";"+to_string(surface.height)+";"+to_string(spectrumTop)+";"+to_string(spectrumBottom)+";"+canvasSpectrum+"\007";
        if(profileMode!=previousProfileMode || pickerBelow!=previousPickerBelow){
            out+="\033]777;profile;"+to_string(profileMode)+(pickerBelow?";0\007":";1\007");
            previousProfileMode=profileMode;previousPickerBelow=pickerBelow;
        }
#else
        (void)profileMode;
#endif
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
#ifdef BSDR_ANDROID
            if(sequence=="\033[94~")return "redraw";
            if(sequence=="\033[95~")return "record-toggle";
            if(sequence=="\033[93;1~")return "panel-expand:1";
            if(sequence=="\033[93;0~")return "panel-expand:0";
            int hz=0,tuneUsed=0;
            if(sscanf(sequence.c_str(),"\033[96;%d~%n",&hz,&tuneUsed)==1 && tuneUsed==int(sequence.size()) && hz>=24000000 && hz<=1766000000)return "tune:"+to_string(hz);
            int level=0,levelUsed=0;
            if(sscanf(sequence.c_str(),"\033[92;%d~%n",&level,&levelUsed)==1 && levelUsed==static_cast<int>(sequence.size()) && level>=0 && level<=100)return "volume-set:"+to_string(level);
            if(sequence=="\033[98C")return "volume-up";
            if(sequence=="\033[98D")return "volume-down";
            int setting=0,delta=0,used=0;
            if(sscanf(sequence.c_str(),"\033[91;%d;%d~%n",&setting,&delta,&used)==2 && used==static_cast<int>(sequence.size()) && setting>=0 && setting<4 && delta!=0 && abs(delta)<=8)return "adjust"+to_string(setting)+":"+to_string(delta);
            if(sequence=="\033[99C") return "page-next";
            if(sequence=="\033[99D") return "page-previous";
#endif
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
    for(int first:{0,1,2}){
        Surface list(8,4);
        list.scrollArrows(6,1,2,first,4);
        assert((list.cells[14].text=="▲")== (first>0));
        assert((list.cells[22].text=="▼")== (first<2));
        list.scrollArrows(5,1,2,0,2);
        assert(list.cells[13].text!="▲" && list.cells[21].text!="▼");
    }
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
#ifdef BSDR_ANDROID
    rateModel.enableTouchLayout();
    assert(rateModel.autoRateLabel()==" Sample rate: 1.536 Msps (auto) ");
    rateInput.available=true;
    rateView.render(rateModel,rateSimulation,56,59,&rateInput);
    assert(rateModel.autoRateLabel()==" Sample rate: 2.048 Msps (auto) ");
    rateModel.settings[3].value="1.024";
    assert(rateModel.autoRateLabel().empty());
#endif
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
#ifdef BSDR_ANDROID
    Model swiped;swiped.page=3;swiped.focus=0;
    assert(swiped.key("page-next") && swiped.page==0 && swiped.focus==1);
    assert(swiped.key("page-previous") && swiped.page==3);
    swiped.focus=0;swiped.begin(0);auto swipeCursor=swiped.editor->cursor;
    assert(!swiped.key("page-next") && swiped.page==3 && swiped.editor->cursor==swipeCursor);
#endif
    {
        Model touch;touch.enableTouchLayout();
#ifdef BSDR_ANDROID
        assert(!touch.begin(0) && !touch.key("f") && !touch.editor);
        Model picker;
        picker.enableTouchLayout();picker.offline=true;picker.demoVisible=true;
        picker.settings[14].choices.push_back("Radio profile");
        assert(picker.begin(14) && picker.key("down") && picker.demoHighlighted());
        assert(picker.key("enter") && picker.demoRequested && picker.value("Profile")=="None");
        picker.demoRequested=false;
        assert(picker.begin(14) && picker.key("down") && picker.key("down"));
        assert(picker.key("enter") && picker.value("Profile")=="Radio profile");
        picker.demoVisible=false;
        assert(picker.begin(14) && picker.profileSelectorIndex==1 && !picker.demoHighlighted());
        assert(!picker.activatePrimary() && !picker.decoderToggleRequested);
        Model confirm;confirm.enableTouchLayout();confirm.nativeInput=true;
        confirm.page=3;assert(confirm.key("enter") && confirm.decoderToggleRequested && !confirm.profileLoadRequested);
        confirm.decoderToggleRequested=false;confirm.decoderState="Running";confirm.page=0;
        assert(confirm.key("enter") && confirm.decoderToggleRequested);
        confirm.decoderToggleRequested=false;confirm.decoderState="Calibrating";
        assert(confirm.key("enter") && confirm.decoderToggleRequested);
        View dashboard;Simulation demo;
        for(int width:{56,96}){
            for(const string state:{"Stopped","Running","Calibrating","Stopping"}){
                confirm.decoderState=state;
                auto screen=dashboard.render(confirm,demo,width,width==56?59:21);
                int row=dashboard.panels[0].h-1;
                assert(dashboard.decoderButton && dashboard.decoderButton->y==row);
                const auto& hit=*dashboard.decoderButton;
                string line;
                for(int col=0;col<width;++col){
                    const auto& cell=screen.cells[row*width+col].text;
                    line+=cell.size()==1?cell:" ";
                }
                assert(line.find(" Enter "+confirm.primaryAction())==size_t(hit.x));
                assert(line.find("Freq")!=string::npos && line.find("Freq")>=size_t(hit.x+hit.w));
                assert(screen.cells[row*width+width-5].text=="⚙");
            }
        }
        dashboard.render(touch,demo,56,59);
        assert(none_of(dashboard.hits.begin(),dashboard.hits.end(),[](const Hit& h){return h.setting==0;}));
        assert(touch.begin(14));dashboard.render(touch,demo,56,59);
        assert(dashboard.pickerBelow && dashboard.profileChoiceRows.empty());
        touch.key("enter");dashboard.render(touch,demo,56,59);
        assert(dashboard.pickerBelow && !touch.profileSelectorOpen);
        assert(touch.key("escape") && touch.profileSelectorOpen);
        assert(touch.key("escape") && !touch.profileSelectorOpen && touch.page==0);
#endif
        assert(touch.adjustedValue(0,2)=="853.52500" && touch.adjustedValue(1,2)=="30.0" && touch.adjustedValue(2,-2)=="-47");
        assert(touch.adjustedValue(3,1)=="1.024" && touch.adjustedValue(3,2)=="1.536");
        assert(bsdrSampleRateHz("Auto")==0 && bsdrSampleRateHz("2.048")==2048000);
        touch.nativeInput=true;assert(!touch.disabled(3) && touch.begin(3));touch.key("right");touch.key("enter");assert(touch.value("Sample rate")=="1.024");
        touch.decoderState="Running";assert(touch.disabled(3) && !touch.begin(3));touch.decoderState="Stopped";
        assert(touch.key("volume-up") && touch.volumeDelta==5);assert(touch.begin(1));assert(!touch.key("volume-up") && touch.volumeDelta==5);touch.key("escape");
#ifdef BSDR_ANDROID
        string tune="\033[96;162550000~";assert(nextKey(tune)=="tune:162550000");
        string invalidTune="\033[96;100~";assert(nextKey(invalidTune)=="ignored");
        string gesture="\033[91;3;-1~";assert(nextKey(gesture)=="adjust3:-1");gesture="\033[91;3;9~";assert(nextKey(gesture)=="ignored");gesture="\033[98C";assert(nextKey(gesture)=="volume-up");
#endif
    }
    {Model integerGain;integerGain.enableTouchLayout();integerGain.nativeInput=true;integerGain.settings[1].decimal=false;integerGain.settings[1].maximum=49;auto next=integerGain.adjustedValue(1,1);assert(next=="29");assert(integerGain.begin(1));integerGain.editor->pending=next;assert(integerGain.commit()&&integerGain.value("Gain")=="29");}
    assert(volumeNotches(65,66)==0 && volumeNotches(66,65)==1 && volumeNotches(65,64)==0 && volumeNotches(64,65)==1 && volumeNotches(0,100)==20);
#ifdef BSDR_ANDROID
    {string absolute="\033[92;71~";assert(nextKey(absolute)=="volume-set:71");Model live;live.enableTouchLayout();assert(live.key("volume-set:71")&&live.volumeTarget==71);live.begin(1);assert(!live.key("volume-set:81")&&live.volumeTarget==71);}
#endif
    Model reordered;reordered.settings[16].value="1423";
    reordered.page=3;reordered.key("right");assert(reordered.page==2);
    reordered.key("right");assert(reordered.page==0);
    reordered.key("left");assert(reordered.page==2);
    reordered.settingsOpen=true;assert(reordered.key("d"));
    reordered.key("1");reordered.key("1");reordered.key("2");reordered.key("3");assert(!reordered.commit());
    reordered.key("escape");
    Simulation simulation; View view;
    for(auto [w,h]:vector<pair<int,int>>{{80,20},{80,24},{100,30},{180,40},{220,60}}) {
        for(int page=0;page<3;++page) {
        m.settingsOpen=page==2; m.page=page==2?0:page;
        auto rendered=view.render(m,simulation,w,h);
        assert(view.hits.size()==(page==0?10:page==1?6:4));
        if(page!=2) {
            assert(view.audioTestButton && view.navigation);
            assert(view.audioTestButton->x+view.audioTestButton->w<=view.navigation->x);
#ifdef BSDR_ANDROID
            assert(view.panels[0].h>=5 && view.panels[0].h<=max(5,(h-1)/2));
            assert(view.panels[0].h+view.panels[1].h==h-1);
            assert(rendered.cells[view.navigation->x+1].text=="S");
            assert(rendered.cells[view.audioTestButton->x+1].text=="A");
#else
            assert(rendered.cells[view.navigation->x+2].text=="9");
            assert(rendered.cells[view.audioTestButton->x+2].text=="1" && rendered.cells[view.audioTestButton->x+3].text=="0");
#endif
            for(const auto& hit:view.hits) assert(hit.y!=0 || hit.x+hit.w<=view.audioTestButton->x);
        }
        for(size_t i=0;i<view.hits.size();++i) for(size_t j=i+1;j<view.hits.size();++j) {
            const auto& a=view.hits[i];const auto& b=view.hits[j];
            assert(a.y!=b.y || a.x+a.w<=b.x || b.x+b.w<=a.x);
        }
    }
    }
    {
        Model combined;combined.combinedListening=true;combined.page=3;
        assert(combined.visiblePageOrder()=="123");
        combined.key("right");assert(combined.page==0);combined.key("right");assert(combined.page==1);
        combined.key("right");assert(combined.page==3);combined.key("left");assert(combined.page==1);
        combined.page=0;combined.focus=1;combined.aliasFocus=true;combined.aliases={{109,{"Test alias",false}}};
        assert(combined.key("enter") && combined.aliases[109].listening);
        combined.aliasFocus=false;assert(combined.key("down") && combined.selected==1 && combined.aliasSelected==0);
        for(int width:{80,110,180}) {
            auto surface=view.render(combined,simulation,width,23);
            assert(view.recordingButton && view.audioTestButton && view.recordingButton->x+view.recordingButton->w<view.audioTestButton->x);
            assert(view.aliasButtons.size()==1 && view.aliasButtons[0].x==width-11 && view.aliasButtons[0].w==9);
            assert(none_of(view.hits.begin(),view.hits.end(),[](const Hit& h){return h.setting==8;}));
            vector<Hit> receiver;for(const auto& hit:view.hits)if(hit.setting<4)receiver.push_back(hit);
            assert(receiver.size()==4);
            for(size_t i=0;i<receiver.size();++i)for(size_t j=i+1;j<receiver.size();++j)assert(receiver[i].y!=receiver[j].y || receiver[i].x+receiver[i].w<=receiver[j].x);
            if(width==110){int lo=1000,hi=0;for(size_t i=1;i<receiver.size();++i){int gap=receiver[i].x-receiver[i-1].x-receiver[i-1].w;lo=min(lo,gap);hi=max(hi,gap);}assert(hi-lo<=1);}
            auto dot=view.recordingButton->x+view.recordingButton->w-2;assert(surface.cells[dot].fg==dim);
            combined.settings[8].value="On";surface=view.render(combined,simulation,width,23);assert(surface.cells[dot].fg==0xe65d65);combined.settings[8].value="Off";
        }
    }
    m.settingsOpen=false; m.focus=1; m.page=1;
    assert(m.key("f9") && m.settingsOpen);
    assert(!m.key("f") && !m.key("v") && !m.key("e") && !m.editor);
    assert(m.key("c") && m.settingsOpen && m.page==1 && m.focus==1);
    assert(!m.begin(6) && !m.key("f9")); m.key("escape");
    assert(m.settingsOpen && m.key("escape") && !m.settingsOpen);
    assert(m.page==1 && m.focus==1);
    assert(m.key("f9") && m.key("f9") && !m.settingsOpen);
    assert(m.key("f9") && m.key("c"));
    assert(!m.key("x") && !m.key("."));
    m.key("0");assert(!m.commit());m.key("escape");
    m.key("c");m.key("6");m.key("1");assert(!m.commit());m.key("escape");
    m.key("c");m.key("1");m.key("2");assert(m.commit() && m.calibrationSeconds()==12);
    assert(!m.key(" ") && !m.decoderToggleRequested);
    m.key("escape");
    m.focus=1; m.page=0; m.begin(4); m.editor->pending=string(48,'x');m.editor->cursor=48;
    view.render(m,simulation,80,24);
    assert(view.cursorShown && view.cursorX<79);
    assert(m.commit());
    view.render(m,simulation,80,24);
    assert(view.hits.size()==10);
    assert(m.key("right") && m.page==2 && m.key("right") && m.page==1 && m.focus==1);
    assert(m.key("u") && m.editor);
    m.key("right"); assert(m.page==1 && m.editor->pending=="On");
    m.key("escape"); assert(m.value("Pause")=="Off");
    m.key("left");m.key("left"); assert(m.page==0);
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
    assert(!m.key("p") && !m.decoderToggleRequested);
    m.page=0;assert(m.key(" ") && m.decoderToggleRequested);m.decoderToggleRequested=false;
    assert(m.begin(0) && !m.key(" ") && !m.decoderToggleRequested);m.key("escape");
    m.page=3;assert(m.begin(14) && m.profileSelectorOpen);
    assert(m.key(" ") && !m.profileSelectorOpen && !m.decoderToggleRequested);
    m.infoKind=1;assert(m.key(" ") && m.infoKind==2 && !m.decoderToggleRequested);m.infoKind=0;
    m.page=2;m.focus=1;m.aliases={{109,{"Test",true}}};
    assert(m.key(" ") && !m.aliases[109].listening && !m.decoderToggleRequested);
    m.page=3;assert(m.key("c") && m.recalibrateRequested);m.recalibrateRequested=false;
    assert(m.begin(0) && !m.key("c") && !m.recalibrateRequested);m.key("escape");
    m.page=3;assert(m.key(" ") && m.decoderToggleRequested);m.decoderToggleRequested=false;
    for(const string state:{"Starting","Running","Stopping","Stopped","Failed"}) {
        m.decoderState=state;auto screen=view.render(m,simulation,80,20);
        assert(view.decoderButton && view.audioTestButton);
        assert(view.decoderButton->x>=24);
        assert(view.decoderButton->x+view.decoderButton->w<=view.audioTestButton->x);
    }
    Model manualModel;ManualProfile manualProfile;manualProfile.name="Test";manualProfile.system="Test";manualProfile.calibrationSeconds=5;
    manualProfile.sites.push_back({"Site",{"851.0","852.0"},"","851.0"});
    manualModel.profiles.push_back(manualProfile);manualModel.settings[14].value="Test";
    assert(manualModel.calibrationSeconds()==5);
#ifdef BSDR_ANDROID
        { Model live=manualModel;live.enableTouchLayout();live.nativeInput=true;live.page=3;live.focus=1;
        live.profiles[0].sites.push_back({"Second",{"853.0"},"","853.0"});
        View view;Simulation sim;
        for(int width:{56,96}){
            view.render(live,sim,width,width==56?59:21);
            assert(view.decoderButton && view.recalibrateButton && view.systemEditButton && view.infoButton && view.profileShortcut);
            const auto& panel=view.panels[1];
            assert(view.infoButton->y==panel.y+panel.h-1);
            assert(view.profileShortcut->y==panel.y && view.profileShortcut->x+view.profileShortcut->w<view.decoderButton->x);
            assert(view.decoderButton->y==view.recalibrateButton->y && view.decoderButton->x>=14);
            assert(view.decoderButton->x+14<=view.recalibrateButton->x && view.recalibrateButton->x+13<=view.systemEditButton->x && view.systemEditButton->x+6<=width-1);
        }
        assert(live.playbackAfterScan("852.0")=="852.0" && live.playbackAfterScan("")=="851.0");
        {Model scan=live;scan.profiles[0].sites[0].start.clear();
         assert(scan.chosenControl().empty() && scan.playbackAfterScan("")=="851.0" && scan.controlChoices.empty());
         assert(scan.activatePrimary() && scan.page==0 && scan.siteStartPending);
         scan.page=3;scan.siteStartPending=false;scan.decoderState="Running";
         assert(scan.key("enter") && scan.page==0 && !scan.decoderToggleRequested && !scan.stopForSelection);
         scan.page=3;scan.key("down");scan.key("c");
         assert(scan.siteSelected==1 && scan.recalibrateRequested && scan.playbackAfterScan("")=="853.0");
         scan.showNowPlaying();assert(scan.page==0 && scan.focus==1 && !scan.aliasFocus);
        }
        live.tapSite(0);assert(live.page==0 && live.siteStartPending && !live.stopForSelection);
        live.siteStartPending=false;live.decoderState="Running";
        live.page=3;live.tapSite(0);assert(live.page==0 && !live.stopForSelection && !live.siteStartPending);
        live.page=3;
        live.key("down");assert(live.siteSelected==0 && live.highlightedSite()==1);
        live.tapSite(1);assert(live.page==0 && live.stopForSelection && live.siteStartPending && live.value("Frequency")=="853.0");
        live.siteStartPending=live.stopForSelection=false;
        live.settings[14].choices={"None","Test","Other"};live.demoVisible=false;
        live.begin(14);live.profileSelectorIndex=1;assert(live.selectProfileChoice() && !live.profileSelectionChanged && live.siteSelected==1);
        live.begin(14);live.profileSelectorIndex=2;assert(live.selectProfileChoice() && live.profileSelectionChanged && live.siteSelected==0); }
#endif
    auto manualKey=controlChoiceKey(manualProfile,manualProfile.sites[0]);
    manualModel.controlChoices[manualKey]="852.0";
    assert(manualModel.chosenControl()=="851.0");
    manualModel.controlNotes[manualKey]="852.0\trecalibrated";
    assert(manualModel.chosenControl()=="852.0");
    manualModel.controlChoices[manualKey]="853.0";manualModel.controlNotes[manualKey]="853.0\trecalibrated";
    assert(manualModel.chosenControl()=="851.0");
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
    assert(m.key("right") && m.page==1 && m.key("left") && m.page==2);
    auto aliasScreen=view.render(m,simulation,80,20);
    assert(view.aliasButtons.size()==2 && view.hits.size()==4);
    auto aliasText=[&] {string text;for(const auto& cell:view.render(m,simulation,100,24).cells)text+=cell.text;return text;};
    m.aliases[109].listening=true;m.settings[7].value="Off";m.decoderState="Running";
    simulation.rows={{"Fire",0,1,109,4}};
    assert(aliasText().find("Encrypted")!=string::npos);
    simulation.rows[0].state=1;assert(aliasText().find("Call")!=string::npos);
    m.settings[7].value="On";assert(aliasText().find("Global mute")!=string::npos);
    m.settings[7].value="Off";m.aliases[109].listening=false;
    assert(aliasText().find("Muted")!=string::npos);
    m.aliases[0]={"Other PSERN Talkgroups",true};simulation.rows[0].to=999;
    assert(aliasText().find("Call")!=string::npos);
    m.aliases.erase(0);
    assert(m.begin(0));auto prefs=m.aliasPreferences;
    assert(!m.key(" ") && m.aliasPreferences==prefs); // number editor does not trigger alias actions
    m.key("escape");
    cout<<"BSDR model/layout/input self-test passed\n";
}

int main(int argc,char** argv) {
#ifdef BSDR_ANDROID
    stopped=0;
#endif
    bsdr_pipeline::initialize();
    #ifdef BSDR_NATIVE
    #ifndef BSDR_ANDROID
    if(argc>1 && std::string(argv[1])=="--multi-worker")return bsdr_multi::workerMain(argc,argv);
#endif
#endif
    bool multi=false;std::string multiIq;
    bool offline=false;
    int fps=30,p25Phase=0,singleMode=0,singleHz=0;
    auto mhz=[](int hz){char text[20];snprintf(text,sizeof text,"%.6f",hz/1e6);return string(text);};
    bool live=false,decode=false,trunk=true,replay=false,loop=false;
    string input,groups,aliasFile,p25System,profileFile;
    string device="0";
    for(int i=1;i<argc;++i) {
        string arg=argv[i];
        if(arg=="--rtl") {live=true;decode=false;continue;}
        if(arg=="--multi") {multi=decode=live=true;continue;}
        if(arg=="--multi-iq" && i+1<argc){multiIq=argv[++i];multi=decode=live=true;continue;}
        if(arg=="--decode") {live=true;decode=true;continue;}
        if(arg=="--demo") {live=false;decode=false;continue;}
#ifdef BSDR_ANDROID
        if(arg=="--offline"){offline=true;continue;}
        if(arg=="--single" && i+2<argc){
            singleMode=atoi(argv[++i]);singleHz=atoi(argv[++i]);
            if(singleMode<1 || singleMode>3 || singleHz<24000000 || singleHz>1766000000)return 2;
            trunk=false;continue;
        }
#endif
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
                <<"--decode: native P25, initially stopped; Enter starts/stops; --conventional: fixed channel\n"
                <<"--multi: experimental control + two parallel voice VFOs, stereo within capture bandwidth\n"
                <<"--demo: simulated UI; --input FILE: audio replay; --replay IQ_JSON [--loop]\n"
                <<"--p25-system HEX11: optional manual WACN+SYSID+NAC for direct Phase 2 input\n"
                <<"--p25-phase auto|1|2: combined trunking (default), or direct carrier phase\n"
                <<"--profile INI: preview a manual P25 listening profile on Profile Setup\n"
                <<"--groups CSV: native talkgroup policy; --aliases TSV: BSDR talkgroup names\n"
                <<"--fps N: spectrum refresh target, 1-60 (default 30)\n"
                <<"--rtl: spectrum-only capture; --device INDEX (native) or INDEX_OR_SERIAL (--rtl)\n"
                <<"F9: full-screen Settings; F10: Audio Test; Enter: select/start/stop; Esc: cancel edit or return\n"
                <<"Tab/Shift+Tab or 1/2: panel; Left/Right: page; highlighted letter: edit\n"
                <<"Enter: apply; Esc: cancel; arrows: cursor/choice/row; q: quit\n"
                <<"Live mode requires receiver hardware or a replay file.\n";
            return 0;
        }
        cerr<<"Unknown option: "<<arg<<"\n"; return 2;
    }
    if(multi && (replay || !input.empty() || !trunk || !groups.empty() || p25Phase==2)) {
        cerr<<"--multi beta requires Phase 1 control trunking; audio/IQ replay, --conventional, --groups and Phase 2 control are unsupported\n";return 2;
    }
    try {
        Model model;
#ifdef BSDR_ANDROID
        model.enableTouchLayout();model.singleMode=singleMode;model.offline=offline;
#endif
        model.multiMode=multi;model.groupPolicy=groups; Simulation simulation; View view; view.fps=fps;
        // Installed examples are previews, never implicitly selected or tuned.
        if(!singleMode && (decode || !live || !profileFile.empty())) {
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
        if(singleMode && !decode){model.settings[0].value=mhz(singleHz);model.page=0;model.focus=0;}
        std::filesystem::path configPath;
        std::filesystem::path controlsPath;
        auto saveControls=[&] {
            if(controlsPath.empty())return;
            std::filesystem::create_directories(controlsPath.parent_path());
            auto tmp=controlsPath;tmp+=".tmp";std::ofstream out(tmp);
            for(const auto& [key,f]:model.controlChoices)out<<key<<'\t'<<f<<'\n';
            out.close();if(!out)throw runtime_error("Cannot save learned controls: "+tmp.string());
            std::filesystem::rename(tmp,controlsPath);
            auto notesPath=controlsPath.parent_path()/"control-origins.tsv";tmp=notesPath;tmp+=".tmp";
            std::ofstream notes(tmp);
            for(const auto& [key,note]:model.controlNotes)notes<<key<<'\t'<<note<<'\n';
            notes.close();if(!notes)throw runtime_error("Cannot save control origins: "+tmp.string());
            std::filesystem::rename(tmp,notesPath);
        };
        auto saveSettings=[&] {
            if(configPath.empty() || model.demoActive) return;
            std::filesystem::create_directories(configPath.parent_path());
            auto tmp=configPath;tmp+=".tmp";
            std::ofstream out(tmp);
            for(const auto& setting:model.settings) if(setting.name!="Calibration time" || model.calibrationTimeOverride) out<<setting.name<<'\t'<<(model.touchDashboard && setting.name=="Recording"?"Off":setting.value)<<'\n';
            if(model.combinedListening)out<<"Sample rate mode\t"<<(model.value("Sample rate")=="Auto"?"auto":"manual")<<'\n';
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
            model.liveInput=true; model.nativeInput=true;model.replayInput=replay;model.trunkFollowing=trunk;model.externalInput=!input.empty();
            model.settings[0].value="";model.settings[12].value="";model.page=3;model.focus=1; model.settings[3].value="1.536";
            model.settings[1].value="28";model.settings[1].decimal=false;model.settings[1].maximum=49;
            string configHome=getenv("XDG_CONFIG_HOME")?getenv("XDG_CONFIG_HOME"):string(getenv("HOME"))+"/.config";
            configPath=std::filesystem::path(configHome)/(singleMode?"bsdr/single.tsv":"bsdr/settings.tsv");
            std::ifstream saved(configPath); string line,savedSiteProfile,savedSiteName;bool savedRateMode=false;
            while(std::getline(saved,line)) {
                if(line=="Sample rate mode\tauto" || line=="Sample rate mode\tmanual"){savedRateMode=true;continue;}
                if(line.starts_with("Profile site\t") && line.size()<=1024) {
                    auto split=line.find('\t',13);
                    if(split!=string::npos) {savedSiteProfile=line.substr(13,split-13);savedSiteName=line.substr(split+1);}
                    continue;
                }
                auto tab=line.find('\t');if(tab==string::npos || line.size()>100) continue;
                for(size_t i=0;i<model.settings.size();++i) {
                    auto& item=model.settings[i];string value=line.substr(tab+1);
                    if(item.name!=line.substr(0,tab) || (i==3 && !model.combinedListening) || i==8 || i==9 || (i==14 && !profileFile.empty())) continue;
                    if(item.kind==Kind::Choice && find(item.choices.begin(),item.choices.end(),value)==item.choices.end()) continue;
                    model.editor=Editor{i,value.size(),value,"",false};model.commit();model.editor.reset();
                }
            }
            if(model.combinedListening && !savedRateMode)model.settings[3].value="Auto";
            controlsPath=configPath.parent_path()/"control-channels.tsv";
            std::ifstream controls(controlsPath);
            while(std::getline(controls,line)) {
                auto split=line.rfind('\t');if(split==string::npos || line.size()>4096)continue;
                auto frequency=line.substr(split+1);
                try {profileFrequency(frequency);model.controlChoices[line.substr(0,split)]=frequency;}catch(...){}
            }
            std::ifstream notes(controlsPath.parent_path()/"control-origins.tsv");
            while(std::getline(notes,line)) {
                auto last=line.rfind('\t');if(last==string::npos || line.size()>4096)continue;
                auto split=line.rfind('\t',last-1);if(split==string::npos)continue;
                auto origin=line.substr(last+1);if(origin!="manual" && origin!="calibrated" && origin!="recalibrated")continue;
                model.controlNotes[line.substr(0,split)]=line.substr(split+1);
            }
            // Restore the chosen site only within its own profile.
            if(const auto* p=model.profile();p && p->name==savedSiteProfile) {
                for(size_t i=0;i<p->sites.size();++i)if(p->sites[i].name==savedSiteName)model.siteSelected=static_cast<int>(i);
            }
            // An unrelated profile's global Frequency is never a learned site control.
            if(singleMode){model.settings[0].value=mhz(singleHz);model.page=0;model.focus=0;if(singleMode==3)model.settings[3].value="Auto";}
            else if(model.profile())model.settings[0].value=model.chosenControl();
            simulation.rows.clear();simulation.events.clear();
            NativeConfig config;config.device=device;config.input=input;config.groups=groups;config.trunk=trunk;config.singleMode=singleMode;config.signalHandler=stop;
            config.replay=replay;config.loop=loop;config.p25Phase=p25Phase;config.p25System=p25System;
            config.frequency=model.value("Frequency");config.gain=model.value("Gain");config.squelch=model.value("Squelch");
            config.volume=stoi(model.value("Volume"));config.muted=model.value("Mute")=="On";
            const char* stateHome=getenv("XDG_STATE_HOME");
            string home=getenv("HOME")?getenv("HOME"):".";
            auto stateDir=std::filesystem::path(stateHome?stateHome:home+"/.local/state")/"bsdr";
            std::filesystem::create_directories(stateDir/"recordings");
            config.recordings=(stateDir/"recordings").string();
            if(model.combinedListening)config.captureRateHz=bsdrSampleRateHz(model.value("Sample rate"));
            config.frameLog=(stateDir/"frames.log").string();
            int log=open((stateDir/"decoder.log").c_str(),O_WRONLY|O_CREAT|O_APPEND,0600);
            if(log>=0) {dup2(log,STDERR_FILENO);close(log);}
            #ifdef BSDR_ANDROID
            radio=make_unique<NativeReceiver>(config);
            if(offline)model.page=0;
            else decoder=static_cast<NativeReceiver*>(radio.get());
            #else
            if(multi)radio=make_unique<bsdr_multi::MultiReceiver>(config,multiIq);else radio=make_unique<NativeReceiver>(config); decoder=static_cast<NativeReceiver*>(radio.get());
            #endif
            simulation.log(offline?"Select an input device or open Sites":"Native receiver ready / Enter "+model.primaryAction(),2);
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
        const bool explicitAliases=!aliasFile.empty();
        const auto configDirectory=std::filesystem::path(getenv("XDG_CONFIG_HOME")?getenv("XDG_CONFIG_HOME"):string(getenv("HOME"))+"/.config")/"bsdr";
        const auto legacyAlias=configDirectory/"aliases.tsv";
#ifdef BSDR_ANDROID
        const auto lockPath=configDirectory/"text-size-locked";
        view.textSizeLocked=std::filesystem::exists(lockPath);
        const auto visibilityPath=configDirectory/"hide-demo";
        model.demoVisible=!replay && !std::filesystem::exists(visibilityPath);
        optional<Model> radioModel;
        unique_ptr<RtlInput> parkedRadio;
#endif
        auto& aliases=model.aliases;
        std::filesystem::path listeningPath;
        auto readAliases=[&](const std::filesystem::path& path) {
            std::ifstream in(path);string line;
            while(std::getline(in,line)) {auto split=line.find('\t');if(split==string::npos)continue;
                try {size_t end=0;int id=stoi(line.substr(0,split),&end);if(end==split && id>=0 && id<=65535)aliases[id].name=line.substr(split+1);}catch(...){}
            }
            auto prefs=path;prefs+=".listening.tsv";std::ifstream flags(prefs);int id,listen;
            while(flags>>id>>listen)if(id>=0 && id<=65535 && (listen==0 || listen==1))model.aliasPreferences[id]=listen!=0;
        };
        auto loadAliasScope=[&] {
            aliases.clear();model.aliasPreferences.clear();model.aliasPolicy.clear();model.policyAvailable=false;model.aliasSelected=0;
            if(model.demoActive)aliasFile=(std::filesystem::path(getenv("HOME"))/"demo/share/bsdr/profiles/aliases.tsv").string();
            else if(!explicitAliases)aliasFile=(model.profile()?systemAliasPath(configDirectory,*model.profile()):legacyAlias).string();
            listeningPath=aliasFile+".listening.tsv";readAliases(aliasFile);
            if(model.profile() && !explicitAliases) {
                for(const auto& entry:model.profile()->audience)if(!aliases.contains(entry.id))aliases[entry.id].name=entry.name;
                if(!aliases.contains(0))aliases[0].name="Other talkgroups";
            }
            for(auto& [id,alias]:aliases){if(!model.aliasPreferences.contains(id))model.aliasPreferences[id]=false;alias.listening=model.aliasPreferences[id];}
            model.settings[13].value=aliases.contains(model.talkgroup())?aliases[model.talkgroup()].name:"";
#ifdef BSDR_NATIVE
            if(decoder && !singleMode)decoder->setListeningDefaults(model.aliasPreferences);
#endif
        };
        auto saveAliases=[&] {
            if(aliasFile.empty())return;
            auto path=std::filesystem::path(aliasFile);if(!path.parent_path().empty())std::filesystem::create_directories(path.parent_path());
            auto tmp=path;tmp+=".tmp";std::ofstream out(tmp);
            for(const auto& [id,alias]:aliases)out<<id<<'\t'<<alias.name<<'\n';
            out.close();if(!out)throw runtime_error("Cannot save aliases");std::filesystem::rename(tmp,path);
        };
        auto saveListening=[&] {
            if(aliasFile.empty())return;
            if(!listeningPath.parent_path().empty())std::filesystem::create_directories(listeningPath.parent_path());
            auto tmp=listeningPath;tmp+=".tmp";std::ofstream out(tmp);
            for(auto [id,listen]:model.aliasPreferences)out<<id<<'\t'<<listen<<'\n';
            out.close();if(!out)throw runtime_error("Cannot save listening choices");std::filesystem::rename(tmp,listeningPath);
        };
        if(!singleMode)loadAliasScope();
        auto savedPreferences=model.aliasPreferences;
#ifdef BSDR_NATIVE
        string calibrationKey,calibrationSite;
        bool calibrationForced=false,calibrationResume=true;
        const ManualProfile* recalibrationProfile=nullptr;
        const SiteReference* recalibrationSite=nullptr;
        auto policyRetry=Clock::time_point{};
#endif
        Terminal terminal;
        signal(SIGINT,stop);signal(SIGTERM,stop);signal(SIGHUP,stop);
        auto nextTick=Clock::now()+chrono::milliseconds(1300);
        auto framePeriod=chrono::microseconds(1000000/fps);
        auto nextFrame=Clock::now();
        AdaptiveRefresh refresh;
        auto lastInput=Clock::now(); string buffer;
        auto audioStatusUntil=Clock::time_point{};
        bool tunePending=false;
        auto nextTune=Clock::now();
#ifdef BSDR_ANDROID
        session::Recording capture;
        model.settings[8].value="Off";
#endif
        while(!stopped) {
#ifdef BSDR_NATIVE
            if(singleMode && tunePending && decoder && Clock::now()>=nextTune && decoder->decoderState()=="Running"){
                string error=decoder->apply("Frequency",model.value("Frequency"));
                nextTune=Clock::now()+chrono::milliseconds(100);
                if(error.empty())tunePending=false;
                else {model.audioTestStatus=error;audioStatusUntil=Clock::now()+chrono::seconds(2);}
            }
#endif
            if(model.muteToggleRequested){
                model.muteToggleRequested=false;string next=model.value("Mute")=="On"?"Off":"On",error;
#ifdef BSDR_NATIVE
                if(decoder)error=decoder->apply("Mute",next);
#endif
                if(error.empty()){model.settings[7].value=next;saveSettings();}else model.audioTestStatus=error;
                audioStatusUntil=Clock::now()+chrono::seconds(3);refresh.request();
            }
            if(model.volumeDelta || model.volumeTarget) {
                int before=stoi(model.value("Volume"));int volume=model.volumeTarget?*model.volumeTarget:clamp(before+model.volumeDelta,0,100);model.volumeDelta=0;model.volumeTarget.reset();
                if(volume==before)continue;
                string error;
#ifdef BSDR_NATIVE
                if(decoder)error=decoder->apply("Volume",to_string(volume));
#endif
                if(error.empty()){model.settings[6].value=to_string(volume);saveSettings();androidFeedback("tick",volumeNotches(before,volume));if(!model.combinedListening)model.audioTestStatus="Volume: "+to_string(volume)+"%"+(model.value("Mute")=="On"?" / global mute On":"");else if(model.audioTestStatus.starts_with("Volume:"))model.audioTestStatus.clear();}
                else model.audioTestStatus=error;
                audioStatusUntil=Clock::now()+chrono::seconds(3);refresh.request();
            }
            if(savedPreferences!=model.aliasPreferences) {saveListening();savedPreferences=model.aliasPreferences;}
#ifdef BSDR_ANDROID
            if(view.textSizeRequested){
                view.textSizeRequested=false;
                std::error_code error;
                if(view.textSizeLocked)std::filesystem::remove(lockPath,error);
                else std::filesystem::create_directories(lockPath,error);
                if(!error)view.textSizeLocked=!view.textSizeLocked;
                else {model.audioTestStatus="Cannot save text size lock";audioStatusUntil=Clock::now()+chrono::seconds(3);}
                refresh.request();
            }
            if(model.demoVisibilityRequested){
                model.demoVisibilityRequested=false;
                std::error_code error;
                std::filesystem::create_directories(configDirectory,error);
                if(!error && !model.demoVisible)std::filesystem::remove(visibilityPath,error);
                else if(!error){std::ofstream flag(visibilityPath);flag<<"hidden";flag.close();if(!flag)error=std::make_error_code(std::errc::io_error);}
                if(!error)model.demoVisible=!model.demoVisible;
                else {model.audioTestStatus="Cannot save Demo visibility";audioStatusUntil=Clock::now()+chrono::seconds(3);}
                refresh.request();
            }
            if(decoder && (model.stopForSelection || model.profileSelectionChanged)){
                decoder->requestStop();
                decoder->takeCalibrationResult();
                decoder->controlRecoveryRequested=false;
                model.recalibrateRequested=model.recalibrationPending=model.decoderToggleRequested=false;
                calibrationForced=false;
                model.stopForSelection=false;
            }
            if(model.demoRequested && (!decoder || (decoder->finished() && !decoder->calibrating()))){
                model.demoRequested=false;
                radioModel=model;
                parkedRadio=std::move(radio);decoder=nullptr;
                model.demoActive=true;model.nativeInput=model.liveInput=false;
                model.settings[14].value="None";model.settings[0].value="853.50000";
                model.settings[8].value=capture.active()?"On":"Off";model.settings[9].value="Off";
                model.siteSelected=model.callScroll=model.selected=0;model.aliasFocus=false;
                simulation=Simulation{};loadAliasScope();savedPreferences=model.aliasPreferences;
                refresh.request();
            }
            if(model.demoActive && (model.profileSelectionChanged || !model.demoVisible)){
                bool selected=model.profileSelectionChanged,show=model.demoVisible,settings=model.settingsOpen;
                string choice=model.value("Profile");
                model=std::move(*radioModel);radioModel.reset();
                model.demoVisible=show;model.settingsOpen=settings;model.settings[8].value=capture.active()?"On":"Off";
                radio=std::move(parkedRadio);
                if(!offline)decoder=static_cast<NativeReceiver*>(radio.get());
                simulation.rows.clear();simulation.events.clear();
                if(selected){
                    model.settings[14].value=choice;model.previewSite(0);
                    model.settings[0].value=model.chosenControl();
                    model.page=choice=="None"?0:3;model.profileSelectionChanged=true;
                }else{loadAliasScope();savedPreferences=model.aliasPreferences;}
                refresh.request();
            }
#endif
            if(model.profileSelectionChanged) {model.profileSelectionChanged=false;
                loadAliasScope();savedPreferences=model.aliasPreferences;saveSettings();}
            if(model.importLegacy) {
                model.importLegacy=false;
                if(model.profile() && !explicitAliases){auto priorNames=std::filesystem::exists(aliasFile)?aliases:map<int,AliasEntry>{};auto priorChoices=std::filesystem::exists(listeningPath)?model.aliasPreferences:map<int,bool>{};readAliases(legacyAlias);for(const auto& [id,a]:priorNames)if(id!=0)aliases[id]=a;for(const auto& [id,listen]:priorChoices)if(id!=0)model.aliasPreferences[id]=listen;for(auto& [id,a]:aliases)a.listening=model.aliasPreferences[id];saveAliases();saveListening();savedPreferences=model.aliasPreferences;model.page=model.combinedListening?0:2;model.aliasFocus=model.combinedListening;model.focus=1;}
                else model.channelHint="Legacy import requires a profile without --aliases override";
            }
            #ifdef BSDR_NATIVE
            if(model.wizard.active && decoder && model.decoderState=="Failed")decoder->requestStop();
#endif
            if(model.wizard.save) {
                auto& z=model.wizard;z.save=false;
                try {
                    auto p=z.validated();
                    for(const auto& existing:model.profiles)if(existing.name==p.name && z.original.empty())throw ProfileFieldError(0,"Profile already exists; choose a different name");
                    auto path=configDirectory/"profiles"/(profileToken(p.name)+".ini");
                    // Preserve any existing user filename; installed examples are copied to user storage.
                    if(!z.original.empty() && std::filesystem::path(p.path).parent_path()==configDirectory/"profiles")path=p.path;
                    auto companion=path;companion.replace_extension(".audience.tsv");
                    if(!p.path.empty()){auto old=std::filesystem::path(p.path);old.replace_extension(".audience.tsv");if(old!=companion && std::filesystem::exists(old)){std::filesystem::create_directories(path.parent_path());std::filesystem::copy_file(old,companion,std::filesystem::copy_options::overwrite_existing);}}
                    writeProfile(p,path);p.path=path.string();
                    bool replaced=false;for(auto& existing:model.profiles)if(existing.name==p.name){existing=p;replaced=true;break;}
                    if(!replaced){model.profiles.push_back(p);model.settings[14].choices.push_back(p.name);}
                    model.settings[14].value=p.name;model.siteSelected=z.siteIndex;model.settings[0].value=model.chosenControl();
                    loadAliasScope();savedPreferences=model.aliasPreferences;saveSettings();z.active=false;
                    model.page=model.combinedListening?0:2;model.aliasFocus=model.combinedListening;model.focus=1;model.channelHint="Profile saved / enable talkgroups, then Enter Start on Profile Setup";
                }catch(const ProfileFieldError& e){z.reject(e);}catch(const std::exception& e){z.error=e.what();}
            }
            if(model.profileLoadRequested) {
                model.profileLoadRequested=false;
                const auto& sites=model.sites();
                if(model.nativeInput && model.decoderState!="Stopped")model.channelHint="Stop the decoder with Enter before loading a site";
                else if(sites.empty())model.channelHint="Choose a manual profile first";
                else {
                    const auto& site=sites[clamp(model.siteSelected,0,static_cast<int>(sites.size())-1)];
                    auto chosen=model.chosenControl();
                    if(chosen.empty()) {
                        model.settings[0].value="";saveSettings();
                        model.channelHint=model.offline?"No saved control / site saved":"No saved control / Enter Start scans all candidates";
                    } else {
#ifdef BSDR_NATIVE
                        string error=decoder?decoder->apply("Frequency",chosen,0):"";
                        if(!error.empty())model.channelHint=error;
                        else
#endif
                        {
                            model.settings[0].value=chosen;saveSettings();
                            model.channelHint="Loaded "+site.name+" / "+chosen+" MHz / Enter Start";
                        }
                    }
                }
            }
#ifdef BSDR_NATIVE
            if(decoder && !singleMode)decoder->setListeningDefaults(model.aliasPreferences);
            if(decoder && !singleMode && Clock::now()>=policyRetry) {
                policyRetry=Clock::now()+chrono::milliseconds(500);
                const auto& actual=decoder->listeningPolicies();
                for(auto [id,listen]:model.aliasPreferences)
                    if(!actual.contains(id) || actual.at(id)!=listen)decoder->listen(id,listen);
            }
            if(decoder && decoder->finished() && !decoder->calibrating()) {
                const auto* site=model.selectedSite();decoder->setSiteControls(site?site->controls:vector<string>{},site?site->identity:"");
                if(model.siteStartPending){
                    model.siteStartPending=false;
                    model.decoderToggleRequested=true;
                }
            }
            if(decoder)model.receptionStatus=multi?"Multi control / see Events for grants":decoder->receptionStatus;
            if(decoder && decoder->controlRecoveryRequested && !multi && model.decoderState=="Running" && model.profile() && !model.recalibrationPending && !decoder->calibrating()) {
                decoder->controlRecoveryRequested=false;model.recalibrateRequested=true;
                simulation.log("Control lost for 15 seconds / checking all site candidates",4);
            }
            if(model.recalibrateRequested) {
                model.recalibrateRequested=false;
                if(!decoder || !input.empty())model.channelHint="Recalibrate requires a live RF profile";
                else if(!model.profile() || !model.selectedSite())model.channelHint="Choose a profile and site before recalibrating";
                else if(decoder->calibrating() || model.recalibrationPending)model.channelHint="Calibration already in progress / Enter Cancel";
                else {
                    recalibrationProfile=model.profile();recalibrationSite=model.selectedSite();
                    auto state=decoder->decoderState();
                    const bool wasRunning=state=="Running" || state=="Starting";
                    calibrationResume=model.liveSiteSelection() || wasRunning;
                    model.recalibrationPending=true;
                    model.channelHint="Stopping receiver for recalibration / Enter Cancel";
                    if(wasRunning)decoder->requestStop();
                }
            }
            if(model.recalibrationPending && decoder && decoder->finished()) {
                calibrationKey=controlChoiceKey(*recalibrationProfile,*recalibrationSite);calibrationSite=recalibrationSite->name;
                calibrationForced=true;
                if(decoder->beginCalibration(recalibrationSite->controls,model.calibrationSeconds(),model.value("Gain"),model.value("Squelch"))) {
                    model.recalibrationPending=false;
                    if(model.liveSiteSelection()){
                        if(model.page==3 && !model.infoKind && !model.profileSelectorOpen)model.showNowPlaying();
                    }else {model.page=3;model.focus=1;}
                    model.channelHint="Recalibrating all candidates / Enter Cancel / saved choice retained until success";
                    simulation.log("Recalibrating "+recalibrationProfile->system+" / "+recalibrationSite->name,2);
                } else {model.recalibrationPending=false;calibrationForced=false;model.channelHint="Could not start recalibration / previous choice retained";}
            }
            if(decoder)if(auto result=decoder->takeCalibrationResult()) {
                for(const auto& score:decoder->controlScores())simulation.log("Calibration "+score.frequency+" MHz / "+to_string(score.observations)+" valid observations / "+to_string(score.good)+" good / "+to_string(score.bad)+" bad",2);
                const string playback=model.playbackAfterScan(*result);
                if(result->empty()) {
                    model.channelHint=calibrationForced?"Recalibration failed / no valid P25 control / previous choice retained":"Calibration failed / no valid P25 control found / Enter retry";
                    model.settings[0].value=calibrationForced?model.chosenControl():"";saveSettings();
                    if(!playback.empty())model.channelHint="No valid control / listening on "+playback+" MHz";
                    simulation.log(model.channelHint,4);
                } else {
                    model.controlChoices[calibrationKey]=*result;model.controlNotes[calibrationKey]=*result+(calibrationForced?"\trecalibrated":"\tcalibrated");saveControls();
                    model.settings[0].value=*result;saveSettings();
                    model.channelHint="Calibrated "+calibrationSite+" / "+*result+" MHz";
                    simulation.log(model.channelHint,2);
                }
                if(model.liveSiteSelection() && model.page==3 && !model.infoKind && !model.profileSelectorOpen)
                    model.showNowPlaying();
                // A Cancel tap on the final scan frame must not become a new Start.
                if(model.decoderToggleRequested)model.decoderToggleRequested=false;
                else if(!playback.empty() && (!calibrationForced || calibrationResume) && decoder->finished())
                    decoder->toggle(playback,model.value("Gain"),model.value("Squelch"),stoi(model.value("Volume")),model.value("Mute")=="On");
                else if(!result->empty())model.channelHint+=" / stopped / Enter Start";
                calibrationForced=false;calibrationResume=true;
                calibrationKey.clear();calibrationSite.clear();
            }
            if(model.decoderToggleRequested) {
                model.decoderToggleRequested=false;
                if(model.recalibrationPending) {
                    model.recalibrationPending=false;calibrationForced=false;model.channelHint="Recalibration cancelled / previous choice retained";
                } else if(decoder && decoder->calibrating()) {
                    decoder->cancelCalibration();model.channelHint=calibrationForced?"Recalibration cancelled / previous choice retained":"Calibration cancelled / no control saved";
                } else if(decoder && decoder->decoderState()!="Stopped" && decoder->decoderState()!="Failed") {
                    decoder->toggle(model.value("Frequency"),model.value("Gain"),model.value("Squelch"),stoi(model.value("Volume")),model.value("Mute")=="On");
                } else if(decoder && input.empty() && model.profile() && model.selectedSite()) {
                    const auto* profile=model.profile();const auto* site=model.selectedSite();
                    auto chosen=model.chosenControl();model.settings[0].value=chosen;saveSettings();
                    if(chosen.empty()) {
                        calibrationForced=false;calibrationResume=true;
                        calibrationKey=controlChoiceKey(*profile,*site);calibrationSite=site->name;
                        if(decoder->beginCalibration(site->controls,model.calibrationSeconds(),model.value("Gain"),model.value("Squelch"))) {
                            if(!model.touchDashboard)model.page=3;
                            model.focus=1;model.channelHint="Control calibration / "+to_string(model.calibrationSeconds())+"s per candidate / Enter Cancel";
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
            if(model.recordingToggleRequested){
                model.recordingToggleRequested=false;string next=model.value("Recording")=="On"?"Off":"On",error;
#ifdef BSDR_ANDROID
                error=capture.active()?capture.finish():capture.begin();
                next=capture.active()?"On":"Off";
                model.settings[8].value=next;
                refresh.request();
#elif defined(BSDR_NATIVE)
                if(decoder)error=decoder->apply("Recording",next,0);
#endif
                if(error.empty()){model.settings[8].value=next;simulation.log("Recording: "+next,0);androidFeedback(next=="On"?"start":"stop");}
                else {simulation.log(error,4);model.audioTestStatus=error;audioStatusUntil=Clock::now()+chrono::seconds(8);}
            }
            if(model.audioTestRequested) {
                model.audioTestRequested=false;
#ifdef BSDR_NATIVE
                if(audioTest.start(stoi(model.value("Volume")),model.value("Mute")=="On")) model.audioTestStatus="Audio Test: checking output / repairing routing / testing tones";
#else
                model.audioTestStatus="Audio Test requires the native BSDR build";
#endif
                audioStatusUntil=Clock::now()+chrono::seconds(8);
            }
#ifdef BSDR_NATIVE
            if(model.audioAccessRequested) {
                model.audioAccessRequested=false;
                if(audioTest.changeAccess(model.audioAccessAction,model.audioAccessCard)) {
                    model.audioTestStatus="Audio access: authenticate in the password popup; Esc in the popup cancels";
                    audioStatusUntil=Clock::now()+chrono::seconds(8);
                }
            }
            audioTest.observeAccess();
            model.audioTestActive=audioTest.active();
            if(!model.audioTestActive && !model.editor && !model.wizard.active && !model.settingsOpen) {
                auto offer=audioTest.takePermissionOffer();
                auto first=offer.find('\t'),second=offer.find('\t',first==string::npos?0:first+1);
                if(first!=string::npos && second!=string::npos) {
                    model.audioAccessAction=offer.substr(0,first);model.audioAccessCard=offer.substr(first+1,second-first-1);
                    model.audioAccessDialog=true;model.audioAccessSelected=false;
                }
            }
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
                    const auto& policies=decoder->listeningPolicies();
                    if(!refresh.enabled || model.aliasPolicy!=policies){model.aliasPolicy=policies;refresh.request();}
                    model.policyAvailable=!model.aliasPolicy.empty();
                    vector<Row> rows;
                    double center=decoder->frequencyMHz()>0?decoder->frequencyMHz():model.frequencyMHz();
                    for(const auto& call:decoder->calls) {
                        string name=call.target>0 && aliases.contains(call.target)?aliases[call.target].name:call.name;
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
#ifdef BSDR_ANDROID
                if(capture.active()){
                    auto error=capture.frame(model,simulation,radio && radio->frequencyMHz()>0?radio->frequencyMHz():model.frequencyMHz());
                    if(!error.empty()){
                        model.settings[8].value="Off";simulation.log(error,4);
                        model.audioTestStatus=error;audioStatusUntil=Clock::now()+chrono::seconds(8);refresh.request();
                    }
                }
#endif
                uint64_t revision=simulation.revision+static_cast<uint64_t>(simulation.tick);
                auto mix=[&](uint64_t n){revision^=n+0x9e3779b97f4a7c15ULL+(revision<<6)+(revision>>2);};
                if(refresh.enabled) {
#ifdef BSDR_ANDROID
                    // Demo PSD is animated even when the call table hasn't changed.
                    if(!radio)refresh.request();
#endif
                    if(radio){mix(radio->spectrum.frames);mix(hash<string>{}(radio->message));}
                    mix(hash<string>{}(model.audioTestStatus));mix(model.audioTestActive);mix(model.audioAccessDialog);mix(model.audioAccessSelected);
                    for(const auto& row:simulation.rows){mix(hash<string>{}(row.name));mix(row.from);mix(row.to);mix(row.state);mix(hash<double>{}(row.offset));}
                }
                if(refresh.due(Clock::now(),revision,w,h,fps)) {
                    auto began=Clock::now();view.output(view.render(model,simulation,w,h,radio.get()),model.touchEditorMode());
                    refresh.completed(began,Clock::now());bsdr_pipeline::add(bsdr_pipeline::renders);
                } else bsdr_pipeline::add(bsdr_pipeline::skips);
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
                if(key=="record-toggle"){if(!model.editor&&!model.wizard.active)model.recordingToggleRequested=true;continue;}
                if(key=="redraw"){view.previous.clear();view.lastWidth=view.lastHeight=0;view.previousProfileMode=-4;refresh.request();continue;}
                refresh.request();
#ifdef BSDR_ANDROID
                if(key.starts_with("tune:")){
                    if(singleMode){
                        singleHz=stoi(key.substr(5));
                        model.settings[0].value=mhz(singleHz);
                        tunePending=model.decoderState=="Starting" || model.decoderState=="Running";
                    }
                    continue;
                }
                if(key=="panel-expand:1" || key=="panel-expand:0"){model.auxiliaryPanelOpen=key=="panel-expand:1";continue;}
#endif
                if(key=="q" && !model.editor && !model.wizard.active) { stopped=1; break; }
                bool gestureAdjustment=false;int gestureStepCount=1;
                if(key.starts_with("adjust")){
                    if(!model.combinedListening || model.editor || model.settingsOpen || model.wizard.active || model.audioAccessDialog)continue;
                    int index=0,steps=0;if(sscanf(key.c_str(),"adjust%d:%d",&index,&steps)!=2)continue;
                    try {
                        if(model.disabled(index))throw invalid_argument(index==3?(model.replayInput?"Recorded IQ sample rate is fixed":"Stop reception before changing sample rate"):"Setting unavailable");
                        auto next=model.adjustedValue(index,steps);int priorFocus=model.focus,priorPage=model.page;bool priorAlias=model.aliasFocus;
                        if(!model.begin(index))continue;model.editor->pending=next;model.editor->cursor=next.size();
                        model.focus=priorFocus;model.page=priorPage;model.aliasFocus=priorAlias;key="enter";gestureAdjustment=true;gestureStepCount=abs(steps);
                    }catch(const exception& e){model.audioTestStatus=e.what();audioStatusUntil=Clock::now()+chrono::seconds(3);continue;}
                }
                // Header swipes and taps share the normal commit, decoder and save path.
                if(model.touchDashboard && view.callHeader>0 && key.starts_with("mouse")){
                    int button,x,y;char action;
                    if(sscanf(key.c_str(),"mouse%d;%d;%d%c",&button,&x,&y,&action)==4 &&
                       action=='M' && y==view.callHeader && (button==0 || button==66 || button==67)){
                        for(const auto& hit:view.hits){
                            if(hit.y!=y-1 || x-1<hit.x || x-1>=hit.x+hit.w)continue;
                            if(hit.setting!=4 && hit.setting!=5 && hit.setting!=9)continue;
                            if(model.editor && model.editor->setting!=hit.setting)break;
                            if(hit.setting==4){
                                if(model.headerEditing()){
                                    if(button==0){
                                        int offset=x-1-hit.x-(view.lastWidth<=56?4:7);
                                        if(offset>=0){
                                            model.editor->cursor=min(model.editor->pending.size(),size_t(view.filterOffset+offset));
                                            model.editor->replace=false;
                                        }
                                    }else model.key(button==66?"right":"left");
                                    key.clear();
                                }
                                break;
                            }
                            if(!model.editor && !model.begin(hit.setting))break;
                            if(button!=0 || !view.editField)model.key(button==67?"left":"right");
                            key="enter";
                            break;
                        }
                        if(key.empty())continue;
                    }
                }
                if(key.starts_with("mouse")) {
                    int button=0,x=0,y=0;char action=0;
                    int parsed=sscanf(key.c_str(),"mouse%d;%d;%d%c",&button,&x,&y,&action);
                    if(parsed==4 && (button==64 || button==65) && action=='M' && !model.editor){
                        if(model.touchDashboard && model.settingsOpen){model.key(button==65?"down":"up");continue;}
                        if(model.touchDashboard && model.page==3){
                            const auto& area=view.panels[view.pickerBelow?1:0];
                            if(y-1<area.y || y-1>=area.y+area.h)continue;
                        }
                        if(view.dashboardEvents.h && y-1>=view.dashboardEvents.y && y-1<view.dashboardEvents.y+view.dashboardEvents.h){
                            if(model.eventsExpanded)model.eventScroll=clamp(model.eventScroll+(button==65?1:-1),0,max(0,static_cast<int>(simulation.events.size())-view.dashboardEvents.h));
                            continue;
                        }

                        if(!model.wizard.active || model.wizard.selectingSite){
                            model.focus=1;
                            if(model.combinedListening && model.page==0)model.aliasFocus=view.aliasAt(x-1,y-1);
                            // Touch selection follows the finger. Text scrolling and desktop wheels keep their direction.
                            const bool selecting=model.touchDashboard && !model.infoKind;
                            model.key((button==65)!=selecting?"down":"up");
                        }
                        continue;
                    }
                    if(parsed==4 && button==0 && action=='M' && model.touchDashboard && model.editor){
                        const auto& field=view.editField;
                        if(!field || y-1!=field->y || x-1<field->x || x-1>=field->x+field->w)
                            model.key("escape");
                        continue;
                    }
                    if(parsed==4 && button==0 && action=='M' && model.wizard.active){
                        --x;--y;
                        if(view.wizardCancelButton && y==view.wizardCancelButton->y && x>=view.wizardCancelButton->x && x<view.wizardCancelButton->x+view.wizardCancelButton->w)model.key("escape");
                        else if(model.touchDashboard && !model.wizard.selectingSite && view.editField){
                            const auto& field=*view.editField;
                            model.wizardPaused=y!=field.y || x<field.x || x>=field.x+field.w;
                        }
                        else if(model.wizard.selectingSite)for(const auto& hit:view.wizardSiteRows)if(y==hit.y && x>=hit.x && x<hit.x+hit.w){model.wizard.selectedSite=static_cast<int>(hit.setting);model.key("enter");break;}
                        continue;
                    }
                    if(parsed==4 && button==0 && action=='M' && !model.editor && !model.wizard.active) {
                        --x;--y;
                        if(model.audioAccessDialog) {
                            auto hit=[&](const optional<Hit>& item){return item && y==item->y && x>=item->x && x<item->x+item->w;};
                            if(hit(view.audioAccessCancel))model.key("escape");
                            else if(hit(view.audioAccessApply)) {model.audioAccessSelected=true;model.key("enter");}
                            continue;
                        }
                        auto menuHit=[&](const optional<Hit>& hit){return hit && y==hit->y && x>=hit->x && x<hit->x+hit->w;};
                        if(view.dashboardEvents.h && y>=view.dashboardEvents.y && y<view.dashboardEvents.y+view.dashboardEvents.h){
                            model.eventsExpanded=!model.eventsExpanded;
                            model.eventScroll=0;
                            continue;
                        }
                        if(menuHit(view.textSizeButton)){view.textSizeRequested=true;continue;}
                        if(menuHit(view.demoVisibility)){model.demoVisibilityRequested=true;continue;}
                        if(menuHit(view.siteShortcut)){
                            model.page=3;model.focus=1;model.siteCursor=-1;
                            model.eventsExpanded=false;model.aliasFocus=false;
                            continue;
                        }
                        if(menuHit(view.profileShortcut)){model.begin(14);continue;}
                        if(view.systemEditButton && y==view.systemEditButton->y && x>=view.systemEditButton->x && x<view.systemEditButton->x+view.systemEditButton->w){model.key("\\");continue;}
                        bool profileClicked=false;for(const auto& hit:view.profileChoiceRows)if(y==hit.y && x>=hit.x && x<hit.x+hit.w){model.profileSelectorIndex=static_cast<int>(hit.setting);model.key("enter");profileClicked=true;break;}if(profileClicked)continue;
                        if(view.decoderButton && y==view.decoderButton->y && x>=view.decoderButton->x && x<view.decoderButton->x+view.decoderButton->w) {model.activatePrimary();continue;}
                        if(view.volumeButton && y==view.volumeButton->y && x>=view.volumeButton->x && x<view.volumeButton->x+view.volumeButton->w){model.muteToggleRequested=true;continue;}
                        if(view.recordingButton && y==view.recordingButton->y && x>=view.recordingButton->x && x<view.recordingButton->x+view.recordingButton->w){model.recordingToggleRequested=true;continue;}
                        if(view.audioTestButton && y==view.audioTestButton->y && x>=view.audioTestButton->x && x<view.audioTestButton->x+view.audioTestButton->w) {model.key("f10");continue;}
                        if(view.navigation && y==view.navigation->y && x>=view.navigation->x && x<view.navigation->x+view.navigation->w) {model.key("f9");continue;}
                        if(view.infoButton && y==view.infoButton->y && x>=view.infoButton->x && x<view.infoButton->x+view.infoButton->w) {model.key(model.infoKind?"escape":"?");continue;}
                        if(menuHit(view.recalibrateButton)){model.key("c");continue;}
                        // Explicit controls above take priority over confirming the highlighted row.
                        const auto& panel=view.panels[1];
                        if(view.pickerBelow && !model.settingsOpen && !model.infoKind &&
                           y>=panel.y && y<panel.y+panel.h){
                            if(model.profileSelectorOpen){model.key("enter");continue;}
                            if(model.page==3 && !model.sites().empty()){
                                // Enter can toggle reception. A site tap must use the selected-site path.
                                model.tapSite(clamp(model.highlightedSite(),0,int(model.sites().size())-1));
                                continue;
                            }
                        }
                        bool siteClicked=false;
                        for(const auto& hit:view.siteRows)if(y==hit.y && x>=hit.x && x<hit.x+hit.w) {
                            model.tapSite(static_cast<int>(hit.setting));siteClicked=true;break;
                        }
                        if(siteClicked)continue;
                        bool aliasClicked=false;
                        for(const auto& hit:view.aliasButtons)if(y==hit.y && x>=hit.x && x<hit.x+hit.w) {
                            model.focus=1;model.aliasFocus=model.combinedListening;model.aliasSelected=static_cast<int>(hit.setting);model.key("enter");aliasClicked=true;break;
                        }
                        if(aliasClicked)continue;
                        if(model.touchDashboard && view.callHeader && y>=view.callHeader && y<view.callBottom && x<view.callEdge)continue;
                        if(model.combinedListening && model.page==0 && y>=view.panels[1].y && y<view.panels[1].y+view.panels[1].h)model.aliasFocus=view.aliasAt(x,y);
                        for(int i=0;i<2 && !model.settingsOpen;++i) if(y>=view.panels[i].y && y<view.panels[i].y+view.panels[i].h) model.focus=i;
                        for(const auto& hit:view.hits) if(y==hit.y && x>=hit.x && x<hit.x+hit.w) {model.begin(hit.setting);break;}
                    }
                } else {
                    optional<size_t> editing=model.editor?optional<size_t>(model.editor->setting):nullopt;
                    string previousValue=editing?model.settings[*editing].value:"";
                    string priorWizardNumber=model.wizard.active&&!model.wizard.selectingSite&&model.wizard.field==3?model.wizard.values[3]:"";
                    bool wizardNumber=model.wizard.active&&!model.wizard.selectingSite&&model.wizard.field==3;
                    model.key(key);
                    if(wizardNumber && model.wizard.active && model.wizard.field==3 && priorWizardNumber!=model.wizard.values[3])androidFeedback("tick");
                    if(gestureAdjustment && model.editor){model.audioTestStatus=model.editor->error;model.editor.reset();audioStatusUntil=Clock::now()+chrono::seconds(3);continue;}
                    if(editing && !model.editor && key=="enter") {
                        const auto& s=model.settings[*editing];
#ifdef BSDR_NATIVE
                        if(decoder && s.value!=previousValue) {
                            uint32_t tg=0;
                            // Hold the first displayed call on the read-only dashboard.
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
                            if(!visible.empty()) tg=visible[clamp(model.touchDashboard?model.callScroll:model.selected,0,static_cast<int>(visible.size())-1)]->to;
                            string error=(s.name=="Calibration time" || s.name=="Panel order")?"":decoder->apply(s.name,s.value,tg);
                            if(!error.empty()) {model.settings[*editing].value=previousValue;simulation.log(error,4);if(gestureAdjustment){model.audioTestStatus=error;audioStatusUntil=Clock::now()+chrono::seconds(3);}continue;}
                        }
#endif
                        if(s.value!=previousValue){
                            if(s.name=="Recording")androidFeedback(s.value=="On"?"start":"stop");
                            else if(*editing==5 || *editing==9)androidFeedback("tick");
                            else if(s.kind==Kind::Number || *editing==3)androidFeedback("tick",gestureAdjustment?gestureStepCount:1);
                        }
                        if(s.name=="Talkgroup") {
                            int id=stoi(s.value);model.settings[13].value=aliases.contains(id)?aliases[id].name:"";
                        } else if(s.name=="Name") {
                            int id=model.talkgroup();
                            if(s.value.empty()) {aliases.erase(id);model.aliasPreferences[id]=false;}
                            else {aliases[id].name=s.value;if(!model.aliasPreferences.contains(id))model.aliasPreferences[id]=false;aliases[id].listening=model.aliasPreferences[id];}
                            saveAliases();
                        }
                        if(s.name=="Frequency" && model.profile() && model.selectedSite()) {
                            const auto* site=model.selectedSite();
                            if(find(site->controls.begin(),site->controls.end(),s.value)!=site->controls.end()) {
                                auto key=controlChoiceKey(*model.profile(),*site);
                                model.controlChoices[key]=s.value;model.controlNotes[key]=s.value+"\tmanual";saveControls();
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
        // A toggle and q can arrive in the same input batch; flush before exit.
        if(savedPreferences!=model.aliasPreferences)saveListening();
    } catch(const exception& e) { cerr<<"BSDR: "<<e.what()<<"\n";return 1; }
    return 0;
}
