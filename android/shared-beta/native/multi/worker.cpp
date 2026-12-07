// SPDX-License-Identifier: GPL-3.0-or-later
#include "protocol.hpp"
#include "../receiver.hpp"
#include <dsd-neo/core/state.h>
#include <dsd-neo/core/opts.h>


#include <dsd-neo/app_control/snapshot.h>
#include <cstdio>
#include <csignal>
using namespace bsdr_multi;
static int ipc=-1;
static bool control=false;
static volatile sig_atomic_t quitting=0;
static void quit(int){quitting=1;}
extern "C" void bsdr_multi_set_audio_fd(int);
extern "C" int bsdr_multi_control_worker(){return control;}
extern "C" void bsdr_multi_grant(uint32_t frequency,uint32_t target,uint32_t source,uint32_t encrypted,uint32_t phase,uint32_t slot,uint32_t wacn,uint32_t system,uint32_t nac) {
    Packet p;p.kind=Kind::Grant;p.frequency=frequency;p.target=target;p.source=source;p.encrypted=encrypted;
    p.phase=phase;p.slot=slot;p.wacn=wacn;p.system=system;p.nac=nac;sendPacket(ipc,p);
}
int bsdr_multi::workerMain(int argc,char** argv) {
    // Internal interface only: fd, port, frequency, gain, squelch, role,
    // phase, slot, TG, system identity, recordings path.
    if(argc!=14)return 2;
    ipc=std::stoi(argv[2]);control=std::string(argv[7])=="control";
    std::signal(SIGTERM,quit);std::signal(SIGINT,quit);
    NativeConfig c;c.frequency=argv[4];c.gain=argv[5];c.squelch=argv[6];
    c.input="rtltcp:127.0.0.1:"+std::string(argv[3])+":"+c.frequency+"M:"+c.gain+":0:48:0:2";
    c.controlOnly=control;c.trunk=control;c.p25Phase=std::stoi(argv[8]);
    c.selectedSlot=control?-1:std::stoi(argv[9]);uint32_t target=std::stoul(argv[10]);
    c.p25System=std::string(argv[11])=="-"?"":argv[11];c.recordings=argv[12];
    c.volume=10;c.muted=control;c.signalHandler=quit;
    bsdr_multi_set_audio_fd(ipc);
    NativeReceiver receiver(c);std::map<int,bool> wanted{{0,false}};
    if(!control)wanted[target]=true;
    receiver.setListeningDefaults(wanted);receiver.toggle(c.frequency,c.gain,c.squelch,10,control);
    auto next=std::chrono::steady_clock::now();bool hadRun=false;
    while(!quitting) {
        Packet p;ssize_t n;
        while((n=recv(ipc,&p,sizeof p,MSG_DONTWAIT))>0) {
            if(n!=sizeof p || p.tag!=magic)continue;
            if(p.kind==Kind::Quit)quitting=1;
            if(p.kind==Kind::Squelch)receiver.apply("Squelch",p.text);
            if(p.kind==Kind::Record)receiver.apply("Recording",p.enabled?"On":"Off");
            if(p.kind==Kind::Listen && control){wanted[p.target]=p.enabled;receiver.setListeningDefaults(wanted);receiver.listen(p.target,p.enabled);}
        }
        if(n==0)quitting=1;
        receiver.process();hadRun=hadRun || receiver.decoderState()=="Running";
        if(std::chrono::steady_clock::now()>=next) {
            Packet s;s.kind=Kind::Status;snprintf(s.text,sizeof s.text,"%s",receiver.decoderState().c_str());
            if(control)if(auto* state=dsd_app_get_latest_snapshot()) {
                s.wacn=state->p2_wacn;s.system=state->p2_sysid;s.nac=state->nac;s.rfss=state->p2_rfssid;s.site=state->p2_siteid;
                s.good=state->p25_p1_fec_ok;s.bad=state->p25_p1_fec_err;s.ccTime=state->p25_last_cc_msg_time_m;
            }
            sendPacket(ipc,s);
            if(control)for(auto [id,enabled]:receiver.listeningPolicies()){Packet a;a.kind=Kind::Policy;a.target=id;a.enabled=enabled;sendPacket(ipc,a);}
            next=std::chrono::steady_clock::now()+std::chrono::milliseconds(100);
        }
        if(receiver.finished() && (hadRun || receiver.decoderState()=="Failed"))break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    receiver.requestStop();return 0;
}
