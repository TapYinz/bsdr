// BSDR manual listening profiles: deliberately small, strict INI format, no runtime dependency.
#pragma once
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
struct SiteReference {
    std::string name;
    std::vector<std::string> controls;
    std::string lastHeard, start;
};
struct ManualProfile {
    std::string name, system, category, tags, area, source, checked, path;
    int calibrationSeconds=8;
    std::vector<SiteReference> sites;
};
inline std::string profileTrim(std::string s) {
    auto first=s.find_first_not_of(" \t\r\n"),last=s.find_last_not_of(" \t\r\n");
    return first==std::string::npos?"":s.substr(first,last-first+1);
}
inline void profileFrequency(const std::string& s) {
    size_t end=0;double n=std::stod(s,&end);
    if(s.empty() || s.find_first_not_of("0123456789.")!=std::string::npos || end!=s.size() || !std::isfinite(n) || n<24 || n>1766)
        throw std::runtime_error("frequency must be 24-1766 MHz");
}
inline ManualProfile readManualProfile(const std::filesystem::path& path) {
    std::ifstream in(path);if(!in)throw std::runtime_error("Cannot open profile: "+path.string());
    ManualProfile p;p.path=path.string();std::string line,section;std::set<std::string> keys,names;int number=0;bool version=false,protocol=false;
    auto require=[&](bool ok,const std::string& message){if(!ok)throw std::runtime_error(message);};
    try {
        while(std::getline(in,line)) {
            ++number;require(number<=4096 && line.size()<=512,"profile too large");
            line=profileTrim(line);if(line.empty() || line[0]=='#' || line[0]==';')continue;
            require(std::all_of(line.begin(),line.end(),[](unsigned char c){return c>=32 && c!=127;}),"control character in profile");
            if(line=="[profile]") {require(section.empty(),"[profile] must occur once, before sites");section="profile";keys.clear();continue;}
            if(line.starts_with("[site ") && line.back()==']') {
                require(!section.empty(),"[profile] must precede sites");
                std::string name=profileTrim(line.substr(6,line.size()-7));
                require(!name.empty() && names.insert(name).second,"empty or duplicate site name");
                require(p.sites.size()<256,"too many sites");p.sites.push_back({name,{},{},{}});section="site";keys.clear();continue;
            }
            auto split=line.find('=');require(split!=std::string::npos && !section.empty(),"expected section or key = value");
            auto key=profileTrim(line.substr(0,split)),value=profileTrim(line.substr(split+1));
            require(keys.insert(key).second,"duplicate key: "+key);
            if(section=="profile") {
                if(key=="version") {require(value=="1","unsupported profile version");version=true;}
                else if(key=="name")p.name=value;
                else if(key=="system")p.system=value;
                else if(key=="category")p.category=value;
                else if(key=="tags")p.tags=value;
                else if(key=="area")p.area=value;
                else if(key=="source")p.source=value;
                else if(key=="checked")p.checked=value;
                else if(key=="calibration_seconds") {
                    size_t end=0;int n=std::stoi(value,&end);
                    require(end==value.size() && value.find_first_not_of("0123456789")==std::string::npos && n>=1 && n<=60,"calibration_seconds must be 1-60");p.calibrationSeconds=n;
                }
                else if(key=="protocol") {require(value=="P25","this version supports P25 profiles only");protocol=true;}
                else throw std::runtime_error("unknown profile key: "+key);
            } else {
                auto& site=p.sites.back();
                if(key=="controls") {
                    size_t pos=0;
                    do {auto comma=value.find(',',pos);auto freq=profileTrim(value.substr(pos,comma==std::string::npos?comma:comma-pos));
                        profileFrequency(freq);require(std::find(site.controls.begin(),site.controls.end(),freq)==site.controls.end(),"duplicate control frequency");site.controls.push_back(freq);
                        require(site.controls.size()<=32,"too many control candidates");
                        if(comma==std::string::npos)break;
                        pos=comma+1;
                    } while(true);
                } else if(key=="start_mhz") {if(!value.empty())profileFrequency(value);site.start=value;}
                else if(key=="last_heard_mhz") {if(!value.empty())profileFrequency(value);site.lastHeard=value;}
                else throw std::runtime_error("unknown site key: "+key);
            }
        }
        require(version && protocol && !p.name.empty() && !p.system.empty() && !p.category.empty(),"version, name, system, protocol and category are required");
        require(p.name.size()<=48,"profile name must be at most 48 characters");
        require(!p.sites.empty(),"at least one site is required");
        for(const auto& site:p.sites) {
            require(!site.controls.empty(),"site needs controls: "+site.name);
            for(const auto& f:{site.start,site.lastHeard})if(!f.empty())
                require(std::any_of(site.controls.begin(),site.controls.end(),[&](const auto& c){return std::stod(c)==std::stod(f);}),"start/last heard must be a listed control candidate: "+site.name);
        }
    } catch(const std::exception& e) {throw std::runtime_error(path.string()+":"+std::to_string(number)+": "+e.what());}
    return p;
}

// The candidate fingerprint invalidates learned choices after the list changes.
inline std::string controlChoiceKey(const ManualProfile& p,const SiteReference& site) {
    std::string key=p.system+"\t"+site.name+"\t";
    for(const auto& f:site.controls)key+=f+",";
    return key;
}
