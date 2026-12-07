// Integration test: real P25 IQ feeds the same snapshot scorer used for live RF.
#include "receiver.hpp"
#include <dsd-neo/app_control/snapshot.h>
#include <dsd-neo/core/opts.h>
#include <cassert>
#include <dsd-neo/core/state.h>
#include <iostream>
#include <chrono>
#include <thread>
int main(int argc,char** argv) {
    assert(argc==2);
    NativeConfig config;config.input=argv[1];config.replay=true;config.loop=true;config.muted=true;
    NativeReceiver receiver(config);
    assert(receiver.beginCalibration({"851.8875","852.8625"},3,"28","-80"));
    bool outputsChecked=false;
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(25);
    while(receiver.calibrating() && std::chrono::steady_clock::now()<deadline) {
        receiver.update("","","");receiver.process();
        if(receiver.controlScores()[0].observations>0 && receiver.calibrating()) {
            const auto* opts=dsd_app_get_latest_opts_snapshot();
            assert(opts && opts->audio_out==0 && opts->trunk_enable==0);outputsChecked=true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    assert(!receiver.calibrating());auto result=receiver.takeCalibrationResult();
    for(const auto& s:receiver.controlScores())std::cout<<s.frequency<<" observations="<<s.observations<<" good="<<s.good<<" bad="<<s.bad<<std::endl;
    assert(result && !result->empty() && outputsChecked);
    for(const auto& s:receiver.controlScores())assert(s.valid());
    assert(receiver.decoderState()=="Stopped");
    assert(receiver.beginCalibration({"853.825"},3,"28","-80"));receiver.cancelCalibration();
    deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(receiver.calibrating() && std::chrono::steady_clock::now()<deadline) {
        receiver.update("","","");std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    assert(!receiver.calibrating() && !receiver.takeCalibrationResult());
    assert(receiver.decoderState()=="Stopped");
    receiver.setSiteControls({"851.8875"},"92065/0D5/1/1");
    assert(receiver.beginCalibration({"851.8875"},3,"28","-80"));
    deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    while(receiver.calibrating() && std::chrono::steady_clock::now()<deadline){receiver.update("","","");receiver.process();std::this_thread::sleep_for(std::chrono::milliseconds(20));}
    assert(!receiver.calibrating());result=receiver.takeCalibrationResult();assert(result && !result->empty());
    receiver.setSiteControls({"851.8875","852.8625"},"FFFFF/FFF/FF/FF");
    assert(receiver.beginCalibration({"851.8875"},2,"28","-80"));
    deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    while(receiver.calibrating() && std::chrono::steady_clock::now()<deadline){receiver.update("","","");receiver.process();std::this_thread::sleep_for(std::chrono::milliseconds(20));}
    assert(!receiver.calibrating());result=receiver.takeCalibrationResult();assert(result && result->empty());
    std::cout<<"PASS expected identity accepts matching control and rejects unrelated control"<<std::endl;
    std::cout<<"PASS decoder-backed calibration: fresh validated evidence, all candidates, winner, mute, cancel"<<std::endl;
}
