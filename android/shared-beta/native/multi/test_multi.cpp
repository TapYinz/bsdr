// SPDX-License-Identifier: GPL-3.0-or-later
// Decoder-backed integration: internally generated wideband IQ, captured PCM only.
#include "receiver.hpp"
#include <cassert>
#include <complex>
#include <iostream>
#include <filesystem>
using namespace bsdr_multi;
static bool worker=false;
struct Capture {pa_sample_spec spec;};
static std::mutex capturedMutex;
static std::vector<int16_t> captured;
extern "C" pa_simple* __real_pa_simple_new(const char*,const char*,pa_stream_direction_t,const char*,const char*,const pa_sample_spec*,const pa_channel_map*,const pa_buffer_attr*,int*);
extern "C" int __real_pa_simple_write(pa_simple*,const void*,size_t,int*);
extern "C" void __real_pa_simple_free(pa_simple*);
extern "C" pa_simple* __wrap_pa_simple_new(const char* a,const char* b,pa_stream_direction_t c,const char* d,const char* e,const pa_sample_spec* f,const pa_channel_map* g,const pa_buffer_attr* h,int* i){
    if(worker)return __real_pa_simple_new(a,b,c,d,e,f,g,h,i);
    assert(f->channels==2 && f->rate==8000 && f->format==PA_SAMPLE_S16LE);return reinterpret_cast<pa_simple*>(new Capture{*f});
}
extern "C" int __wrap_pa_simple_write(pa_simple* s,const void* data,size_t bytes,int* error){
    if(worker)return __real_pa_simple_write(s,data,bytes,error);
    std::lock_guard lock(capturedMutex);auto* p=static_cast<const int16_t*>(data);captured.insert(captured.end(),p,p+bytes/2);return 0;
}
extern "C" void __wrap_pa_simple_free(pa_simple* s){if(worker)__real_pa_simple_free(s);else delete reinterpret_cast<Capture*>(s);}
namespace bsdr_multi {
struct MultiReceiverProbe {
    static void grant(MultiReceiver& r,uint32_t hz,uint32_t tg){Packet p;p.kind=Kind::Grant;p.frequency=hz;p.target=tg;r.dispatch(p);}
    static uint64_t grants(MultiReceiver& r){return r.grantsSeen;}
    static unsigned good(MultiReceiver& r){return r.controlStatus.good;}
    static void failControl(MultiReceiver& r){kill(r.children[0].pid,SIGKILL);}
    static bool capturedRF(MultiReceiver& r){return r.hub.running();}
    static int workers(MultiReceiver& r){int n=0;for(int i=1;i<3;++i)n+=r.children[i].pid>0 && !r.children[i].stopping;return n;}
};
}
static void clear(){std::lock_guard lock(capturedMutex);captured.clear();}
static std::array<size_t,3> counts(){std::lock_guard lock(capturedMutex);std::array<size_t,3> n{};for(size_t i=0;i+1<captured.size();i+=2){n[0]+=captured[i]!=0;n[1]+=captured[i+1]!=0;n[2]+=captured[i]!=captured[i+1];}return n;}
static std::vector<std::complex<double>> readIQ(const std::string& path) {
    std::ifstream file(path,std::ios::binary);assert(file);std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)),{});
    std::vector<std::complex<double>> samples;for(size_t i=0;i+1<data.size();i+=2)samples.emplace_back(data[i]-127.5,data[i+1]-127.5);return samples;
}
static void wideband(const std::string& fixtures,const std::string& path) {
    auto cc=readIQ(fixtures+"/p25p1_cqpsk_cc.iq"),vc=readIQ(fixtures+"/p25p1_cqpsk_vc.iq");
    std::ofstream file(path,std::ios::binary);
    // Control at center; independent copies of recorded voice at +/-240 kHz.
    // A half-second relative offset makes the stereo separation measurable.
    for(size_t i=0;i<1536000*2;++i) {
        auto interpolate=[&](const auto& data,size_t offset){size_t index=i/32+offset;double f=(i%32)/32.0;return data[index%data.size()]*(1-f)+data[(index+1)%data.size()]*f;};
        double angle=2*std::numbers::pi*240000*i/1536000.0;
        auto sample=.30*interpolate(cc,0)+.30*interpolate(vc,0)*std::polar(1.0,angle)+.30*interpolate(vc,24000)*std::polar(1.0,-angle);
        unsigned char bytes[2]={static_cast<unsigned char>(std::clamp(std::lround(sample.real()+127.5),0L,255L)),static_cast<unsigned char>(std::clamp(std::lround(sample.imag()+127.5),0L,255L))};file.write(reinterpret_cast<char*>(bytes),2);
    }
}
int main(int argc,char** argv) {
    if(argc>1 && std::string(argv[1])=="--multi-worker"){worker=true;return workerMain(argc,argv);}
    assert(argc==3);std::string path=argv[2];std::filesystem::create_directories(path);wideband(argv[1],path+"/wideband.cu8");
    NativeConfig c;c.squelch="-100";c.volume=10;c.recordings=path;
    MultiReceiver r(c,path+"/wideband.cu8");std::map<int,bool> prefs{{0,true},{10384,true}};r.setListeningDefaults(prefs);
    auto pump=[&](int ms){auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(ms);while(std::chrono::steady_clock::now()<end){r.update("851.375","1.536","28");r.process();std::this_thread::sleep_for(std::chrono::milliseconds(10));}};
    assert(r.decoderState()=="Stopped");assert(r.toggle("851.375","28","-100",10,false));pump(2500);
    std::cerr<<"control good="<<MultiReceiverProbe::good(r)<<" grants="<<MultiReceiverProbe::grants(r)<<std::endl;
    MultiReceiverProbe::grant(r,851615000,10384);MultiReceiverProbe::grant(r,851135000,10384);
    pump(3500);auto n=counts();std::cerr<<"PCM L="<<n[0]<<" R="<<n[1]<<" unequal="<<n[2]<<std::endl;
    assert(n[0]>1000 && n[1]>1000 && n[2]>1000);assert(MultiReceiverProbe::workers(r)==2);assert(MultiReceiverProbe::grants(r)>0);
    MultiReceiverProbe::grant(r,851500000,10384);assert(r.notice.find("busy")!=std::string::npos);
    r.apply("Mute","On");pump(250);clear();pump(500);assert(counts()[0]==0 && counts()[1]==0);r.apply("Mute","Off");pump(2200);assert(counts()[0]>0);
    prefs[10384]=false;r.setListeningDefaults(prefs);r.listen(10384,false);pump(250);clear();pump(800);assert(counts()[0]==0 && counts()[1]==0);
    r.requestStop();pump(1500);assert(r.finished());assert(r.decoderState()=="Stopped");
    prefs[10384]=true;r.setListeningDefaults(prefs);assert(r.toggle("851.375","28","-100",10,false));pump(1500);
    MultiReceiverProbe::grant(r,853000000,10384);assert(r.notice.find("outside")!=std::string::npos);assert(MultiReceiverProbe::workers(r)==0);
    MultiReceiverProbe::grant(r,851615000,10384);clear();pump(3000);n=counts();assert(n[0]>1000 && n[1]>1000 && n[2]==0); // lone call to both ears
    MultiReceiverProbe::failControl(r);pump(1500);assert(r.finished());assert(!MultiReceiverProbe::capturedRF(r));
    std::cout<<"PASS parallel IQ decode, control continuity, stereo lanes, lone-call duplication, mute, out-of-band, stop/restart; no host audio\n";
}
