// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone Android validation only. Reuse the real USB descriptor bridge.
#include "../native/bridge.cpp"
#include "native/receiver.hpp"
int main(int argc,char **argv) {
    if(argc!=4 && argc!=5) return 2;
    bool replay=std::string(argv[1])=="--replay";
    device=replay ? -1 : open(argv[1],O_RDWR);
    if(!replay && device<0) return 3;
    NativeConfig config;
    if(argc==5){
        config.singleMode=std::stoi(argv[4]);
        if(config.singleMode<1 || config.singleMode>3 || (replay && config.singleMode==3))return 4;
        config.trunk=false;
    }
    if(replay) {
        config.input=argv[2];
        config.replay=config.loop=true;
        config.trunk=false;
        config.recordings="recordings";
        config.frequency="851.3750";
    } else config.frequency=argv[2];
    config.captureRateHz=std::stoul(argv[3]);
    config.controlOnly=!replay && !config.singleMode;
    config.muted=true;
    config.frameLog="frames.log";
    NativeReceiver radio(config);
    radio.toggle(config.frequency,config.gain,config.squelch,0,true);
    for(int i=0;i<(config.singleMode?90:160);i++) {
        usleep(50000);
        radio.process();
        if(!replay && config.singleMode && i==48){
            printf("before %f fresh=%d\n",radio.frequencyMHz(),radio.fresh());
            auto target=std::to_string(std::stod(config.frequency)+0.025);
            printf("tune %s %s\n",target.c_str(),radio.apply("Frequency",target).c_str());
        }
        if(replay && !config.singleMode && (i==20 || i==135))
            printf("WAV %d: %s\n",i,radio.apply("Recording",i==20?"On":"Off").c_str());
    }
    printf("frequency=%f span=%f fresh=%d\n",radio.frequencyMHz(),radio.spanMHz(),radio.fresh());
    printf("state=%s %s\n",radio.decoderState().c_str(),radio.message.c_str());
    fflush(stdout);
    radio.requestStop();
}
