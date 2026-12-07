// SPDX-License-Identifier: GPL-3.0-or-later
// Pulse Simple-compatible transport with cancellable, bounded waits. The decoder's
// playback worker must be able to join even when a server's sink is wedged.
#include <pulse/pulseaudio.h>
#include <pulse/simple.h>
#include <dsd-neo/runtime/exitflag.h>
#include <chrono>
#include <new>
#include <cstring>
#include <vector>
#include <atomic>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include "multi/protocol.hpp"
static int relayFd=-1;
extern "C" void bsdr_multi_set_audio_fd(int fd){relayFd=fd;}
struct pa_simple {
    pa_mainloop* loop=nullptr;
    pa_context* context=nullptr;
    pa_stream* stream=nullptr;
    pa_stream_direction_t direction;
    std::vector<unsigned char> pending;
    size_t consumed=0;
    bool unavailable=false,relay=false;
    pa_sample_spec spec{};
};
static thread_local const std::atomic<bool>* cancellation=nullptr;
extern "C" void bsdr_audio_transport_cancel(const std::atomic<bool>* token) {cancellation=token;}
static bool cancelled() {return cancellation?cancellation->load():dsd_exitflag_load()!=0;}
static std::atomic<bool> offline{false};
extern "C" int bsdr_audio_offline() {return offline.load()?1:0;}
static int fail(int* error,int code) {if(error)*error=code;return -1;}
static bool pump(pa_simple* s,std::chrono::steady_clock::time_point deadline,int* error) {
    if(cancelled()) {fail(error,PA_ERR_KILLED);return false;}
    if(std::chrono::steady_clock::now()>=deadline) {fail(error,PA_ERR_TIMEOUT);return false;}
    if(!PA_CONTEXT_IS_GOOD(pa_context_get_state(s->context))) {fail(error,PA_ERR_CONNECTIONTERMINATED);return false;}
    if(pa_mainloop_prepare(s->loop,5)<0 || pa_mainloop_poll(s->loop)<0 || pa_mainloop_dispatch(s->loop)<0) {
        fail(error,PA_ERR_INTERNAL);return false;
    }
    return true;
}
extern "C" void pa_simple_free(pa_simple* s) {
    if(!s)return;
    if(s->stream) {pa_stream_disconnect(s->stream);pa_stream_unref(s->stream);}
    if(s->context) {pa_context_disconnect(s->context);pa_context_unref(s->context);}
    if(s->loop)pa_mainloop_free(s->loop);
    delete s;
}
static pa_simple* unavailable(pa_simple* s) {
    auto direction=s->direction;
    pa_simple_free(s);
    if(direction!=PA_STREAM_PLAYBACK)return nullptr;
    offline=true;
    std::fprintf(stderr,"BSDR: audio unavailable; decoding continues while playback retries.\n");
    auto* failed=new(std::nothrow)pa_simple;
    if(failed){failed->direction=direction;failed->unavailable=true;}
    return failed;
}
extern "C" pa_simple* pa_simple_new(const char* server,const char* name,pa_stream_direction_t direction,
        const char* device,const char* streamName,const pa_sample_spec* sample,const pa_channel_map* map,
        const pa_buffer_attr* attr,int* error) {
    auto* s=new(std::nothrow)pa_simple;
    if(!s) {fail(error,PA_ERR_INTERNAL);return nullptr;}
    s->direction=direction;
    if(relayFd>=0 && direction==PA_STREAM_PLAYBACK) {
        if(!sample || sample->rate!=8000 || sample->channels<1 || sample->channels>2 ||
           (sample->format!=PA_SAMPLE_S16LE && sample->format!=PA_SAMPLE_FLOAT32LE)) {
            delete s;fail(error,PA_ERR_INVALID);return nullptr;
        }
        s->relay=true;s->spec=*sample;return s;
    }
    s->loop=pa_mainloop_new();
    if(!s->loop) {fail(error,PA_ERR_INTERNAL);return unavailable(s);}
    s->context=pa_context_new(pa_mainloop_get_api(s->loop),name?name:"BSDR");
    if(!s->context || pa_context_connect(s->context,server,PA_CONTEXT_NOFLAGS,nullptr)<0) {
        fail(error,PA_ERR_CONNECTIONREFUSED);return unavailable(s);
    }
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(pa_context_get_state(s->context)!=PA_CONTEXT_READY) if(!pump(s,deadline,error)){return unavailable(s);}
    s->stream=pa_stream_new(s->context,streamName?streamName:"BSDR voice",sample,map);
    int rc=-1;
    if(s->stream) {
        auto flags=static_cast<pa_stream_flags_t>(PA_STREAM_ADJUST_LATENCY|PA_STREAM_AUTO_TIMING_UPDATE);
        if(direction==PA_STREAM_PLAYBACK) rc=pa_stream_connect_playback(s->stream,device,attr,flags,nullptr,nullptr);
        else if(direction==PA_STREAM_RECORD)rc=pa_stream_connect_record(s->stream,device,attr,flags);
    }
    if(rc<0) {fail(error,PA_ERR_INVALID);return unavailable(s);}
    while(pa_stream_get_state(s->stream)!=PA_STREAM_READY) {
        if(!PA_STREAM_IS_GOOD(pa_stream_get_state(s->stream)) || !pump(s,deadline,error)) {return unavailable(s);}
    }
    return s;
}
extern "C" int pa_simple_write(pa_simple* s,const void* data,size_t bytes,int* error) {
    if(!s || s->direction!=PA_STREAM_PLAYBACK)return fail(error,PA_ERR_BADSTATE);
    if(s->unavailable)return fail(error,PA_ERR_CONNECTIONTERMINATED);
    if(s->relay) {
        size_t width=s->spec.format==PA_SAMPLE_S16LE?2:4;
        size_t stride=width*s->spec.channels;
        if(bytes%stride)return fail(error,PA_ERR_INVALID);
        auto* raw=static_cast<const unsigned char*>(data);
        for(size_t pos=0;pos<bytes;) {
            bsdr_multi::Packet p;p.kind=bsdr_multi::Kind::Pcm;
            while(pos<bytes && p.count<160) {
                double value=0;
                for(unsigned ch=0;ch<s->spec.channels;++ch) {
                    if(width==2){int16_t v;std::memcpy(&v,raw+pos+ch*width,2);value+=v;}
                    else {float v;std::memcpy(&v,raw+pos+ch*width,4);if(std::isfinite(v))value+=v*32767;}
                }
                p.pcm[p.count++]=static_cast<int16_t>(std::clamp(value/s->spec.channels,-32768.0,32767.0));pos+=stride;
            }
            bsdr_multi::sendPacket(relayFd,p); // Congestion drops audio, never stalls decode.
        }
        return 0;
    }
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    auto* ptr=static_cast<const unsigned char*>(data);
    while(bytes) {
        if(cancelled())return fail(error,PA_ERR_KILLED);
        size_t available=pa_stream_writable_size(s->stream);
        if(available==static_cast<size_t>(-1))return fail(error,PA_ERR_BADSTATE);
        if(!available) {if(!pump(s,deadline,error)){offline=true;return -1;}continue;}
        size_t count=bytes<available?bytes:available;
        if(pa_stream_write(s->stream,ptr,count,nullptr,0,PA_SEEK_RELATIVE)<0)return fail(error,PA_ERR_IO);
        offline=false;ptr+=count;bytes-=count;
        pa_mainloop_iterate(s->loop,0,nullptr);
    }
    return 0;
}
extern "C" int pa_simple_read(pa_simple* s,void* data,size_t bytes,int* error) {
    if(!s || s->direction!=PA_STREAM_RECORD)return fail(error,PA_ERR_BADSTATE);
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    auto* dest=static_cast<unsigned char*>(data);
    while(bytes) {
        if(s->consumed==s->pending.size()) {
            const void* chunk=nullptr;size_t count=0;
            if(pa_stream_peek(s->stream,&chunk,&count)<0)return fail(error,PA_ERR_IO);
            if(!count) {if(!pump(s,deadline,error))return -1;continue;}
            s->pending.resize(count);s->consumed=0;
            if(chunk)std::memcpy(s->pending.data(),chunk,count);else std::memset(s->pending.data(),0,count);
            pa_stream_drop(s->stream);
        }
        size_t count=std::min(bytes,s->pending.size()-s->consumed);
        std::memcpy(dest,s->pending.data()+s->consumed,count);
        s->consumed+=count;dest+=count;bytes-=count;
    }
    return 0;
}
static int waitOperation(pa_simple* s,pa_operation* operation,int* error) {
    if(!operation)return fail(error,PA_ERR_IO);
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    int result=0;
    while(pa_operation_get_state(operation)==PA_OPERATION_RUNNING) {
        if(!pump(s,deadline,error)) {pa_operation_cancel(operation);result=-1;break;}
    }
    pa_operation_unref(operation);return result;
}
extern "C" int pa_simple_drain(pa_simple* s,int* error) {
    if(!s || s->unavailable)return fail(error,PA_ERR_BADSTATE);
    if(s->relay)return 0;
    return waitOperation(s,pa_stream_drain(s->stream,nullptr,nullptr),error);
}
extern "C" int pa_simple_flush(pa_simple* s,int* error) {
    if(!s || s->unavailable)return fail(error,PA_ERR_BADSTATE);
    if(s->relay)return 0;
    return waitOperation(s,pa_stream_flush(s->stream,nullptr,nullptr),error);
}
extern "C" pa_usec_t pa_simple_get_latency(pa_simple* s,int* error) {
    if(s && s->relay)return 0;
    pa_usec_t latency=0;int negative=0;
    if(!s || s->unavailable || pa_stream_get_latency(s->stream,&latency,&negative)<0) {fail(error,PA_ERR_NODATA);return static_cast<pa_usec_t>(-1);}
    return negative?0:latency;
}
