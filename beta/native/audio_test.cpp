// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio_test.hpp"
#include <pulse/simple.h>
#include <pulse/error.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
extern "C" void bsdr_audio_transport_cancel(const std::atomic<bool>* token);
AudioTest::~AudioTest() {cancel=true;if(worker.joinable())worker.join();}
bool AudioTest::start(int volume,bool muted) {
    if(busy.exchange(true))return false;
    if(worker.joinable())worker.join();
    cancel=false;
    worker=std::thread([this,volume,muted] {
        std::string result;
        if(muted || volume==0)result="Audio Test: muted / raise Volume and turn Mute Off";
        else {
            bsdr_audio_transport_cancel(&cancel);
            pa_sample_spec format{PA_SAMPLE_S16NE,48000,1};
            pa_buffer_attr buffering{static_cast<uint32_t>(-1),9600,static_cast<uint32_t>(-1),static_cast<uint32_t>(-1),static_cast<uint32_t>(-1)};
            int error=0;
            pa_simple* stream=pa_simple_new(nullptr,"BSDR",PA_STREAM_PLAYBACK,nullptr,"Audio Test",&format,nullptr,&buffering,&error);
            bool okay=stream!=nullptr;
            // Two 180ms, 660Hz notes with 10ms ramps and a 120ms gap.
            std::vector<int16_t> samples(48000*48/100);
            constexpr double pi=3.14159265358979323846;
            for(size_t i=0;i<samples.size();++i) {
                double time=i/48000.0,local=std::fmod(time,.30);
                double envelope=local<.18?std::clamp(std::min(local,.18-local)/.01,0.0,1.0):0.0;
                samples[i]=static_cast<int16_t>(std::lround(32767*.12*std::clamp(volume,0,100)/100.0*envelope*std::sin(2*pi*660*time)));
            }
            for(size_t offset=0;okay && offset<samples.size() && !cancel;offset+=480) {
                size_t count=std::min<size_t>(480,samples.size()-offset);
                okay=pa_simple_write(stream,samples.data()+offset,count*sizeof(int16_t),&error)==0;
            }
            if(okay && !cancel)okay=pa_simple_drain(stream,&error)==0;
            if(stream)pa_simple_free(stream);
            result=cancel?"Audio Test cancelled":okay?"Audio Test: tone sent to the default audio output":"Audio Test failed: "+std::string(pa_strerror(error));
            bsdr_audio_transport_cancel(nullptr);
        }
        {std::lock_guard lock(mutex);completed=std::move(result);}
        busy=false;
    });
    return true;
}
std::string AudioTest::takeResult() {
    std::lock_guard lock(mutex);
    std::string result;result.swap(completed);return result;
}
