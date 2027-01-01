// SPDX-License-Identifier: GPL-3.0-or-later
#include "receiver.hpp"
#include "capture_rate.hpp"
#include "../pipeline_options.hpp"
#include <dsd-neo/core/init.h>
#include <dsd-neo/core/opts.h>
#include <dsd-neo/core/state.h>
#include <dsd-neo/core/talkgroup_policy.h>
#include <dsd-neo/core/wideband_spectrum.h>
#include <dsd-neo/core/frontend_types.h>
#include <dsd-neo/engine/engine.h>
#include <dsd-neo/runtime/bootstrap.h>
#include <dsd-neo/runtime/exitflag.h>
#include <dsd-neo/runtime/decode_clock.h>
#include <dsd-neo/runtime/telemetry.h>
#include <dsd-neo/app_control/frontend_runtime.h>
#include <dsd-neo/app_control/snapshot.h>
#include <dsd-neo/app_control/call_view.h>
#include <dsd-neo/app_control/commands.h>
#include <dsd-neo/io/rtl_stream_c.h>
#include <cstdlib>
#include <cstdio>
#include <csignal>
#include <filesystem>

extern "C" int bsdr_audio_offline();

NativeReceiver::NativeReceiver(NativeConfig value):RtlInput("","",""),config(std::move(value)) {
    bsdr_pipeline::initialize();
    message="Decoder stopped / Enter Start";
}
NativeReceiver::~NativeReceiver() {
    if(!worker.joinable())return;
    stopping=true;
    dsd_app_command_action(DSD_APP_CMD_QUIT);
    dsd_exitflag_store(1);
    if(worker.joinable()) worker.join();
}
int NativeReceiver::started(dsd_opts* opts,dsd_state* state,void* context) {
    auto& self=*static_cast<NativeReceiver*>(context);
    if(self.config.signalHandler) {
        std::signal(SIGINT,self.config.signalHandler); std::signal(SIGTERM,self.config.signalHandler);
        std::signal(SIGHUP,self.config.signalHandler);
    }
    dsd_app_frontend_runtime_start(opts,state);
    rtl_stream_wideband_spectrum_set_enabled(1);
    ++self.sessionNumber;
    self.engineStartedAt=dsd_decode_now_mono_s();
    self.ready=true;
    if(self.stopping) dsd_exitflag_store(1);
    return 0;
}
void NativeReceiver::ended(dsd_opts*,dsd_state*,void* context) {
    auto& self=*static_cast<NativeReceiver*>(context);
    self.ready=false;
    dsd_app_frontend_runtime_stop();
    rtl_stream_wideband_spectrum_set_enabled(0);
}
void NativeReceiver::run() {
#ifdef BSDR_ANDROID
    if(config.singleMode==3){
        fm.hz=std::llround(std::stod(config.frequency)*1e6);
        fm.gain=std::stoi(config.gain);fm.sql=std::stoi(config.squelch);
        fm.volume=config.volume;fm.mute=config.muted;
        {std::lock_guard guard(fm.lock);fm.sequence=0;}
        auto status=fm.run(stopping,ready);
        {std::lock_guard guard(statusMutex);workerStatus=status;}
        ready=false;running=false;return;
    }
    extern void bsdr_android_prepare_usb();
    bsdr_android_prepare_usb();
    if(config.captureRateHz){auto rate=std::to_string(config.captureRateHz);setenv("BSDR_RTL_CAPTURE_RATE_HZ",rate.c_str(),1);}else unsetenv("BSDR_RTL_CAPTURE_RATE_HZ");
#endif
    auto* opts=static_cast<dsd_opts*>(std::calloc(1,sizeof(dsd_opts)));
    auto* state=static_cast<dsd_state*>(std::calloc(1,sizeof(dsd_state)));
    int result=-1;
    if(opts && state) {
        dsd_exitflag_store(0);
        initOpts(opts); initState(state);
        std::vector<std::string> args={"bsdr",config.singleMode==1?"-fA":config.singleMode==2?"-fM":(config.calibration || config.p25Phase==1)?"-f1":config.p25Phase==2?"-f2":"-ft","-i",
            config.replay?"iqreplay:"+config.input:config.input.empty()?"rtl:"+config.device+":"+config.frequency+"M:"+config.gain+":0:48:0:2":config.input,
            "-o","pulse","-g",std::to_string(config.volume/10.0),"--squelch",config.squelch};
        if(config.singleMode==1 || config.singleMode==2){
            args.insert(args.end(),{"-n",std::to_string(std::max(1,config.volume))});
        }else args.insert(args.begin()+2,"-mq");
        if(config.replay) {
            args.push_back("--iq-replay");args.push_back(config.input);
            args.push_back("--iq-replay-rate");args.push_back("realtime");
            if(config.loop) args.push_back("--iq-loop");
        }
        if(!config.frameLog.empty()) {args.push_back("--frame-log");args.push_back(config.frameLog);}
        if(!config.p25System.empty()) {args.push_back("-X");args.push_back(config.p25System);}
        if(config.trunk && !config.calibration) args.push_back("-T");
        if(!config.groups.empty()) {args.push_back("-G");args.push_back(config.groups);}
        std::vector<char*> argv; for(auto& arg:args) argv.push_back(arg.data()); argv.push_back(nullptr);
        int exitCode=1;
        int rc=dsd_runtime_bootstrap(static_cast<int>(args.size()),argv.data(),opts,state,nullptr,&exitCode);
        if(rc==DSD_BOOTSTRAP_CONTINUE && !stopping) {
            // The engine's combined P25 preset also enables DMR. BSDR is P25-only;
            // retain its P1/P2 timing and two-slot audio setup, without DMR hunting.
            opts->frame_dmr=0;
            if(config.controlOnly)opts->audio_out=0;
            if(config.selectedSlot>=0) {opts->slot1_on=config.selectedSlot==0;opts->slot2_on=config.selectedSlot==1;}
            // Install policy before decoding begins, preventing a startup audio leak.
            // ID 0 is BSDR's UI catch-all; the engine receives the actual range.
            bool policyReady=true;
            if(!config.calibration) {
                std::lock_guard lock(statusMutex);
                if(defaultMute && !config.singleMode) {
                    dsd_tg_policy_entry fallback{};
                    std::snprintf(fallback.mode,sizeof fallback.mode,"%s",initialListening.contains(0) && initialListening.at(0)?"A":"B");
                    // set_mode edits EXISTING ranges only. Include ID 0 so audio whose
                    // talkgroup is not yet known also obeys the fallback mute.
                    policyReady=dsd_tg_policy_set_fields(state,0,65535,&fallback,DSD_TG_POLICY_FIELD_LISTEN)==0;
                    for(auto [id,enabled]:initialListening)if(id>0)
                        policyReady=(dsd_tg_policy_set_mode(state,id,id,enabled?"A":"B")==0) && policyReady;
                }
            }
            std::fprintf(stderr,"BSDR decoder: Phase 1=%d Phase 2=%d DMR=%d; QPSK=%d\n",
                         opts->frame_p25p1,opts->frame_p25p2,opts->frame_dmr,opts->mod_qpsk);
            opts->frontend_kind=DSD_FRONTEND_NONE;
            opts->errorbars=0;opts->verbose=0;
            if(config.calibration || config.muted || config.volume==0) opts->audio_out=0;
            if(!config.recordings.empty()) std::snprintf(opts->wav_out_dir,sizeof opts->wav_out_dir,"%s",config.recordings.c_str());
            dsd_engine_lifecycle_hooks hooks{started,ended,this};
            if(policyReady)result=dsd_engine_run_with_lifecycle(opts,state,&hooks);
            else {
                std::fprintf(stderr,"BSDR: cannot install alias policy; decoder stopped to preserve mute settings.\n");
                result=1;dsd_engine_release_outputs(opts,state);
            }
        } else {result=exitCode;dsd_engine_release_outputs(opts,state);}
        freeState(state);
    }
    std::free(opts); std::free(state);
    {std::lock_guard lock(statusMutex);workerStatus=result==0?"Decoder stopped / Enter Start":"Decoder failed ("+std::to_string(result)+") / Enter retry / decoder.log";}
    ready=false;running=false;
}
bool NativeReceiver::fresh() const {
    return running && !userPaused && !spectrum.db.empty() && std::chrono::steady_clock::now()-lastFrame<std::chrono::seconds(2);
}
void NativeReceiver::update(const std::string& frequency,const std::string&,const std::string& gain) {
    if(calibrating()) {advanceCalibration();message=calibrationStatus();return;}
    if(userPaused) {
        message=running?"Decoder stopping...":"Decoder stopped / Enter Start";
        calls.clear();spectrum.db.clear();return;
    }
    if(running)return;
    {std::lock_guard lock(statusMutex);message=workerStatus;}
    calls.clear();spectrum.db.clear();
    if(config.replay || !config.input.empty() || stopping || config.singleMode==3)return;
    auto now=std::chrono::steady_clock::now();
    if(retryAt.time_since_epoch().count()==0)retryAt=now+std::chrono::seconds(3);
    if(now<retryAt)return;
    if(worker.joinable())worker.join();
    // A temporary scan fallback has no saved frequency. Retry the current tune.
    if(!frequency.empty())config.frequency=frequency;
    config.gain=gain;serial=0;ready=false;running=true;retryAt={};
    worker=std::thread([this]{run();});
    message="Retrying native RTL-SDR input";
}
void NativeReceiver::process() {
    if(userPaused || !ready || !running) return;
#ifdef BSDR_ANDROID
    if(config.singleMode==3){
        std::lock_guard guard(fm.lock);
        if(serial!=fm.sequence){
            serial=fm.sequence;center=fm.tuned;span=FmAudio::rate;
            spectrum.append(fm.fft.data(),fm.fft.size());spectrum.transform();
            lastFrame=std::chrono::steady_clock::now();
        }
        message=fresh()?"FM / live RF":"FM / waiting for input";return;
    }
#endif
    float bins[DSD_WIDEBAND_SPECTRUM_BINS]; uint32_t hz=0,width=0,frame=0;
    int count=rtl_stream_wideband_spectrum_get(bins,DSD_WIDEBAND_SPECTRUM_BINS,&hz,&width,&frame);
    if(count>0 && frame!=serial) {
        serial=frame;center=hz;span=width;spectrum.db.assign(bins,bins+count);++spectrum.frames;lastFrame=std::chrono::steady_clock::now();
    }
    if(std::chrono::steady_clock::now()-lastPoll<std::chrono::milliseconds(100)) return;
    lastPoll=std::chrono::steady_clock::now();
    const auto* state=dsd_app_get_latest_snapshot();
    const auto* opts=dsd_app_get_latest_opts_snapshot();
    if(!state || !opts) return;
    if(calibrating()) {
        auto expected=parseSiteIdentity(expectedIdentity);
        std::array<unsigned,4> observed={static_cast<unsigned>(state->p2_wacn),static_cast<unsigned>(state->p2_sysid),static_cast<unsigned>(state->p2_rfssid),static_cast<unsigned>(state->p2_siteid)};
        bool matches=expectedIdentity.empty() || observed==expected;
        if(!matches)notice="Control identity pending or differs from profile";
        if(calibrationStage==CalibrationStage::Dwell && matches)
            calibrationScores[calibrationIndex].observe(state->p25_last_cc_msg_time_m,
                state->p25_p1_fec_ok,state->p25_p1_fec_err,dsd_decode_now_mono_s());
        calls.clear();message=calibrationStatus();return;
    }
    if(config.singleMode) {
        calls.clear();
        const char* mode=config.singleMode==1?"NFM":"AM";
        message=std::string(mode)+(fresh()?" / live RF":" / waiting for input");
        return;
    }
    double age=dsd_decode_now_mono_s()-state->p25_last_cc_msg_time_m;
    bool verified=state->p25_last_cc_msg_time_m>engineStartedAt && age>=0 && age<5;
    if(verified) {
        char identity[64];std::snprintf(identity,sizeof identity,"%05llX/%03llX/%llX/%llX",state->p2_wacn,state->p2_sysid,state->p2_rfssid,state->p2_siteid);
        receptionStatus=std::string("P25 control verified / ")+identity;
    } else receptionStatus="Waiting for valid control / c rescans";
    if(confirmedSession!=sessionNumber.load()) {confirmedSession=sessionNumber.load();confirmedListening.clear();}
    std::map<int,bool> wanted;
    {std::lock_guard lock(statusMutex);wanted=initialListening;}
    // Evaluate exact IDs; the catch-all is checked using an ID with no exact override.
    uint32_t unknown=65535;while(unknown && wanted.contains(unknown))--unknown;
    for(auto [id,enabled]:wanted) {
        (void)enabled;if(id==0 && !unknown)continue;
        dsd_tg_policy_decision decision{};
        dsd_tg_policy_evaluate_group_call(opts,state,id?id:unknown,0,0,0,&decision);
        bool actual=(decision.block_reasons&DSD_TG_POLICY_BLOCK_MODE)==0;
        if(!confirmedListening.contains(id) || confirmedListening[id]!=actual)
            std::fprintf(stderr,"BSDR alias %d: %s (decoder policy confirmed)\n",id,actual?"listening":"muted");
        confirmedListening[id]=actual;
    }
    calls.clear();
    long cc=dsd_app_cc_freq(state),vc=dsd_app_vc_freq(state);
    if(cc) calls.push_back({"P25 control","P25-P1",cc/1e6,0,0,2});
    for(uint8_t slot=0;slot<2;++slot) {
        dsd_app_slot_call call{};
        dsd_app_slot_call_view(state,slot,dsd_decode_now_mono_s(),&call);
        if(call.state!=DSD_APP_CALL_LINE_ACTIVE && call.state!=DSD_APP_CALL_LINE_ENDED) continue;
        int status=call.state==DSD_APP_CALL_LINE_ENDED?8:call.enc?4:call.kind==DSD_CALL_KIND_DATA?3:1;
        calls.push_back({call.name[0]?call.name:call.tg_text,call.protocol_label,vc/1e6,
                         static_cast<int>(call.src_id),static_cast<int>(call.tg_id),status});
    }
    bool voiceActive=false;for(const auto& call:calls)if(call.target>0 && (call.state==0 || call.state==1 || call.state==4))voiceActive=true;
    if(!config.replay && config.input.empty() && config.trunk && !controlCandidates.empty() && controlRecovery.observe(dsd_decode_now_mono_s(),verified,voiceActive))
        controlRecoveryRequested=true;
    notice=state->ui_msg;
    message=fresh()?(std::string(config.replay?"Decoder running / IQ REPLAY / ":"Decoder running / live RF / ")+std::to_string(calls.size())+" entries"):config.replay?"Decoder running / waiting for replay":"Decoder running / waiting for input";
    if(bsdr_audio_offline())message+=" / audio offline";
}
std::string NativeReceiver::apply(const std::string& name,const std::string& value,uint32_t talkgroup) {
    if(calibrating() && name!="Profile" && name!="Filter" && name!="Sort" && name!="Pause" && name!="Limit" && name!="Talkgroup" && name!="Name")
        return "Cancel control calibration with Enter before changing receiver settings";
#ifdef BSDR_ANDROID
    if(config.singleMode==3){
        if(name=="Frequency")fm.hz=std::llround(std::stod(value)*1e6);
        else if(name=="Gain")fm.gain=std::stoi(value);
        else if(name=="Squelch")fm.sql=std::stoi(value);
        else if(name=="Volume")fm.volume=std::stoi(value);
        else if(name=="Mute")fm.mute=value=="On";
        else if(name=="Recording")return "Recording unavailable in broadcast FM";
        else if(name=="Sample rate")return "FM uses 1.536 Msps";
        return "";
    }
    if(name=="Sample rate"){
        if(config.replay)return "Recorded IQ sample rate is fixed";
        if(running)return "Stop reception before changing sample rate";
        try{config.captureRateHz=bsdrSampleRateHz(value);return "";}catch(const std::exception& e){return e.what();}
    }
#endif
    if(name=="Profile" || name=="Filter" || name=="Sort" || name=="Pause" || name=="Limit" || name=="Talkgroup" || name=="Name") return "";
    if(!ready || !running) {
        // Configuration can be edited before explicitly starting the receiver.
        if(userPaused && !running && (name=="Frequency" || name=="Gain" || name=="Squelch" || name=="Volume" || name=="Mute"))return "";
        if((name=="Recording" || name=="Hold") && value=="Off")return "";
        return "Start the decoder before changing "+name;
    }
    int result=-1;
    if(name=="Frequency") result=dsd_app_command_set_u32(config.singleMode?DSD_APP_CMD_MANUAL_TUNE:DSD_APP_CMD_RTL_SET_FREQ,static_cast<uint32_t>(std::llround(std::stod(value)*1e6)));
    else if(name=="Gain") result=dsd_app_command_set_i32(DSD_APP_CMD_RTL_SET_GAIN,static_cast<int32_t>(std::stod(value)));
    else if(name=="Squelch") {double db=std::stod(value);result=dsd_app_command_submit(DSD_APP_CMD_RTL_SET_SQL_DB,&db,sizeof db);}
    else if(name=="Volume") {
        int level=std::stoi(value);
        result=(config.singleMode==1 || config.singleMode==2)
            ?dsd_app_command_set_i32(DSD_APP_CMD_AGAIN_SET,std::max(1,level))
            :dsd_app_command_set_i32(DSD_APP_CMD_GAIN_SET,std::max(1,level/10));
        bool silent=config.muted || level==0;
        const auto* opts=dsd_app_get_latest_opts_snapshot();
        if(opts && (opts->audio_out==0)!=silent) result=dsd_app_command_action(DSD_APP_CMD_TOGGLE_MUTE);
        config.volume=level;
    }
    else if(name=="Mute") {
        config.muted=value=="On";
        bool silent=config.muted || config.volume==0;
        const auto* opts=dsd_app_get_latest_opts_snapshot();
        if(opts && (opts->audio_out==0)==silent) return "";
        result=dsd_app_command_action(DSD_APP_CMD_TOGGLE_MUTE);
    }
    else if(name=="Recording") result=dsd_app_command_action(value=="On"?DSD_APP_CMD_WAV_START:DSD_APP_CMD_WAV_STOP);
    else if(name=="Hold") {
        if(value=="On" && !talkgroup) return "Select an active talkgroup before Hold";
        result=dsd_app_command_set_u32(DSD_APP_CMD_TG_HOLD_SET,value=="On"?talkgroup:0);
    } else return "";
    return result>0?"":"Decoder rejected the request";
}

std::string NativeReceiver::decoderState() const {
    if(calibrating())return "Calibrating";
    if(userPaused)return running?"Stopping":"Stopped";
    if(!running)return "Failed";
    return ready?"Running":"Starting";
}
bool NativeReceiver::toggle(const std::string& frequency,const std::string& gain,const std::string& squelch,int volume,bool muted) {
    if(running) {
        if(userPaused)return false;
        userPaused=true;stopping=true;
        dsd_app_command_action(DSD_APP_CMD_QUIT);dsd_exitflag_store(1);
        calls.clear();spectrum.reset();message="Decoder stopping...";
        return true;
    }
    if(worker.joinable())worker.join();
    config.frequency=frequency;config.gain=gain;config.squelch=squelch;config.volume=volume;config.muted=muted;
    userPaused=false;stopping=false;ready=false;running=true;
    serial=center=span=0;lastFrame={};lastPoll={};retryAt={};calls.clear();notice.clear();spectrum.reset();
    controlRecovery.reset(dsd_decode_now_mono_s());controlRecoveryRequested=false;
    message="Decoder starting...";
    worker=std::thread([this]{run();});
    return true;
}

bool NativeReceiver::listen(uint32_t talkgroup,bool enabled) {
    if(!ready || !running || stopping || calibrating())return false;
    dsd_app_tg_listen_payload payload{};
    payload.id_start=talkgroup;payload.id_end=talkgroup?talkgroup:65535;payload.listen=enabled?1:0;payload.table_index=-1;
    bool queued=dsd_app_command_submit(DSD_APP_CMD_TG_LISTEN_SET,&payload,sizeof payload)>0;
    return queued;
}

void NativeReceiver::stopWorker() {
    userPaused=true;stopping=true;
    if(running) {dsd_app_command_action(DSD_APP_CMD_QUIT);dsd_exitflag_store(1);}
}
bool NativeReceiver::beginCalibration(const std::vector<std::string>& candidates,int seconds,
                                      const std::string& gain,const std::string& squelch) {
    if(running || calibrating() || candidates.empty() || (!config.replay && !config.input.empty()))return false;
    if(worker.joinable())worker.join();
    calibrationScores.clear();for(const auto& f:candidates)calibrationScores.push_back({f});
    calibrationIndex=0;calibrationSeconds=std::clamp(seconds,1,60);
    calibrationCancelled=false;calibrationResult.reset();config.calibration=true;
    config.gain=gain;config.squelch=squelch;
    launchCalibrationCandidate();return true;
}
void NativeReceiver::launchCalibrationCandidate() {
    config.frequency=calibrationScores[calibrationIndex].frequency;
    calibrationScores[calibrationIndex].anchor=dsd_decode_now_mono_s();
    userPaused=false;stopping=false;ready=false;running=true;
    serial=center=span=0;lastFrame={};lastPoll={};retryAt={};calls.clear();notice.clear();spectrum.reset();
    calibrationStage=CalibrationStage::Starting;
    // Bound device acquisition separately from the actual measurement window.
    calibrationDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
    worker=std::thread([this]{run();});
}
void NativeReceiver::cancelCalibration() {
    if(!calibrating())return;
    calibrationCancelled=true;stopWorker();calibrationStage=CalibrationStage::Stopping;
}
void NativeReceiver::advanceCalibration() {
    auto now=std::chrono::steady_clock::now();
    if(calibrationStage==CalibrationStage::Starting) {
        if(ready && running) {calibrationScores[calibrationIndex].anchor=engineStartedAt.load();calibrationStage=CalibrationStage::Dwell;calibrationDeadline=now+std::chrono::seconds(calibrationSeconds);}
        else if(!running || now>=calibrationDeadline) {stopWorker();calibrationStage=CalibrationStage::Stopping;}
    } else if(calibrationStage==CalibrationStage::Dwell && (!running || now>=calibrationDeadline)) {
        stopWorker();calibrationStage=CalibrationStage::Stopping;
    }
    if(calibrationStage!=CalibrationStage::Stopping || running)return;
    if(worker.joinable())worker.join();
    const auto& score=calibrationScores[calibrationIndex];
    std::fprintf(stderr,"BSDR calibration %s MHz: observations=%u good=%u bad=%u\n",
                 score.frequency.c_str(),score.observations,score.good,score.bad);
    if(!calibrationCancelled && ++calibrationIndex<calibrationScores.size()) {launchCalibrationCandidate();return;}
    config.calibration=false;userPaused=true;stopping=false;calibrationStage=CalibrationStage::Idle;
    if(calibrationCancelled)message="Control calibration cancelled / Enter Start";
    else {
        auto best=bestControl(calibrationScores);
        calibrationResult=best?calibrationScores[*best].frequency:std::string{};
        message=best?"Control calibration complete":"No valid P25 control found / Enter retry";
    }
}
std::string NativeReceiver::calibrationStatus() const {
    if(!calibrating())return message;
    auto left=std::chrono::duration_cast<std::chrono::seconds>(calibrationDeadline-std::chrono::steady_clock::now()).count();
    const auto& score=calibrationScores[std::min(calibrationIndex,calibrationScores.size()-1)];
    return "Calibrating "+std::to_string(calibrationIndex+1)+"/"+std::to_string(calibrationScores.size())+
        " / "+score.frequency+" MHz / "+(calibrationStage==CalibrationStage::Starting?"starting":
        calibrationStage==CalibrationStage::Stopping?"stopping":std::to_string(std::max<decltype(left)>(0,left))+"s / "+std::to_string(score.observations)+" valid observations")+" / Enter Cancel";
}
