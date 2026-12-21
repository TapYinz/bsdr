// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>

// Convert complex baseband before carrier recovery and symbol timing.
// The half-band planner supplies between one and two input samples per output.
// Keep the fractional clock and delay line across USB blocks.
namespace bsdr_iq {
constexpr int phases = 128;
struct Filter {
    float taps[phases][32];
    Filter() {
        constexpr double pi = 3.141592653589793;
        for (int p=0; p<phases; ++p) {
            double sum=0;
            for (int k=0; k<32; ++k) {
                double t=k-15-double(p)/phases;
                // P25 occupies less than 10 kHz. Cut off at 0.2 cycles/input.
                double sinc=t==0 ? .4 : std::sin(.4*pi*t)/(pi*t);
                taps[p][k]=sinc*(.5+.5*std::cos(pi*t/16));
                sum+=taps[p][k];
            }
            for (float &v:taps[p]) v/=sum;
        }
    }
};
template<class State> void process(State *d) {
    int source=d->bsdr_input_hz, target=d->rate_out;
    if (target<=0 || source<=target) return;
    static const Filter filter;
    int used=0;
    for (int i=0; i+1<d->lp_len; i+=2) {
        int pos=d->bsdr_pos=(d->bsdr_pos+31)&31;
        d->bsdr_iq[pos][0]=d->lowpassed[i];
        d->bsdr_iq[pos][1]=d->lowpassed[i+1];
        d->bsdr_clock+=target;
        if (d->bsdr_clock<source) continue;
        d->bsdr_clock-=source;
        const float *weights=filter.taps[d->bsdr_clock*phases/target];
        float re=0,im=0;
        for(int k=0;k<32;k++) {
            re+=weights[k]*d->bsdr_iq[(pos+k)&31][0];
            im+=weights[k]*d->bsdr_iq[(pos+k)&31][1];
        }
        d->lowpassed[used++]=re;
        d->lowpassed[used++]=im;
    }
    d->lp_len=used;
}
}
