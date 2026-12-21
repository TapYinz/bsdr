// SPDX-License-Identifier: GPL-3.0-or-later
#include "../iq_rate.hpp"
#include <vector>
#include <cassert>
#include <algorithm>
#include <cstdio>

struct State {
    int bsdr_input_hz,rate_out=48000,bsdr_clock=0,bsdr_pos=0;
    float bsdr_iq[32][2]{};
    int lp_len;
    float *lowpassed;
};

std::vector<float> run(int hz,int block) {
    State d{hz};
    std::vector<float> samples;
    for(int start=0;start<hz;start+=block) {
        int n=std::min(hz-start,block);
        std::vector<float> buf(2*n);
        for(int j=0;j<n;j++) {
            double angle=2*3.141592653589793*4800*(start+j)/hz;
            buf[2*j]=std::cos(angle);
            buf[2*j+1]=std::sin(angle);
        }
        d.lowpassed=buf.data();
        d.lp_len=2*n;
        bsdr_iq::process(&d);
        assert(d.lp_len>=0 && d.lp_len<=2*n);
        samples.insert(samples.end(),buf.begin(),buf.begin()+d.lp_len);
    }
    assert(samples.size()==96000);
    for(int i=100;i<48000;i++) {
        double re=samples[i*2],im=samples[i*2+1];
        assert(std::abs(re*re+im*im-1)<.01);
        assert(std::abs(re-samples[(i-10)*2])<.01);
    }
    return samples;
}
int main(){
    for(int hz:{48000,50000,64000,75000,80000,90000})
        assert(run(hz,127)==run(hz,1024));
    puts("PASS IQ clock, tone amplitude, phase continuity and block invariance");
}
