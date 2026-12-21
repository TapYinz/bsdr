// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fm_audio.hpp"
#include <rtl-sdr.h>
#include <aaudio/AAudio.h>
#include <atomic>
#include <mutex>
#include <thread>
#include <chrono>
#include <string>
#include <vector>
extern int bsdr_android_fd();

struct FmRadio {
    std::atomic<int> hz{0},gain{0},volume{0},sql{0};
    std::atomic<bool> mute{false};
    std::mutex lock;
    std::array<uint8_t,4096> fft{};
    unsigned sequence=0;
    int tuned=0;

    static bool setGain(rtlsdr_dev_t* dev,int db){
        int n=rtlsdr_get_tuner_gains(dev,nullptr);
        if(n<=0)return false;
        std::vector<int> gains(n);
        if(rtlsdr_get_tuner_gains(dev,gains.data())!=n)return false;
        auto g=std::min_element(gains.begin(),gains.end(),[db](int a,int b){return std::abs(a-db*10)<std::abs(b-db*10);});
        return !rtlsdr_set_tuner_gain_mode(dev,1) && !rtlsdr_set_tuner_gain(dev,*g);
    }
    std::string run(std::atomic<bool>& stopping,std::atomic<bool>& ready){
        rtlsdr_dev_t* dev=nullptr;
        if(rtlsdr_open_fd(&dev,bsdr_android_fd()))return "FM / USB open failed";
        struct Close {rtlsdr_dev_t* dev;AAudioStream* out=nullptr;
            ~Close(){if(out){AAudioStream_requestStop(out);AAudioStream_close(out);}rtlsdr_close(dev);}
        } io{dev};
        int current=hz.load(),db=gain.load();
        if(rtlsdr_set_sample_rate(dev,FmAudio::rate)||!setGain(dev,db)||rtlsdr_set_center_freq(dev,current)||rtlsdr_reset_buffer(dev))
            return "FM / tuner setup failed";
        AAudioStreamBuilder* b=nullptr;
        if(AAudio_createStreamBuilder(&b)!=AAUDIO_OK)return "FM / audio unavailable";
        AAudioStreamBuilder_setFormat(b,AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(b,1);
        AAudioStreamBuilder_setSampleRate(b,48000);
        AAudioStreamBuilder_setUsage(b,AAUDIO_USAGE_MEDIA);
        auto result=AAudioStreamBuilder_openStream(b,&io.out);
        AAudioStreamBuilder_delete(b);
        if(result<0 || AAudioStream_requestStart(io.out)<0)return "FM / audio open failed";
        struct Stream {
            FmRadio& radio;
            AAudioStream* out;
            FmAudio demod;
            std::atomic<bool> failed{false},done{false};
            std::atomic<int> target{0};
            int last=0,skip=0;
            static void receive(unsigned char* buf,uint32_t len,void* ctx){
                auto& s=*static_cast<Stream*>(ctx);
                int f=s.target.load();
                if(f!=s.last){s.last=f;s.skip=8;s.demod=FmAudio{};}
                if(s.skip>0){--s.skip;return;}
                if(len<4096 || len>16384 || len%64)return;
                auto& r=s.radio;
                {std::lock_guard guard(r.lock);std::copy_n(buf,4096,r.fft.begin());r.tuned=f;++r.sequence;}
                int16_t pcm[256];
                int count=len/64;
                float power=s.demod.decode(buf,len,pcm,r.volume.load());
                int threshold=r.sql.load();
                if(r.mute || (threshold<0 && power<threshold))std::fill_n(pcm,count,0);
                for(int offset=0;offset<count;){
                    int n=AAudioStream_write(s.out,pcm+offset,count-offset,50000000);
                    if(n<=0){s.failed=true;return;}
                    offset+=n;
                }
            }
        } stream{*this,io.out,{}};
        stream.target=current;
        std::thread reader([&]{rtlsdr_read_async(dev,Stream::receive,&stream,8,16384);stream.done=true;});
        ready=true;
        std::string error="FM / USB stream ended";
        while(!stopping && !stream.done && !stream.failed){
            int next=hz.load(),g=gain.load();
            if(next!=current){
                if(rtlsdr_set_center_freq(dev,next)){error="FM / tune failed";break;}
                stream.target=current=next;
            }
            if(g!=db){if(!setGain(dev,g)){error="FM / gain rejected";break;}db=g;}
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        ready=false;
        while(!stream.done){rtlsdr_cancel_async(dev);std::this_thread::sleep_for(std::chrono::milliseconds(10));}
        reader.join();
        return stream.failed?"FM / audio interrupted":error;
    }
};
