#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Synthetic display PSD, not generated IQ or a calibrated receiver measurement.
// Frequency widths are MHz and remain fixed when the displayed span changes.
struct DemoSpectrum {
    struct Carrier {double offset=0,energy=0,power=0;int state=6;};
    std::vector<Carrier> carriers;
    double previous=-1,noiseBlend=0,floorDrift=0;
    std::uint64_t noiseTick=0;
    static double random(std::uint64_t key){
        key+=0x9e3779b97f4a7c15ULL;key=(key^(key>>30))*0xbf58476d1ce4e5b9ULL;
        key=(key^(key>>27))*0x94d049bb133111ebULL;key^=key>>31;
        return static_cast<double>(key>>11)*(1.0/9007199254740992.0);
    }
    static double noise(std::uint64_t bin,std::uint64_t tick){return random(bin*0x9e3779b97f4a7c15ULL ^ tick*0x632be59bd9b4e019ULL);}
    template<class Rows> void update(const Rows& rows,double now){
        double dt=previous<0?0:std::clamp(now-previous,0.0,1.0);bool fresh=previous<0 || carriers.size()!=rows.size();
        previous=now;carriers.resize(rows.size());double tick=std::max(0.0,now)*12;
        noiseTick=static_cast<std::uint64_t>(tick);noiseBlend=tick-std::floor(tick);noiseBlend*=noiseBlend*(3-2*noiseBlend);
        floorDrift=.6*std::sin(now*.19);
        for(std::size_t i=0;i<rows.size();++i){
            auto& channel=carriers[i];channel.offset=rows[i].offset;channel.state=rows[i].state;
            double target=channel.state==2?1.0:channel.state==0||channel.state==1||channel.state==4?1.0:channel.state==5?.045:0;
            if(channel.state==3){double phase=std::fmod(now+i*.173,.72);target=phase<.18?.75:.015;}
            if(fresh)channel.energy=target;
            else channel.energy+=(target-channel.energy)*(1-std::exp(-dt/(target>channel.energy?.055:.24)));
            double fade=(channel.state==2?.35:1.2)*std::sin(now*(.31+i*.017)+i*1.7);
            double db=channel.state==2?-54.0:-61.0+10*random(i+71);
            channel.power=channel.energy*std::pow(10.0,(db+fade)/10);
        }
    }
    double db(double p,double span,std::size_t bin) const {
        double a=noise(bin+1,noiseTick),b=noise(bin+1,noiseTick+1),temporal=a+(b-a)*noiseBlend;
        double edge=std::abs(p*2-1),edge2=edge*edge;
        double floor=-93.5-3.5*edge2*edge2*edge2+floorDrift+2.2*(random(bin+811)-.5)+3*(temporal-.5);
        double power=std::pow(10.0,floor/10),offset=(p-.5)*span;
        // A small DC leak is intentionally much weaker than the active channels.
        double dc=offset/.0012;power+=std::pow(10.0,-86.0/10)*std::exp(-.5*dc*dc);
        for(const auto& channel:carriers){
            double distance=std::abs(offset-channel.offset);if(distance>.025 || channel.power<1e-14)continue;
            // Narrowband digital-channel plateau, filter shoulders and modest ripple.
            double z=distance/.0054,z2=z*z,z4=z2*z2;
            double skirt=distance/.009,skirt2=skirt*skirt;
            double shape=std::exp(-z4*z4)+.00015/(1+skirt2*skirt2);
            double ripple=1+.16*(noise(bin+101,noiseTick/3)-.5);
            power+=channel.power*shape*ripple;
        }
        return 10*std::log10(std::max(power,1e-15));
    }
    double level(double p,double span,std::size_t bin)const{return std::clamp((db(p,span,bin)+100)/60,0.0,1.0);}
};
