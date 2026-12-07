// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <string>
#include <vector>
namespace audio_diagnostics {
struct Reply {int code; std::string output;};
using Command=std::function<Reply(const std::vector<std::string>&)>;
struct Diagnosis {bool repaired=false,blocked=false;std::string message;};
// Explicit Pulse endpoints (including regression sockets) must never repair host audio.
inline Diagnosis check(const Command& run,bool explicitServer,bool playbackFailed=false) {
    if(explicitServer)return {false,false,"custom audio server; host repair skipped"};
    auto sink=run({"wpctl","inspect","@DEFAULT_AUDIO_SINK@"});
    auto service=run({"systemctl","--user","is-failed","phone-audio.service"});
    bool missing=sink.code==0 && (sink.output.find("node.name") == std::string::npos || sink.output.find("auto_null")!=std::string::npos);
    missing=missing || (sink.code!=0 && sink.code!=127);
    bool failed=service.output.find("failed")!=std::string::npos && service.code==0;
    bool repaired=false;
    if(missing || failed || playbackFailed) {
        auto loaded=run({"systemctl","--user","show","phone-audio.service","--property=LoadState","--value"});
        if(loaded.code!=0 || loaded.output.find("loaded")==std::string::npos)
            return {false,missing,"speaker routing unavailable; phone-audio.service is not installed"};
        auto repair=run({"systemctl","--user","restart","phone-audio.service"});
        if(repair.code!=0)return {false,true,"speaker routing repair failed; check phone-audio.service / sound-device access"};
        repaired=true;
        sink=run({"wpctl","inspect","@DEFAULT_AUDIO_SINK@"});
        if(sink.code!=0 || sink.output.find("auto_null")!=std::string::npos || sink.output.find("node.name")==std::string::npos)
            return {true,true,"routing restarted but no real output; check active login / sound-device access"};
    }
    auto volume=run({"wpctl","get-volume","@DEFAULT_AUDIO_SINK@"});
    if(volume.code==0 && volume.output.find("[MUTED]")!=std::string::npos)
        return {repaired,true,"system output is muted; unmute speaker and test again"};
    if(volume.code==0 && volume.output.find("Volume: 0.00")!=std::string::npos)
        return {repaired,true,"system volume is zero; raise speaker volume and test again"};
    return {repaired,false,repaired?"speaker routing repaired":sink.code==127?"routing diagnostics unavailable (wpctl missing)":""};
}
}
