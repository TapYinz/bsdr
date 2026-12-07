#pragma once
// One recovery request after a sustained lack of valid control, never during a call.
// A new session (including an explicit retry) creates a new acquisition window.
struct ControlRecovery {
    double last=0;
    bool requested=false;
    void reset(double now){last=now;requested=false;}
    bool observe(double now,bool validControl,bool voiceActive) {
        if(validControl || voiceActive){last=now;return false;}
        if(!requested && now-last>=15){requested=true;return true;}
        return false;
    }
};
