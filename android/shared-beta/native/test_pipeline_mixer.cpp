// SPDX-License-Identifier: GPL-3.0-or-later
#include "multi/mixer.hpp"
#include <cassert>
#include <cstdio>
struct pa_simple {};
static std::atomic<int> largest{0},writes{0};
extern "C" void bsdr_audio_transport_cancel(const std::atomic<bool>*){}
extern "C" pa_simple* pa_simple_new(const char*,const char*,pa_stream_direction_t,const char*,const char*,const pa_sample_spec*,const pa_channel_map*,const pa_buffer_attr*,int*){return new pa_simple;}
extern "C" void pa_simple_free(pa_simple* p){delete p;}
extern "C" int pa_simple_write(pa_simple*,const void* data,size_t size,int*) {
    auto* samples=static_cast<const int16_t*>(data);int peak=0;
    for(size_t i=0;i<size/2;++i)peak=std::max(peak,std::abs(int(samples[i])));
    auto old=largest.load();while(old<peak && !largest.compare_exchange_weak(old,peak)){}
    ++writes;return 0;
}
int main() {
    setenv("BSDR_PREALLOC_BUFFERS","1",1);
    bsdr_multi::StereoMixer mixer;mixer.start();mixer.level(10,false);mixer.enable(0,true);
    auto send=[&](int value,int count){bsdr_multi::Packet p;p.count=160;std::fill_n(p.pcm,160,value);for(int i=0;i<count;++i)mixer.append(0,p);};
    send(9000,1000);mixer.level(10,true);std::this_thread::sleep_for(std::chrono::milliseconds(100));largest=0;writes=0;
    send(9000,100);std::this_thread::sleep_for(std::chrono::milliseconds(100));assert(largest==0 && writes==0);
    mixer.level(10,false);
    for(int i=0;i<10;++i){send(100,1);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
    assert(largest==100 && writes>0);
    send(9000,1000);mixer.enable(0,false);mixer.enable(0,true);std::this_thread::sleep_for(std::chrono::milliseconds(50));largest=0;
    for(int i=0;i<10;++i){send(200,1);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
    assert(largest==200);mixer.stop();
    std::puts("PASS saturated-ring mute/unmute and disable/re-enable invalidate old PCM; no host audio");
}
