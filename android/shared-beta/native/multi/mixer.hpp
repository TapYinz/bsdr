// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "protocol.hpp"
#include "preallocated_ring.hpp"
#include "../../pipeline_options.hpp"
#include <pulse/simple.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <deque>
#include <array>
#include <chrono>
#include <algorithm>
extern "C" void bsdr_audio_transport_cancel(const std::atomic<bool>*);
namespace bsdr_multi {
class StereoMixer {
    struct Frame {std::array<int16_t,160> pcm{};uint64_t epoch=0;uint32_t count=0;};
    const bool optimized=bsdr_pipeline::buffers();
    std::array<SpscRing<Frame,10>,2> rings;
    std::array<std::atomic<uint64_t>,2> epochs{};
    std::array<std::atomic<bool>,2> fastActive{};
    std::atomic<int> fastVolume{65};std::atomic<bool> fastMuted{false};
    std::mutex mutex;
    std::array<std::deque<int16_t>,2> queues;
    std::array<bool,2> active{};
    std::atomic<bool> stopping{false};
    std::thread thread;
    int volume=65;bool muted=false;
public:
    ~StereoMixer(){stop();}
    void level(int v,bool m){
        if(optimized){fastVolume=v;fastMuted=m;if(m || !v)for(auto& epoch:epochs)++epoch;return;}
        std::lock_guard lock(mutex);volume=v;muted=m;if(m || !v)for(auto& q:queues)q.clear();
    }
    void enable(int slot,bool value){
        if(optimized){++epochs[slot];fastActive[slot]=value;return;}
        std::lock_guard lock(mutex);active[slot]=value;queues[slot].clear();
    }
    void append(int slot,const Packet& p) {
        if(optimized){
            if(!fastActive[slot] || fastMuted || !fastVolume)return;
            Frame frame;frame.epoch=epochs[slot];frame.count=std::min(p.count,160U);
            std::copy_n(p.pcm,frame.count,frame.pcm.begin());
            if(!rings[slot].push(frame))bsdr_pipeline::add(bsdr_pipeline::pcmDrops);
            bsdr_pipeline::peak(bsdr_pipeline::pcmPeak,rings[slot].size());return;
        }
        std::lock_guard lock(mutex);if(!active[slot] || muted || !volume)return;
        auto& q=queues[slot];if(q.size()+p.count>1600){q.clear();bsdr_pipeline::add(bsdr_pipeline::pcmDrops);}
        for(size_t i=0;i<std::min(p.count,160U);++i)q.push_back(p.pcm[i]);
        bsdr_pipeline::peak(bsdr_pipeline::pcmPeak,(q.size()+159)/160);
    }
    void start() {
        stop();stopping=false;
        thread=std::thread([this]{
            bsdr_audio_transport_cancel(&stopping);pa_simple* out=nullptr;
            auto retry=std::chrono::steady_clock::now(),tick=retry;
            std::array<Frame,2> cached{};std::array<size_t,2> offsets{};
            while(!stopping) {
                int16_t block[320]{};bool any=false;
                if(optimized) {
                    const std::array<uint64_t,2> generation{epochs[0].load(),epochs[1].load()};
                    const std::array<bool,2> enabled{fastActive[0].load(),fastActive[1].load()};
                    bool both=enabled[0] && enabled[1],blockMuted=fastMuted.load();int gain=fastVolume.load();
                    for(int i=0;i<160;++i)for(int lane=0;lane<2;++lane) {
                        if(!enabled[lane] || blockMuted || !gain)continue;
                        auto& frame=cached[lane];auto& offset=offsets[lane];
                        if(frame.epoch!=generation[lane]){frame.count=0;offset=0;}
                        while(offset>=frame.count) {
                            if(!rings[lane].pop(frame)){frame.count=0;break;}
                            offset=0;if(frame.epoch!=generation[lane]){frame.count=0;continue;}
                            if(frame.count)break;
                        }
                        if(offset>=frame.count)continue;
                        double sample=frame.pcm[offset++]*gain/10.0;any=true;
                        auto value=static_cast<int16_t>(std::clamp(sample,-32768.0,32767.0));
                        if(both)block[2*i+lane]=value;else block[2*i]=block[2*i+1]=value;
                    }
                    if(fastMuted || !fastVolume || epochs[0]!=generation[0] || epochs[1]!=generation[1])any=false;
                } else {
                    std::lock_guard lock(mutex);
                    bool both=active[0] && active[1];
                    for(int i=0;i<160;++i)for(int lane=0;lane<2;++lane) {
                        auto& q=queues[lane];if(q.empty() || muted || !volume)continue;
                        double sample=q.front()*volume/10.0;q.pop_front();any=true;
                        int16_t value=static_cast<int16_t>(std::clamp(sample,-32768.0,32767.0));
                        if(both)block[2*i+lane]=value;else block[2*i]=block[2*i+1]=value;
                    }
                }
                if(any) {
                    int error=0;
                    if(!out && std::chrono::steady_clock::now()>=retry) {
                        pa_sample_spec spec{PA_SAMPLE_S16LE,8000,2};
                        pa_buffer_attr attr{};attr.maxlength=6400;attr.tlength=1280;attr.prebuf=640;attr.minreq=640;attr.fragsize=static_cast<uint32_t>(-1);
                        out=pa_simple_new(nullptr,"BSDR",PA_STREAM_PLAYBACK,nullptr,"BSDR stereo calls",&spec,nullptr,&attr,&error);
                    }
                    if(out && pa_simple_write(out,block,sizeof block,&error)<0){pa_simple_free(out);out=nullptr;retry=std::chrono::steady_clock::now()+std::chrono::seconds(2);}
                }
                tick+=std::chrono::milliseconds(20);
                if(tick<std::chrono::steady_clock::now()-std::chrono::milliseconds(40))tick=std::chrono::steady_clock::now();
                std::this_thread::sleep_until(tick);
            }
            if(out)pa_simple_free(out);
            bsdr_audio_transport_cancel(nullptr);
        });
    }
    void stop(){stopping=true;if(thread.joinable())thread.join();
        for(int i=0;i<2;++i){rings[i].resetQuiescent();fastActive[i]=false;++epochs[i];}
        std::lock_guard lock(mutex);for(auto& q:queues)q.clear();active={};
    }
};
}
