#include "../shared-beta/native/fm_audio.hpp"
#include <cassert>
#include <cstdio>
#include <chrono>
int main(){
    FmAudio audio;
    double phase=0,energy=0,sinPart=0,cosPart=0;
    int samples=0;
    constexpr double tau=6.283185307179586;
    auto start=std::chrono::steady_clock::now();
    for(int b=0;b<192;b++){
        uint8_t iq[16384];int16_t pcm[256];
        for(int i=0;i<8192;i++){
            double t=(b*8192+i)/double(FmAudio::rate);
            phase+=tau*(37000*std::sin(1000*t*tau)+6500*std::sin(19000*t*tau)+1400)/FmAudio::rate;
            iq[2*i]=128+95*std::cos(phase);iq[2*i+1]=128+95*std::sin(phase);
        }
        float db=audio.decode(iq,sizeof iq,pcm,65);
        assert(db>-5 && db<0);
        if(b<12)continue;
        for(int j=0;j<256;j++){
            double angle=tau*(b*256+j)/48.0;
            energy+=double(pcm[j])*pcm[j];
            sinPart+=pcm[j]*std::sin(angle);
            cosPart+=pcm[j]*std::cos(angle);
            samples++;
        }
    }
    double fraction=2*(sinPart*sinPart+cosPart*cosPart)/(energy*samples);
    std::printf("1 kHz energy %.4f, RMS %.2f, %.3fs\n",fraction,std::sqrt(energy/samples),std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count());
    assert(fraction>.99 && energy/samples>1000000);
}
