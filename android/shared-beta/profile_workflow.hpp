#pragma once
#include "manual_profile.hpp"
#include <array>
#include <sstream>

// Reversible filename encoding, avoiding collisions and path traversal.
inline std::string profileToken(const std::string& value) {
    static const char* hex="0123456789abcdef";
    std::string result;for(unsigned char c:value){result+=hex[c>>4];result+=hex[c&15];}return result;
}
inline std::filesystem::path systemAliasPath(const std::filesystem::path& config,const ManualProfile& p) {
    // System names are required; users can intentionally share a catalog across profiles.
    // Split the encoded name into directories to stay below NAME_MAX.
    auto token=profileToken(p.system);auto path=config/"systems";
    while(token.size()>100){path/=token.substr(0,100);token.erase(0,100);}
    return path/token/"aliases.tsv";
}
inline void writeProfile(const ManualProfile& p,const std::filesystem::path& path) {
    auto tmp=path;tmp+=".tmp";std::filesystem::create_directories(path.parent_path());
    std::ofstream out(tmp);
    out<<"[profile]\nversion = 1\nname = "<<p.name<<"\nsystem = "<<p.system<<"\nprotocol = P25\ncategory = "<<p.category
       <<"\ntags = "<<p.tags<<"\narea = "<<p.area<<"\nsource = "<<p.source<<"\nchecked = "<<p.checked
       <<"\ncalibration_seconds = "<<p.calibrationSeconds<<'\n';
    for(const auto& site:p.sites){
        out<<"\n[site "<<site.name<<"]\ncontrols = ";
        for(size_t i=0;i<site.controls.size();++i)out<<(i?", ":"")<<site.controls[i];
        out<<"\nstart_mhz = "<<site.start<<"\nlast_heard_mhz = "<<site.lastHeard<<"\n";
        if(!site.identity.empty())out<<"identity = "<<site.identity<<"\n";
    }
    out.close();if(!out)throw std::runtime_error("Could not write profile");
    try {readManualProfile(tmp);std::filesystem::rename(tmp,path);}catch(...){std::filesystem::remove(tmp);throw;}
}
struct ProfileFieldError : std::runtime_error {
    int field;
    ProfileFieldError(int index,const std::string& message):std::runtime_error(message),field(index){}
};
struct ProfileWizard {
    bool active=false,save=false,replace=true,selectingSite=false;
    int selectedSite=0;
    int field=0,siteIndex=0;
    ManualProfile draft;
    std::string original,error;
    std::array<std::string,7> values;
    static constexpr std::array<const char*,7> labels={"Profile name","System name (unique network)","Site name","Control frequencies in MHz","Category","Reference URL (optional)","WACN/SYSID/RFSS/SITE hex (optional)"};
    void begin(const ManualProfile* p,int index=0) {
        active=true;save=false;replace=true;selectingSite=false;field=0;error.clear();draft=p?*p:ManualProfile{};original=p?p->name:"";siteIndex=p?index:0;
        if(siteIndex==static_cast<int>(draft.sites.size()))draft.sites.push_back({});
        const auto& site=draft.sites.at(siteIndex);std::string controls;
        for(const auto& f:site.controls)controls+=(controls.empty()?"":", ")+f;
        values={draft.name,draft.system,site.name,controls,draft.category.empty()?"Public Safety":draft.category,draft.source,site.identity};
    }
    void beginSystem(const ManualProfile* p,int index=0) {
        begin(p,index);selectingSite=true;selectedSite=index;
    }
    bool key(const std::string& key) {
        if(key=="escape"){active=false;save=false;return true;}
        if(selectingSite) {
            int count=static_cast<int>(draft.sites.size());
            if(key=="up" || key=="down")selectedSite=std::clamp(selectedSite+(key=="down"?1:-1),0,count);
            else if(key=="home")selectedSite=0;
            else if(key=="end")selectedSite=count;
            else if(key=="enter" || key==" "){auto profile=draft;begin(&profile,selectedSite);}
            return true;
        }
        if(key=="backtab" && field==0 && !original.empty()){selectingSite=true;selectedSite=siteIndex;return true;}
        if(key=="backtab" || key=="up"){field=std::max(0,field-1);replace=true;error.clear();return true;}
        if(key=="enter" || key=="tab" || key=="down") {
            try{validateField(field);}catch(const ProfileFieldError& e){reject(e);return true;}
            error.clear();if(field<6){++field;replace=true;}else save=true;
            return true;
        }
        auto& value=values[field];
        if(key=="backspace"){if(replace)value.clear();else if(!value.empty())value.pop_back();replace=false;}
        else if(key.size()==1 && key[0]>=32 && key[0]<=126){if(field==3 && !(key[0]>='0' && key[0]<='9') && key[0]!='.' && key[0]!=',' && key[0]!=' ')return false;if(replace)value.clear();if(value.size()<480)value+=key;replace=false;}
        error.clear();return true;
    }
    std::vector<std::string> controlValues() const {
        std::vector<std::string> controls;auto text=profileTrim(values[3]);
        if(text.empty() || text.back()==',')throw std::runtime_error("Enter 1-32 MHz frequencies separated by commas");
        std::istringstream list(text);std::string f;
        while(std::getline(list,f,',')){
            f=profileTrim(f);
            try{profileFrequency(f);}catch(const std::exception&){throw std::runtime_error("Use 24-1766 MHz, e.g. 854.5625 (not 854562500 Hz)");}
            for(const auto& other:controls)if(std::stod(other)==std::stod(f))throw std::runtime_error("Repeated control frequency");
            controls.push_back(f);
        }
        if(controls.empty() || controls.size()>32)throw std::runtime_error("Enter 1-32 MHz frequencies separated by commas");
        return controls;
    }
    void validateField(int index) const {
        auto value=profileTrim(values[index]);
        try {
            if(index==0){
                if(value.empty() || value=="None" || value.size()>48)throw std::runtime_error("Profile name must be 1-48 characters and not None");
                if(!original.empty() && value!=original)throw std::runtime_error("Keep the profile name when editing; use New profile to create another");
            }else if(index==1 && value.empty())throw std::runtime_error("Enter a system name");
            else if(index==2){
                if(value.empty() || value.find_first_of("[]")!=std::string::npos)throw std::runtime_error("Enter a site name without brackets");
                for(size_t i=0;i<draft.sites.size();++i)if(static_cast<int>(i)!=siteIndex && draft.sites[i].name==value)throw std::runtime_error("Site names must be unique");
            }else if(index==3)(void)controlValues();
            else if(index==4 && value.empty())throw std::runtime_error("Enter a category");
            else if(index==6)parseSiteIdentity(value); // Empty means no identity restriction.
        }catch(const std::exception& e){throw ProfileFieldError(index,e.what());}
    }
    void reject(const ProfileFieldError& e){field=e.field;error=e.what();replace=true;save=false;}
    ManualProfile validated() const {
        for(int i=0;i<7;++i)validateField(i);
        auto p=draft;p.name=profileTrim(values[0]);p.system=profileTrim(values[1]);p.category=profileTrim(values[4]);p.source=profileTrim(values[5]);
        auto& site=p.sites.at(siteIndex);auto old=site.controls;site.name=profileTrim(values[2]);site.identity=profileTrim(values[6]);site.controls=controlValues();
        if(site.controls!=old){site.start.clear();site.lastHeard.clear();}
        return p;
    }
};
