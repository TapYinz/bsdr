// Real decoder output is captured by a test-only Pulse Simple sink. No host audio.
#include "receiver.hpp"
#include <pulse/simple.h>
#include <pulse/error.h>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>
struct pa_simple {pa_sample_spec spec;};
static std::atomic<unsigned long> nonzero{0},writes{0};
extern "C" int bsdr_audio_offline(){return 0;}
extern "C" pa_simple* pa_simple_new(const char*,const char*,pa_stream_direction_t direction,const char*,const char*,const pa_sample_spec* spec,const pa_channel_map*,const pa_buffer_attr*,int*) {
    assert(direction==PA_STREAM_PLAYBACK && spec);return new pa_simple{*spec};
}
extern "C" int pa_simple_write(pa_simple* s,const void* bytes,size_t size,int*) {
    unsigned long count=0;
    if(s->spec.format==PA_SAMPLE_S16LE) {
        auto p=static_cast<const int16_t*>(bytes);for(size_t i=0;i<size/2;++i)count+=p[i]!=0;
    } else if(s->spec.format==PA_SAMPLE_FLOAT32LE) {
        auto p=static_cast<const float*>(bytes);for(size_t i=0;i<size/4;++i)count+=std::abs(p[i])>1e-6f;
    } else assert(false && "unexpected PCM format");
    nonzero+=count;++writes;return 0;
}
extern "C" void pa_simple_free(pa_simple* s){delete s;}
extern "C" int pa_simple_drain(pa_simple*,int*){return 0;}
extern "C" int pa_simple_flush(pa_simple*,int*){return 0;}
extern "C" pa_usec_t pa_simple_get_latency(pa_simple*,int*){return 0;}
extern "C" int pa_simple_read(pa_simple*,void*,size_t,int* error){if(error)*error=PA_ERR_BADSTATE;return -1;}
int main(int argc,char** argv) {
    assert(argc==2);NativeConfig config;config.input=argv[1];config.replay=true;config.loop=true;config.trunk=false;config.volume=10;
    NativeReceiver receiver(config);std::map<int,bool> prefs{{0,true},{109,true}};
    receiver.setListeningDefaults(prefs);assert(receiver.toggle("851.375","28","-80",10,false));
    auto pump=[&](int ms) {
        auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(ms);
        while(std::chrono::steady_clock::now()<until) {
            receiver.update("851.375","1.536","28");receiver.process();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    };
    auto applied=[&](int id,bool enabled) {
        prefs[id]=enabled;receiver.setListeningDefaults(prefs);
        auto until=std::chrono::steady_clock::now()+std::chrono::seconds(6);
        while(std::chrono::steady_clock::now()<until) {
            const auto& actual=receiver.listeningPolicies();
            if(actual.contains(id) && actual.at(id)==enabled)return;
            receiver.listen(id,enabled);pump(100);
        }
        assert(false && "alias command not applied");
    };
    pump(3500);assert(nonzero>1000);auto initial=nonzero.load();
    applied(0,false);pump(500);nonzero=0;writes=0;pump(4000);
    auto muted=nonzero.load();std::cout<<"muted nonzero PCM samples="<<muted<<" writes="<<writes<<std::endl;
    assert(muted==0);assert(receiver.listeningPolicies().at(109));
    applied(0,true);pump(3000);assert(nonzero>1000);auto resumed=nonzero.load();
    applied(0,false);applied(10384,true);nonzero=0;pump(3000);assert(nonzero>1000);
    auto named=nonzero.load();applied(0,true);applied(0,false);nonzero=0;pump(3000);assert(nonzero>1000);
    receiver.requestStop();pump(1500);assert(receiver.finished());
    receiver.setListeningDefaults(prefs);nonzero=0;assert(receiver.toggle("851.375","28","-80",10,false));pump(3500);
    assert(!receiver.listeningPolicies().at(0));assert(receiver.listeningPolicies().at(10384));assert(nonzero>1000);
    receiver.requestStop();pump(1000);assert(receiver.finished());
    // Entire receiver starts with only the muted fallback: no named exception.
    prefs={{0,false}};receiver.setListeningDefaults(prefs);nonzero=0;
    assert(receiver.toggle("851.375","28","-80",10,false));pump(3500);
    assert(!receiver.listeningPolicies().at(0));assert(nonzero==0);
    receiver.requestStop();pump(1000);assert(receiver.finished());
    std::cout<<"PASS Other alias: initial="<<initial<<" muted="<<muted<<" resumed="<<resumed<<" named="<<named
             <<"; exact exceptions, restart, muted startup; no host audio"<<std::endl;
}
