// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>

// Mono broadcast FM. A channel filter precedes phase discrimination. The audio
// filter removes the stereo pilot and subcarriers before decimation to 48 kHz.
class FmAudio {
    using IQ=std::complex<float>;
    static constexpr float pi=3.14159265358979323846f;
    template<class T,int N> struct Filter {
        std::array<float,N> coeff{};
        std::array<T,2*N> samples{};
        int pos=0;
        explicit Filter(float cutoff){
            float sum=0;
            for(int i=0;i<N;i++){
                int k=i-N/2;
                float h=k?std::sin(2*pi*cutoff*k)/(pi*k):2*cutoff;
                coeff[i]=h*(.54f-.46f*std::cos(2*pi*i/(N-1)));
                sum+=coeff[i];
            }
            for(float& c:coeff)c/=sum;
        }
        void push(T v){samples[pos]=samples[pos+N]=v;if(++pos==N)pos=0;}
        T get()const{T v{};for(int i=0;i<N;i++)v+=samples[pos+i]*coeff[i];return v;}
    };
    Filter<IQ,65> channel{96500.f/1536000};
    Filter<float,161> audio{15500.f/384000};
    IQ previous{},dc{};
    float emphasis=0,bias=0;
    unsigned phase=0;
public:
    static constexpr int rate=1536000;
    // Input in complete 32-IQ blocks. One audio sample per block.
    float decode(const uint8_t* data,int bytes,int16_t* out,int volume){
        float power=0;
        int n=0;
        for(int k=0;k<bytes;k+=2){
            IQ x((data[k]-127.5f)/128,(data[k+1]-127.5f)/128);
            dc+=(x-dc)*.0001f;
            channel.push(x-dc);
            if(++phase%4)continue;
            IQ z=channel.get();
            power+=std::norm(z);
            IQ d=z*std::conj(previous);
            previous=z;
            float v=std::atan2(d.imag(),d.real())*(384000.f/(2*pi*75000));
            bias+=.0005f*(v-bias);
            audio.push(v-bias);
            if(phase%32)continue;
            float filtered=audio.get();
            emphasis+=.242535f*(filtered-emphasis); // 75 us
            out[n++]=static_cast<int16_t>(std::clamp(emphasis*volume*290.f,-32767.f,32767.f));
        }
        return 10*std::log10(1e-12f+power*8/bytes);
    }
};
