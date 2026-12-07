// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../receiver.hpp"
#include "iq_hub.hpp"
#include "mixer.hpp"
#include <spawn.h>
extern char** environ;
extern "C" int bsdr_audio_offline();
namespace bsdr_multi {
class MultiReceiver final:public NativeReceiver {
    friend struct MultiReceiverProbe;
    using Clock=std::chrono::steady_clock;
    struct Child {
        pid_t pid=-1;int fd=-1;std::shared_ptr<IqHub::Vfo> vfo;
        Packet grant;Clock::time_point assigned{},lastGrant{},lastPcm{},stopAt{};
        bool running=false,stopping=false;
    };
    NativeConfig config;
    std::string replay;
    IqHub hub;StereoMixer mixer;
    std::array<Child,3> children;
    std::map<int,bool> preferences,confirmed;
    std::string state="Stopped";
    Clock::time_point stoppedAt{},frameAt{},pollAt{},policyAt{};
    unsigned generation=0;
    Packet controlStatus;uint64_t grantsSeen=0;
    uint32_t held=0;
    bool allowed(uint32_t tg) const {auto it=preferences.find(tg);if(it!=preferences.end())return it->second;auto other=preferences.find(0);return other!=preferences.end() && other->second;}
    void spawn(int index,const Packet& grant) {
        Child child;child.grant=grant;child.vfo=hub.add(grant.frequency,index==0);
        int sockets[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,sockets)<0){hub.remove(child.vfo);throw std::runtime_error("Cannot create decoder IPC");}
        fcntl(sockets[0],F_SETFL,O_NONBLOCK);fcntl(sockets[1],F_SETFL,O_NONBLOCK);
        char identity[12];snprintf(identity,sizeof identity,"%05X%03X%03X",grant.wacn&0xfffff,grant.system&0xfff,grant.nac&0xfff);
        std::vector<std::string> args={"bsdr","--multi-worker","198",std::to_string(child.vfo->port),std::to_string(grant.frequency/1e6),config.gain,config.squelch,index==0?"control":"voice",std::to_string(index==0?1:grant.phase),std::to_string(grant.slot),std::to_string(grant.target),index==0 || !grant.wacn?"-":identity,config.recordings,"internal"};
        std::vector<char*> argv;for(auto& arg:args)argv.push_back(arg.data());argv.push_back(nullptr);
        posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions,sockets[1],198);
        int rc=posix_spawn(&child.pid,"/proc/self/exe",&actions,nullptr,argv.data(),environ);
        posix_spawn_file_actions_destroy(&actions);close(sockets[1]);
        if(rc){close(sockets[0]);hub.remove(child.vfo);throw std::runtime_error("Cannot start native decoder worker");}
        child.fd=sockets[0];child.assigned=child.lastGrant=Clock::now();children[index]=std::move(child);
        if(index)mixer.enable(index-1,true);
        std::fprintf(stderr,"BSDR multi: %s worker %d freq=%u TG=%u phase=%u slot=%u\n",index?"voice":"control",children[index].pid,grant.frequency,grant.target,grant.phase,grant.slot);
    }
    void stopChild(int index) {
        auto& child=children[index];if(child.pid<=0 || child.stopping)return;
        child.stopping=true;child.stopAt=Clock::now();Packet p;p.kind=Kind::Quit;sendPacket(child.fd,p);
        if(index)mixer.enable(index-1,false);
    }
    void dispatch(const Packet& grant) {
        if(!grant.frequency || !grant.target || grant.encrypted || !allowed(grant.target) || (held && held!=grant.target))return;
        for(int i=1;i<3;++i) {
            auto& c=children[i];if(c.pid>0 && !c.stopping && c.grant.frequency==grant.frequency && c.grant.slot==grant.slot && c.grant.target==grant.target){c.lastGrant=Clock::now();return;}
        }
        if(grant.phase==2 && (!grant.wacn || !grant.nac)){notice="Phase 2 grant waiting for control-channel system identity";return;}
        if(!hub.fits(grant.frequency)){notice="Voice grant outside captured bandwidth: "+std::to_string(grant.frequency/1e6)+" MHz";return;}
        for(int i=1;i<3;++i)if(children[i].pid<=0){spawn(i,grant);return;}
        notice="Both voice decoders busy; additional call not followed";
    }
    void reap() {
        for(int i=0;i<3;++i) {
            auto& c=children[i];if(c.pid<=0)continue;
            int status=0;pid_t result=waitpid(c.pid,&status,WNOHANG);
            if(result==c.pid || (result<0 && errno==ECHILD)) {
                close(c.fd);hub.remove(c.vfo);c=Child{};if(i)mixer.enable(i-1,false);
                if(i==0 && state!="Stopping"){notice="Control decoder exited; stop and retry";requestStop();}
            } else if(c.stopping && Clock::now()-c.stopAt>std::chrono::seconds(4))kill(c.pid,SIGKILL);
            else if(c.stopping && Clock::now()-c.stopAt>std::chrono::seconds(3))kill(c.pid,SIGTERM);
        }
    }
public:
    explicit MultiReceiver(NativeConfig c,std::string raw=""):NativeReceiver(c),config(std::move(c)),replay(std::move(raw)){}
    ~MultiReceiver() override {
        requestStop();
        for(auto& c:children)if(c.pid>0){kill(c.pid,SIGTERM);}
        auto deadline=Clock::now()+std::chrono::seconds(2);
        while(Clock::now()<deadline){reap();bool any=false;for(auto& c:children)any|=c.pid>0;if(!any)break;std::this_thread::sleep_for(std::chrono::milliseconds(10));}
        for(auto& c:children)if(c.pid>0){kill(c.pid,SIGKILL);waitpid(c.pid,nullptr,0);close(c.fd);}
        hub.stop();mixer.stop();
    }
    bool fresh() const override {return calibrating()?NativeReceiver::fresh():hub.running() && !spectrum.db.empty() && Clock::now()-frameAt<std::chrono::seconds(2);}
    double frequencyMHz() const override{return calibrating()?NativeReceiver::frequencyMHz():hub.center()/1e6;}
    double spanMHz() const override{return calibrating()?NativeReceiver::spanMHz():hub.running()?IqHub::rate/1e6:0;}
    std::string decoderState() const override {return calibrating()?NativeReceiver::decoderState():state;}
    unsigned session() const override{return calibrating()?NativeReceiver::session():generation;}
    bool finished() const override{return state!="Stopping" && state!="Running" && state!="Starting" && NativeReceiver::finished();}
    const std::map<int,bool>& listeningPolicies() const override{return confirmed;}
    void setListeningDefaults(const std::map<int,bool>& values) override{preferences=values;NativeReceiver::setListeningDefaults(values);}
    bool listen(uint32_t tg,bool enabled) override {
        preferences[tg]=enabled;
        if(children[0].pid<=0 || children[0].stopping)return false;
        Packet p;p.kind=Kind::Listen;p.target=tg;p.enabled=enabled;
        bool sent=sendPacket(children[0].fd,p);
        for(int i=1;i<3;++i)if(children[i].pid>0 && !allowed(children[i].grant.target))stopChild(i);
        return sent;
    }
    bool beginCalibration(const std::vector<std::string>& candidates,int seconds,const std::string& gain,const std::string& squelch) override {
        if(state=="Running" || state=="Starting" || state=="Stopping")return false;
        return NativeReceiver::beginCalibration(candidates,seconds,gain,squelch);
    }
    void requestStop() override {
        if(calibrating()){NativeReceiver::requestStop();return;}
        bool any=false;for(int i=0;i<3;++i)if(children[i].pid>0){any=true;children[i].lastGrant=Clock::now();stopChild(i);}
        if(any || hub.running()){state="Stopping";stoppedAt=Clock::now();}else state="Stopped";
        calls.clear();spectrum.reset();
    }
    bool toggle(const std::string& frequency,const std::string& gain,const std::string& squelch,int volume,bool muted) override {
        if(calibrating()){NativeReceiver::requestStop();return true;}
        if(state=="Running" || state=="Starting"){requestStop();return true;}
        if(state=="Stopping" || frequency.empty())return false;
        config.frequency=frequency;config.gain=gain;config.squelch=squelch;config.volume=volume;config.muted=muted;
        confirmed.clear();calls.clear();notice.clear();held=0;grantsSeen=0;controlStatus=Packet{};
        try {
            if(!hub.start(std::stoul(config.device),std::stod(frequency)*1e6,std::stod(gain),replay)){state="Failed";message=hub.status();return true;}
            mixer.start();mixer.level(volume,muted);
            Packet control;control.frequency=std::stod(frequency)*1e6;spawn(0,control);++generation;state="Starting";
        } catch(const std::exception& e){notice=e.what();requestStop();hub.stop();mixer.stop();state="Failed";}
        return true;
    }
    void update(const std::string& f,const std::string& r,const std::string& g) override {
        if(calibrating()){NativeReceiver::update(f,r,g);return;}
        message=std::string("Multi-frequency beta / ")+(replay.empty()?"live RF / ":"IQ REPLAY / ")+state;
        if(state=="Running")message+=" / control + 2 voice VFOs / stereo L-R";
        if(bsdr_audio_offline())message+=" / audio offline";
        if(state=="Failed")message+=" / "+hub.status();
    }
    void process() override {
        if(calibrating()){NativeReceiver::process();return;}
        reap();
        if(state=="Stopping") {
            bool any=false;for(auto& c:children)any|=c.pid>0;
            if(!any){hub.stop();mixer.stop();state="Stopped";}return;
        }
        if(state!="Running" && state!="Starting")return;
        if(!hub.running()){notice=hub.status();requestStop();return;}
        auto now=Clock::now();
        if(now-pollAt>=std::chrono::milliseconds(66)){auto bytes=spectrum.bytes;hub.snapshot(spectrum);if(bytes!=spectrum.bytes)frameAt=now;pollAt=now;}
        for(int i=0;i<3;++i) {
            auto& c=children[i];if(c.pid<=0)continue;
            Packet p;int budget=128;ssize_t n;
            while(budget-- && (n=recv(c.fd,&p,sizeof p,MSG_DONTWAIT))>0) {
                if(n!=sizeof p || p.tag!=magic)continue;
                if(p.kind==Kind::Status){if(i==0)controlStatus=p;c.running=std::string(p.text)=="Running";if(i==0 && c.running)state="Running";}
                if(i==0 && p.kind==Kind::Grant){++grantsSeen;dispatch(p);}
                if(i==0 && p.kind==Kind::Policy)confirmed[p.target]=p.enabled;
                if(i>0 && p.kind==Kind::Pcm && !c.stopping && allowed(c.grant.target) && (!held || held==c.grant.target)){
                    bool nonzero=false;for(size_t k=0;k<std::min(p.count,160U);++k)nonzero|=p.pcm[k]!=0;
                    if(nonzero)c.lastPcm=now;
                    mixer.append(i-1,p);
                }
            }
            if(i>0 && !c.stopping) {
                if(!allowed(c.grant.target) || (held && held!=c.grant.target) ||
                   (c.lastPcm.time_since_epoch().count()?now-c.lastPcm>std::chrono::seconds(2):now-c.assigned>std::chrono::seconds(5)))stopChild(i);
            }
        }
        if(now-policyAt>std::chrono::milliseconds(500)){for(auto [id,enabled]:preferences)listen(id,enabled);policyAt=now;}
        calls.clear();calls.push_back({"P25 control","P25-P1",hub.center()/1e6,0,0,2});
        for(int i=1;i<3;++i){auto& c=children[i];if(c.pid>0 && !c.stopping)calls.push_back({i==1?"Left call":"Right call",std::string(c.grant.phase==2?"P25-P2 ":"P25-P1 ")+(i==1?"L":"R"),c.grant.frequency/1e6,static_cast<int>(c.grant.source),static_cast<int>(c.grant.target),c.lastPcm.time_since_epoch().count()?1:6});}
    }
    std::string apply(const std::string& name,const std::string& value,uint32_t tg=0) override {
        if(calibrating())return NativeReceiver::apply(name,value,tg);
        if((name=="Frequency" || name=="Gain") && (state=="Running" || state=="Starting"))return "Stop multi-frequency reception before changing "+name;
        if(name=="Volume" || name=="Mute") {if(name=="Volume")config.volume=std::stoi(value);else config.muted=value=="On";mixer.level(config.volume,config.muted);return "";}
        if(name=="Squelch"){config.squelch=value;Packet p;p.kind=Kind::Squelch;snprintf(p.text,sizeof p.text,"%s",value.c_str());for(auto& c:children)if(c.pid>0)sendPacket(c.fd,p);return "";}
        if(name=="Recording")return "Recording is not yet supported in multi-frequency beta";
        if(name=="Hold"){if(value=="On" && !tg)return "Select an active talkgroup before Hold";held=value=="On"?tg:0;return "";}
        return "";
    }
};
}
