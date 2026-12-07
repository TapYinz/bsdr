// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pipeline_options.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
class AdaptiveRefresh {
    using Clock=std::chrono::steady_clock;
    Clock::time_point last{};
    uint64_t signature=0;
    bool forced=true;
    double renderSeconds=0;
    int width=0,height=0;
public:
    bool enabled=bsdr_pipeline::adaptive();
    void request() {forced=true;}
    bool due(Clock::time_point now,uint64_t revision,int w,int h,int fps) {
        if(!enabled)return true;
        if(w!=width || h!=height)forced=true;
        double elapsed=std::chrono::duration<double>(now-last).count();
        double period=std::clamp(renderSeconds*10.,1./fps,std::max(.2,1./fps));
        bool changed=revision!=signature;
        if(!forced && elapsed<.2 && (!changed || elapsed<period))return false;
        signature=revision;width=w;height=h;forced=false;return true;
    }
    void completed(Clock::time_point began,Clock::time_point ended) {
        last=ended;double cost=std::chrono::duration<double>(ended-began).count();
        renderSeconds=renderSeconds==0?cost:renderSeconds*.8+cost*.2;
    }
};
