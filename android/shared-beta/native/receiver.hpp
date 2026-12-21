// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../rtl_input.hpp"
#include "../control_calibration.hpp"
#include "../manual_profile.hpp"
#include "../control_recovery.hpp"
#include <atomic>
#include <memory>
#include <map>
#include <mutex>
#include <thread>
struct NativeCall { std::string name,protocol; double frequency=0; int source=0,target=0,state=6; };
struct NativeConfig {
    std::string device="0",frequency="",gain="28",squelch="-45";
    std::string input,groups,recordings,p25System;
    bool trunk=true,muted=false,replay=false,loop=false,calibration=false,controlOnly=false;
    int singleMode=0; // 1 NFM, 2 AM, 3 broadcast FM
    int selectedSlot=-1;
    std::string frameLog;
    int volume=65;
    uint32_t captureRateHz=0; // Android manual capture selection; zero keeps automatic planning.
    int p25Phase=0; // 0: Phase 1 control + Phase 1/2 traffic; 1/2: direct carrier
    void (*signalHandler)(int)=nullptr;
};
#ifdef BSDR_ANDROID
#include "fm_radio.hpp"
#endif
class NativeReceiver : public RtlInput {
#ifdef BSDR_ANDROID
    FmRadio fm;
#endif
    NativeConfig config;
    std::thread worker;
    std::atomic<bool> stopping{false},running{false},ready{false};
    std::mutex statusMutex;
    std::string workerStatus;
    std::vector<std::string> controlCandidates;
    ControlRecovery controlRecovery;
    std::string expectedIdentity;
    std::chrono::steady_clock::time_point lastFrame{},lastPoll{},retryAt{};
    uint32_t serial=0,center=0,span=0;
    bool userPaused=true;
    std::map<int,bool> confirmedListening;
    unsigned confirmedSession=0;
    std::map<int,bool> initialListening;
    bool defaultMute=false;
    std::atomic<unsigned> sessionNumber{0};
    std::atomic<double> engineStartedAt{0};
    enum class CalibrationStage {Idle, Starting, Dwell, Stopping};
    CalibrationStage calibrationStage=CalibrationStage::Idle;
    std::vector<ControlScore> calibrationScores;
    size_t calibrationIndex=0;
    int calibrationSeconds=8;
    bool calibrationCancelled=false;
    std::chrono::steady_clock::time_point calibrationDeadline{};
    std::optional<std::string> calibrationResult;
    void advanceCalibration();
    void launchCalibrationCandidate();
    void stopWorker();
    void run();
    static int started(struct dsd_opts*,struct dsd_state*,void*);
    static void ended(struct dsd_opts*,struct dsd_state*,void*);
public:
    std::vector<NativeCall> calls;
    std::string notice,receptionStatus;
    bool controlRecoveryRequested=false;
    // Called only while stopped, before launching a calibration or normal worker.
    void setSiteControls(const std::vector<std::string>& values,const std::string& identity) {
        if(running || calibrating())return;
        controlCandidates=values;expectedIdentity=identity;receptionStatus.clear();
    }
    explicit NativeReceiver(NativeConfig value);
    ~NativeReceiver() override;
    bool fresh() const override;
    void update(const std::string&,const std::string&,const std::string&) override;
    void process() override;
    void restart() override {}
    double frequencyMHz() const override {return center/1e6;}
    double spanMHz() const override {return span/1e6;}
    virtual std::string apply(const std::string& name,const std::string& value,uint32_t talkgroup=0);
    virtual bool listen(uint32_t talkgroup,bool enabled);
    virtual const std::map<int,bool>& listeningPolicies() const {return confirmedListening;}
    virtual void setListeningDefaults(const std::map<int,bool>& values) {
        std::lock_guard lock(statusMutex);initialListening=values;defaultMute=true;
    }
    virtual void requestStop() {if(calibrating())cancelCalibration();else stopWorker();}
    bool calibrating() const {return calibrationStage!=CalibrationStage::Idle;}
    virtual bool beginCalibration(const std::vector<std::string>& candidates,int seconds,
                          const std::string& gain,const std::string& squelch);
    void cancelCalibration();
    std::optional<std::string> takeCalibrationResult() {auto r=calibrationResult;calibrationResult.reset();return r;}
    std::string calibrationStatus() const;
    const std::vector<ControlScore>& controlScores() const {return calibrationScores;}
    virtual unsigned session() const {return sessionNumber.load();}
    virtual bool finished() const {return !running.load();}
    virtual std::string decoderState() const;
    virtual bool toggle(const std::string& frequency,const std::string& gain,const std::string& squelch,int volume,bool muted);
};
