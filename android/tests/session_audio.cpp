// Build with the DSD Android audio stub headers. No hardware or speaker needed.
#include <cassert>
#include <bits/stdc++.h>
#include <aaudio/AAudio.h>
using namespace std;
struct Clock {
    using time_point=chrono::steady_clock::time_point;
    static inline int64_t us=0;
    static time_point now(){return time_point(chrono::microseconds(us));}
};
struct Model {
    bool demoActive=false;
    string value(string key)const{return key=="Filter"?"":"Test";}
};
struct Row {string name; double offset; int from,to,state; string protocol;};
struct Event {string time,text;int state;};
struct Simulation { vector<Row> rows; vector<Event> events; uint64_t revision=0; };
struct State {const char* name;int fg=1,bg=2;};
State states[]={{"CALL"},{"IDLE"}};
static int hz=8000,channels=1;
extern "C" int32_t AAudioStream_getFormat(AAudioStream*){return AAUDIO_FORMAT_PCM_I16;}
extern "C" int32_t AAudioStream_getSampleRate(AAudioStream*){return hz;}
extern "C" int32_t AAudioStream_getChannelCount(AAudioStream*){return channels;}
extern "C" int64_t AAudioStream_getFramesWritten(AAudioStream*){return 0;}
extern "C" int64_t AAudioStream_getFramesRead(AAudioStream*){return 0;}
extern "C" int32_t __real_AAudioStream_write(AAudioStream*,const void*,int32_t n,int64_t){return n;}
#include "../shared-beta/android_session.hpp"
int main(){
    char dir[]="/tmp/bsdr-audio-XXXXXX";assert(mkdtemp(dir));
    setenv("XDG_STATE_HOME",dir,1);
    session::Recording rec;
    Model m;Simulation sim;
    assert(rec.begin().empty());
    assert(rec.frame(m,sim,100).empty());
    Clock::us=500000;
    sim.rows.push_back({"Radio \"1\"",0,10,44,0,"AM"});
    ++sim.revision;sim.events.push_back({"15:30:20","Start",0});
    assert(rec.frame(m,sim,100).empty());
    vector<int16_t> tone(800,1000);
    __wrap_AAudioStream_write(nullptr,tone.data(),800,0);
    Clock::us=700000;hz=48000;channels=2;
    tone={1000,500,-300,-200};
    __wrap_AAudioStream_write(nullptr,tone.data(),2,0);
    sim.rows[0].state=1;
    assert(rec.frame(m,sim,100).empty());
    Clock::us=1000000;
    assert(rec.finish().empty());
    for(auto& f:filesystem::recursive_directory_iterator(dir)){
        if(f.path().extension()==".wav"){
            assert(f.file_size()==96044);
            ifstream wav(f.path(),ios::binary);wav.seekg(44);
            for(int i=0;i<48000;i++){
                int16_t sample;wav.read(reinterpret_cast<char*>(&sample),2);
                assert(sample==(i>=24000&&i<28800?1000:i==33600?750:i==33601?-250:0));
            }
        }else if(f.path().extension()==".bsdr"){
            ifstream timeline(f.path());string line;getline(timeline,line);
            for(int ms:{0,500,700}){
                assert(getline(timeline,line));
                assert(line.find("{\"ms\":"+to_string(ms)+",")==0);
            }
        }
    }
    filesystem::remove_all(dir);
    cout<<"PASS 8 kHz mono, stereo mix, 48,000 samples, quiet gaps and timeline\n";
}
