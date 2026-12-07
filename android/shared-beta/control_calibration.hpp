// Deterministic ranking of fresh, validated P25 control evidence (never RF power).
#pragma once
#include <string>
#include <algorithm>
#include <vector>
#include <optional>
#include <cmath>
struct ControlScore {
    std::string frequency;
    unsigned observations=0,good=0,bad=0;
    double lastStamp=0,anchor=0;
    // One observation per newly published validated-control timestamp. Counter
    // maxima tolerate a telemetry reset; old session snapshots cannot qualify.
    void observe(double stamp,unsigned ok,unsigned errors,double now) {
        if(!std::isfinite(stamp) || stamp<=anchor || stamp>now+.1 || stamp<=lastStamp)return;
        lastStamp=stamp;++observations;good=std::max(good,ok);bad=std::max(bad,errors);
    }
    bool valid() const {return observations>=2 && good>=2;}
    double quality() const {return good?static_cast<double>(good)/(static_cast<double>(good)+bad):0;}
};
inline std::optional<size_t> bestControl(const std::vector<ControlScore>& scores) {
    std::optional<size_t> best;
    for(size_t i=0;i<scores.size();++i) {
        const auto& a=scores[i];if(!a.valid())continue;
        if(!best) {best=i;continue;}
        const auto& b=scores[*best];
        // Favor sustained verified activity; CRC/FEC success ratio breaks ties,
        // then the valid-block count. Stable exact ties retain listed order.
        if(a.observations>b.observations || (a.observations==b.observations &&
           (a.quality()>b.quality() || (a.quality()==b.quality() && a.good>b.good))))best=i;
    }
    return best;
}
