// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated policy tests: no commands, audio server, speaker, or tuner touched.
#include "audio_diagnostics.hpp"
#include <cassert>
#include <iostream>
using namespace audio_diagnostics;
int main() {
    bool dummy=false,failed=false,mute=false,zero=false,repairFails=false,noService=false,noTools=false;
    int restarts=0,calls=0;
    Command run=[&](const std::vector<std::string>& args)->Reply {
        ++calls;
        if(args[0]=="wpctl") {
            if(noTools)return {127,""};
            if(args[1]=="inspect")return {0,dummy?"node.name = auto_null":"node.name = alsa_output.platform-sound.pro-output-2"};
            return {0,mute?"Volume: 1.00 [MUTED]":zero?"Volume: 0.00":"Volume: 0.50"};
        }
        if(args[2]=="is-failed")return {failed?0:1,failed?"failed":"active"};
        if(args[2]=="show")return {0,noService?"not-found":"loaded"};
        assert(args[2]=="restart");++restarts;
        if(repairFails)return {1,"unavailable"};
        dummy=false;failed=false;return {0,""};
    };
    auto d=check(run,false);assert(!d.blocked && !d.repaired && restarts==0);
    dummy=true;failed=true;d=check(run,false);assert(d.repaired && !d.blocked && restarts==1);
    mute=true;d=check(run,false);assert(d.blocked && d.message.find("muted")!=std::string::npos && restarts==1);
    mute=false;zero=true;assert(check(run,false).blocked);zero=false;
    d=check(run,false,true);assert(d.repaired && restarts==2);
    dummy=true;repairFails=true;d=check(run,false);assert(d.blocked && !d.repaired && restarts==3);
    noService=true;d=check(run,false);assert(d.blocked && restarts==3);
    int before=calls;d=check(run,true,true);assert(!d.blocked && calls==before && restarts==3);
    dummy=false;failed=false;noTools=true;d=check(run,false);assert(!d.blocked && restarts==3);
    std::cout<<"PASS audio diagnostics: healthy, dummy/failed routing recovery, mute/zero, playback retry, repair failure, missing service/tools, custom server isolation\n";
}
