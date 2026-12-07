// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../rtl_input.hpp"
#include "../../pipeline_options.hpp"
#include "preallocated_ring.hpp"
#include <atomic>
#include <cstring>
#include <stdexcept>
#include <mutex>
#include <memory>
#include <deque>
#include <sys/socket.h>
#include <netinet/in.h>
#include <poll.h>
#include <arpa/inet.h>
#include <rtl-sdr.h>
namespace bsdr_multi {
// Digital frequency translation preserves the one hardware capture. The existing
// decoder workers supply the anti-alias filters/decimation for their own VFOs.
class FrequencyShift {
    double real=1,imag=0,dr=1,di=0;
public:
    void tune(double offset,double rate) {double a=-2*std::numbers::pi*offset/rate;dr=cos(a);di=sin(a);}
    void process(const unsigned char* input,size_t size,std::vector<unsigned char>& output) {
        if(output.capacity()<size-size%2)bsdr_pipeline::add(bsdr_pipeline::growths);
        output.resize(size-size%2);
        for(size_t i=0;i<output.size();i+=2) {
            double x=input[i]-127.5,y=input[i+1]-127.5;
            output[i]=static_cast<unsigned char>(std::clamp(std::lround(127.5+x*real-y*imag),0L,255L));
            output[i+1]=static_cast<unsigned char>(std::clamp(std::lround(127.5+x*imag+y*real),0L,255L));
            double r=real*dr-imag*di;imag=real*di+imag*dr;real=r;
        }
        double norm=std::hypot(real,imag);if(norm>0){real/=norm;imag/=norm;}
    }
};
class IqHub {
public:
    static constexpr uint32_t rate=1536000;
    struct Vfo {
        int listener=-1,client=-1;uint16_t port=0;
        uint32_t target=0,center=0;bool fixed=false;
        FrequencyShift shift;
        std::vector<unsigned char> pending,commands,translated;
        std::unique_ptr<ByteRing<262144>> pendingRing;
        std::array<unsigned char,5> command{};size_t commandBytes=0;
        size_t consumed=0;uint64_t drops=0;
        ~Vfo(){if(client>=0)close(client);if(listener>=0)close(listener);}
    };
private:
    rtlsdr_dev_t* device=nullptr;
    std::thread thread;
    std::atomic<bool> stopping{false},active{false};
    mutable std::mutex mutex;
    std::vector<std::shared_ptr<Vfo>> vfos;
    IQSpectrum fft;
    uint32_t centerHz=0;
    std::string error;
    static void callback(unsigned char* data,uint32_t bytes,void* opaque) {auto* self=static_cast<IqHub*>(opaque);if(self->stopping){if(self->device)rtlsdr_cancel_async(self->device);return;}self->feed(data,bytes);}
    void feed(const unsigned char* data,size_t bytes) {
        std::lock_guard lock(mutex);fft.append(data,bytes);
        for(auto& v:vfos) {
            if(v->client<0) {
                v->client=accept4(v->listener,nullptr,nullptr,SOCK_NONBLOCK|SOCK_CLOEXEC);
                if(v->client<0)continue;
                const uint32_t header[3]={htonl(0x52544c30),htonl(5),htonl(0)};
                if(send(v->client,header,sizeof header,MSG_NOSIGNAL)!=sizeof header){close(v->client);v->client=-1;continue;}
            }
            auto command=[&](const unsigned char* bytes) {
                uint32_t value=0;memcpy(&value,bytes+1,4);value=ntohl(value);
                if(bytes[0]==1 && value!=v->center && (!v->fixed || value==v->target+rate/4)) {v->center=value;v->shift.tune(static_cast<double>(value)-centerHz,rate);}
            };
            unsigned char commands[256];ssize_t got;
            while((got=recv(v->client,commands,sizeof commands,MSG_DONTWAIT))>0) {
                if(v->pendingRing) {
                    for(ssize_t i=0;i<got;++i){v->command[v->commandBytes++]=commands[i];if(v->commandBytes==5){command(v->command.data());v->commandBytes=0;}}
                } else v->commands.insert(v->commands.end(),commands,commands+got);
            }
            if(got==0){close(v->client);v->client=-1;v->pending.clear();v->commands.clear();v->consumed=0;v->commandBytes=0;if(v->pendingRing)v->pendingRing->clear();continue;}
            while(v->commands.size()>=5) {
                command(v->commands.data());
                // Hardware center, rate and gain belong exclusively to the hub.
                v->commands.erase(v->commands.begin(),v->commands.begin()+5);
            }
            if(v->pendingRing && bytes>32768){++v->drops;bsdr_pipeline::add(bsdr_pipeline::iqDrops);continue;}
            if(v->consumed==v->pending.size()){v->pending.clear();v->consumed=0;}
            v->shift.process(data,bytes,v->translated);
            if(v->pendingRing) {
                if(!v->pendingRing->append(v->translated.data(),v->translated.size())){++v->drops;bsdr_pipeline::add(bsdr_pipeline::iqDrops);v->pendingRing->clear();continue;}
                bsdr_pipeline::peak(bsdr_pipeline::iqPeak,v->pendingRing->size());
                while(v->pendingRing->size()) {
                    auto front=v->pendingRing->front();auto n=send(v->client,front.data(),front.size(),MSG_DONTWAIT|MSG_NOSIGNAL);
                    if(n>0)v->pendingRing->consume(static_cast<size_t>(n));
                    else {if(n<0 && errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR){close(v->client);v->client=-1;v->pendingRing->clear();v->commandBytes=0;}break;}
                }
                continue;
            }
            if(v->pending.size()-v->consumed+bytes>262144) {++v->drops;bsdr_pipeline::add(bsdr_pipeline::iqDrops);v->pending.clear();v->consumed=0;continue;}
            if(v->consumed) {bsdr_pipeline::add(bsdr_pipeline::compactedBytes,v->pending.size()-v->consumed);v->pending.erase(v->pending.begin(),v->pending.begin()+static_cast<ptrdiff_t>(v->consumed));v->consumed=0;}
            if(v->pending.capacity()<v->pending.size()+bytes)bsdr_pipeline::add(bsdr_pipeline::growths);
            v->pending.insert(v->pending.end(),v->translated.begin(),v->translated.end());
            bsdr_pipeline::peak(bsdr_pipeline::iqPeak,v->pending.size()-v->consumed);
            while(v->consumed<v->pending.size()) {
                auto n=send(v->client,v->pending.data()+v->consumed,v->pending.size()-v->consumed,MSG_DONTWAIT|MSG_NOSIGNAL);
                if(n>0)v->consumed+=static_cast<size_t>(n);
                else {if(n<0 && errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR){close(v->client);v->client=-1;v->pending.clear();v->consumed=0;}break;}
            }
        }
    }
public:
    ~IqHub(){stop();}
    bool fits(uint32_t hz) const {return std::abs(static_cast<int64_t>(hz)-centerHz)<static_cast<int64_t>(rate*.43);}
    uint32_t center() const{return centerHz;}
    std::string status() const {std::lock_guard lock(mutex);return error;}
    bool running() const{return active.load();}
    std::shared_ptr<Vfo> add(uint32_t hz,bool fixed=false) {
        auto v=std::make_shared<Vfo>();v->target=hz;v->fixed=fixed;v->center=hz+(fixed?rate/4:0);v->shift.tune(static_cast<double>(v->center)-centerHz,rate);
        if(bsdr_pipeline::buffers()){v->pendingRing=std::make_unique<ByteRing<262144>>();v->translated.reserve(32768);}
        v->listener=socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
        sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        if(v->listener<0 || bind(v->listener,reinterpret_cast<sockaddr*>(&addr),sizeof addr)<0 || listen(v->listener,1)<0)throw std::runtime_error("Cannot create private VFO input");
        socklen_t len=sizeof addr;getsockname(v->listener,reinterpret_cast<sockaddr*>(&addr),&len);v->port=ntohs(addr.sin_port);
        std::lock_guard lock(mutex);vfos.push_back(v);return v;
    }
    void remove(const std::shared_ptr<Vfo>& v) {std::lock_guard lock(mutex);std::erase(vfos,v);}
    void snapshot(IQSpectrum& out) {std::lock_guard lock(mutex);if(fft.bytes!=out.bytes){fft.transform();out=fft;}}
    bool start(uint32_t index,uint32_t hz,double gain,const std::string& replay="") {
        stop();centerHz=hz;stopping=false;error.clear();fft.reset();
        if(!replay.empty()) {
            std::ifstream check(replay,std::ios::binary|std::ios::ate);
            if(!check || check.tellg()<=0){error="Wideband IQ capture missing or empty";return false;}
            active=true;thread=std::thread([this,replay]{
                std::ifstream input(replay,std::ios::binary);std::vector<unsigned char> bytes(32768);
                if(!input){std::lock_guard lock(mutex);error="Cannot open wideband IQ capture";active=false;return;}
                auto next=std::chrono::steady_clock::now();
                while(!stopping){input.read(reinterpret_cast<char*>(bytes.data()),bytes.size());auto n=input.gcount();if(n<=0){input.clear();input.seekg(0);continue;}feed(bytes.data(),static_cast<size_t>(n));next+=std::chrono::microseconds(n*1000000/(2*rate));std::this_thread::sleep_until(next);}
                active=false;
            });return true;
        }
        if(index>=rtlsdr_get_device_count() || rtlsdr_open(&device,index)<0 || !device){error="Requested RTL device unavailable";return false;}
        if(rtlsdr_set_sample_rate(device,rate)<0 || rtlsdr_set_center_freq(device,hz)<0){error="RTL capture configuration failed";rtlsdr_close(device);device=nullptr;return false;}
        if(gain<=0)rtlsdr_set_tuner_gain_mode(device,0);
        else {rtlsdr_set_tuner_gain_mode(device,1);int n=rtlsdr_get_tuner_gains(device,nullptr);std::vector<int> gains(std::max(0,n));if(n>0)n=rtlsdr_get_tuner_gains(device,gains.data());int best=std::lround(gain*10);if(n>0 && static_cast<size_t>(n)<=gains.size())best=*std::min_element(gains.begin(),gains.begin()+n,[&](int a,int b){return std::abs(a-gain*10)<std::abs(b-gain*10);});rtlsdr_set_tuner_gain(device,best);}
        rtlsdr_reset_buffer(device);active=true;
        thread=std::thread([this]{int rc=rtlsdr_read_async(device,callback,this,12,32768);if(!stopping && rc<0){std::lock_guard lock(mutex);error="RTL capture disconnected";}active=false;});return true;
    }
    void stop() {
        stopping=true;if(device)rtlsdr_cancel_async(device);if(thread.joinable())thread.join();
        if(device){rtlsdr_close(device);device=nullptr;}active=false;
        std::lock_guard lock(mutex);vfos.clear();
    }
};
}
