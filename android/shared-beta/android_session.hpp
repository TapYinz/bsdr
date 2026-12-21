// Android session capture. Only the terminal thread touches files.
#pragma once
#include <aaudio/AAudio.h>
#include <mutex>
#include <atomic>
#include <cstring>

namespace session {
constexpr int rate=48000;
constexpr int capacity=rate*5;
struct Mixer {
    mutex gate;
    atomic<bool> active{false};
    atomic<int64_t> epoch{0};
    array<int16_t,capacity> pcm{};
    map<void*,int64_t> tail;
    int64_t drained=0;
    atomic<bool> overrun{false};
    int64_t now() const {
        return chrono::duration_cast<chrono::microseconds>(Clock::now().time_since_epoch()).count()*rate/1000000-epoch.load();
    }
    void start(){
        lock_guard lock(gate);
        pcm.fill(0);tail.clear();drained=0;overrun=false;
        epoch=0;epoch=now();active=true;
    }
    void add(void* stream,const int16_t* data,int count,int channels,int hz,int64_t at){
        lock_guard lock(gate);
        if(!active || channels<1 || hz<1 || count<1)return;
        auto& next=tail[stream];
        // Adjacent writes share a sample clock. Re-anchor only after a real gap.
        int64_t start=next>0 && at<=next+rate/100?next:max(at,next);
        int64_t length=(int64_t(count)*rate+hz/2)/hz;
        if(start+length>drained+capacity || start<drained){overrun=true;return;}
        for(int64_t i=0;i<length;++i){
            auto frame=data+(i*hz/rate)*channels;
            int sample=0;
            for(int c=0;c<channels;++c)sample+=frame[c];
            auto& target=pcm[(start+i)%capacity];
            target=clamp(int(target)+sample/channels,-32768,32767);
        }
        next=start+length;
    }
};
static Mixer mixer;
static string jsonText(const string& s){
    string out="\"";
    for(unsigned char c:s){
        if(c=='"' || c=='\\')out+='\\';
        out+=c<32?' ':char(c);
    }
    return out+'"';
}
struct Recording {
    ofstream audio,data;
    string previous;
    uint64_t lastRevision=0;
    int64_t written=0,checkpoint=0;
    bool active() const{return audio.is_open();}
    void header(){
        uint32_t bytes=written*2;
        // Android ARM64 is little endian. PCM16, 48 kHz mono.
        uint32_t h[]={0x46464952,36+bytes,0x45564157,0x20746d66,16,0x00010001,rate,rate*2,0x00100002,0x61746164,bytes};
        audio.seekp(0);audio.write(reinterpret_cast<char*>(h),sizeof h);audio.seekp(0,ios::end);
        audio.flush();data.flush();checkpoint=written;
    }
    string begin(){
        filesystem::path dir=filesystem::path(getenv("XDG_STATE_HOME"))/"bsdr"/"recordings";
        error_code ec;filesystem::create_directories(dir,ec);
        if(ec)return "Cannot create recordings folder";
        time_t t=time(nullptr);tm local{};localtime_r(&t,&local);
        char stamp[64];strftime(stamp,sizeof stamp,"BSDR-%Y%m%d-%H%M%S",&local);
        string stem=(dir/stamp).string();
        for(int n=1;filesystem::exists(stem+".wav",ec)||filesystem::exists(stem+".bsdr",ec);++n)
            stem=(dir/stamp).string()+"-"+to_string(n);
        audio.open(stem+".wav",ios::binary);data.open(stem+".bsdr");
        written=checkpoint=0;lastRevision=0;previous.clear();
        data<<"{\"bsdr\":1,\"rate\":"<<rate<<",\"audio\":"<<jsonText(filesystem::path(stem).filename().string()+".wav")<<"}\n";
        header();
        if(!data || !audio){
            audio.close();data.close();filesystem::remove(stem+".wav",ec);filesystem::remove(stem+".bsdr",ec);
            return "Cannot write recording";
        }
        mixer.start();return "";
    }
    void drain(int64_t until){
        int16_t buffer[4096];
        while(audio && written<until){
            int count=min<int64_t>(4096,until-written);
            {
                lock_guard lock(mixer.gate);
                for(int i=0;i<count;++i){
                    auto& sample=mixer.pcm[(written+i)%capacity];
                    buffer[i]=sample;sample=0;
                }
                mixer.drained+=count;
            }
            audio.write(reinterpret_cast<char*>(buffer),count*2);
            if(audio)written+=count;
        }
    }
    string finish(){
        if(!active())return "";
        int64_t end;
        bool overflow;
        {
            lock_guard lock(mixer.gate);
            mixer.active=false;
            end=mixer.now();
            for(auto& p:mixer.tail)end=max(end,p.second);
            overflow=mixer.overrun;
        }
        drain(end);
        header();audio.close();data.close();
        if(!audio || !data)return "Recording write failed";
        return overflow?"Audio overrun - recording stopped":"";
    }
    ~Recording(){finish();}
    string frame(const Model& m,const Simulation& sim,double center){
        auto t=mixer.now();
        drain(t-rate/4);
        if(written-checkpoint>=rate)header();
        if(!audio || !data || written>=int64_t(rate)*3600*6 || mixer.overrun){
            auto err=finish();return err.empty()?"Recording stopped at 6 hours":err;
        }
        // Store complete display states so a seek needs just one record.
        ostringstream body;
        body<<fixed<<setprecision(6)<<",\"mhz\":"<<center<<",\"profile\":"<<jsonText(m.demoActive?"Demo":m.value("Profile"))<<",\"calls\":[";
        bool comma=false;
        vector<const Row*> rows;
        string filter=m.value("Filter");
        transform(filter.begin(),filter.end(),filter.begin(),[](unsigned char c){return tolower(c);});
        for(const auto& r:sim.rows){
            string name=r.name;
            transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return tolower(c);});
            if(name.find(filter)!=string::npos)rows.push_back(&r);
        }
        stable_sort(rows.begin(),rows.end(),[&](const Row* a,const Row* b){
            if(m.value("Sort")=="Status")return string(states[a->state].name)<states[b->state].name;
            if(m.value("Sort")=="Frequency")return a->offset<b->offset;
            return a->name<b->name;
        });
        for(auto ptr:rows){
            const auto& r=*ptr;
            if(comma)body<<',';
            comma=true;
            body<<'['<<jsonText(states[r.state].name)<<','<<center+r.offset<<','<<r.to<<','<<jsonText(r.name)<<','<<r.from<<','<<jsonText(r.protocol)<<','<<states[r.state].fg<<','<<states[r.state].bg<<']';
        }
        string current=body.str();
        if(current!=previous || lastRevision!=sim.revision){
            data<<"{\"ms\":"<<(previous.empty()?0:t/48)<<current<<"],\"events\":[";
            // Calls are snapshots. Each event is stored once, newest first within the frame.
            auto added=previous.empty()?uint64_t(1):sim.revision-lastRevision;
            size_t n=0;
            for(const auto& e:sim.events){
                if(n==added)break;
                if(n++)data<<',';
                data<<'['<<jsonText(e.time)<<','<<jsonText(e.text)<<','<<e.state<<']';
            }
            data<<"]}\n";
            previous=std::move(current);lastRevision=sim.revision;
        }
        return "";
    }
};
}
extern "C" aaudio_result_t __real_AAudioStream_write(AAudioStream*,const void*,int32_t,int64_t);
extern "C" aaudio_result_t __wrap_AAudioStream_write(AAudioStream* stream,const void* pcm,int32_t count,int64_t timeout){
    auto& mix=session::mixer;
    auto n=__real_AAudioStream_write(stream,pcm,count,timeout);
    if(n>0 && mix.active && AAudioStream_getFormat(stream)==AAUDIO_FORMAT_PCM_I16){
        // Anchor each block to its predicted presentation time, including queued PCM.
        auto queued=AAudioStream_getFramesWritten(stream)-AAudioStream_getFramesRead(stream)-n;
        int hz=AAudioStream_getSampleRate(stream);
        if(hz>0)mix.add(stream,static_cast<const int16_t*>(pcm),n,AAudioStream_getChannelCount(stream),hz,
            mix.now()+max<int64_t>(0,queued)*session::rate/hz);
    }
    return n;
}
