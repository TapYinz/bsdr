// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio_test.hpp"
#include "audio_diagnostics.hpp"
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <chrono>
#include <cstdlib>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <dlfcn.h>
extern char** environ;
#include <pulse/simple.h>
#include <pulse/error.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
extern "C" void bsdr_audio_transport_cancel(const std::atomic<bool>* token);
namespace {
std::string accessHelper() {
    std::error_code error;
    auto exe=std::filesystem::read_symlink("/proc/self/exe",error);
    if(error)return {};
    return (exe.parent_path().parent_path()/"libexec/bsdr-audio-access.py").string();
}

// No shell; bounded output and deadline, with cancellation on application exit.
audio_diagnostics::Reply command(const std::vector<std::string>& args,const std::atomic<bool>& cancel) {
    int pipefd[2];
    if(pipe2(pipefd,O_CLOEXEC)!=0)return {-1,"pipe failed"};
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions,pipefd[1],STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions,pipefd[1],STDERR_FILENO);
    posix_spawn_file_actions_addopen(&actions,STDIN_FILENO,"/dev/null",O_RDONLY,0);
    std::vector<char*> argv;
    for(const auto& arg:args)argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    pid_t pid=-1;
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes,POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes,0);
    int error=posix_spawnp(&pid,argv[0],&actions,&attributes,argv.data(),environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    close(pipefd[1]);
    if(error){close(pipefd[0]);return {error==ENOENT?127:-1,"command unavailable"};}
    fcntl(pipefd[0],F_SETFL,O_NONBLOCK);
    std::string output;
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(args[0]=="/usr/bin/sudo"?330:args[0]=="systemctl" && args.size()>2 && args[2]=="restart"?40:3);
    int status=0;
    for(;;) {
        char buffer[1024];ssize_t n;
        while((n=read(pipefd[0],buffer,sizeof(buffer)))>0)if(output.size()<8192)output.append(buffer,std::min<size_t>(n,8192-output.size()));
        if(waitpid(pid,&status,WNOHANG)==pid)break;
        if(cancel || std::chrono::steady_clock::now()>deadline) {
            kill(-pid,SIGTERM);
            bool reaped=false;
            for(int attempt=0;attempt<10;++attempt) {
                if(waitpid(pid,&status,WNOHANG)==pid){reaped=true;break;}
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            if(!reaped) {kill(-pid,SIGKILL);while(waitpid(pid,&status,0)<0 && errno==EINTR){}}
            close(pipefd[0]);return {-1,cancel?"cancelled":"command timed out"};
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    char buffer[1024];ssize_t n;
    while((n=read(pipefd[0],buffer,sizeof(buffer)))>0)if(output.size()<8192)output.append(buffer,std::min<size_t>(n,8192-output.size()));
    close(pipefd[0]);
    return {WIFEXITED(status)?WEXITSTATUS(status):-1,output};
}
}
AudioTest::~AudioTest() {cancel=true;if(worker.joinable())worker.join();}
bool AudioTest::start(int volume,bool muted) {
    if(busy.exchange(true))return false;
    if(worker.joinable())worker.join();
    cancel=false;
    {std::lock_guard lock(mutex);permissionOffer.clear();}
    worker=std::thread([this,volume,muted] {
        std::string result;
        const char* server=std::getenv("PULSE_SERVER");
        bool customServer=server && *server;
        if(!customServer) {
            std::vector<std::string> args={"python3",accessHelper(),"probe"};
            {std::lock_guard lock(mutex);for(const auto& card:observedDenied) {args.push_back("--observed-denied");args.push_back(card);}}
            auto probe=command(args,cancel);
            if(probe.code==0 && (probe.output.starts_with("configure\t") || probe.output.starts_with("undo\t"))) {
                std::lock_guard lock(mutex);permissionOffer=probe.output;
            }
        }
        if(muted || volume==0)result="Audio Test: muted / raise Volume and turn Mute Off";
        else {
            auto run=[this](const std::vector<std::string>& args){return command(args,cancel);};
            auto diagnosis=audio_diagnostics::check(run,customServer);
            if(diagnosis.blocked || cancel) {
                {std::lock_guard lock(mutex);completed=cancel?"Audio Test cancelled":"Audio Test failed: "+diagnosis.message;}
                busy=false;return;
            }
            bsdr_audio_transport_cancel(&cancel);
            pa_sample_spec format{PA_SAMPLE_S16NE,48000,1};
            pa_buffer_attr buffering{static_cast<uint32_t>(-1),9600,static_cast<uint32_t>(-1),static_cast<uint32_t>(-1),static_cast<uint32_t>(-1)};
            int error=0;
            auto play=[&]() {
                pa_simple* stream=pa_simple_new(nullptr,"BSDR",PA_STREAM_PLAYBACK,nullptr,"Audio Test",&format,nullptr,&buffering,&error);
                bool okay=stream!=nullptr;
                // Two 180ms, 660Hz notes with 10ms ramps and a 120ms gap.
                std::vector<int16_t> samples(48000*48/100);
                constexpr double pi=3.14159265358979323846;
                for(size_t i=0;i<samples.size();++i) {
                    double time=i/48000.0,local=std::fmod(time,.30);
                    double envelope=local<.18?std::clamp(std::min(local,.18-local)/.01,0.0,1.0):0.0;
                    samples[i]=static_cast<int16_t>(std::lround(32767*.12*std::clamp(volume,0,100)/100.0*envelope*std::sin(2*pi*660*time)));
                }
                for(size_t offset=0;okay && offset<samples.size() && !cancel;offset+=480) {
                    size_t count=std::min<size_t>(480,samples.size()-offset);
                    okay=pa_simple_write(stream,samples.data()+offset,count*sizeof(int16_t),&error)==0;
                }
                if(okay && !cancel)okay=pa_simple_drain(stream,&error)==0;
                if(stream)pa_simple_free(stream);
                return okay;
            };
            bool okay=play();
            if(!okay && !cancel && !customServer && !diagnosis.repaired) {
                diagnosis=audio_diagnostics::check(run,false,true);
                if(diagnosis.repaired && !diagnosis.blocked && !cancel)okay=play();
            }
            result=cancel?"Audio Test cancelled":okay?"Audio Test: "+(diagnosis.repaired?std::string("routing repaired; "):std::string())+"tones sent (confirm you hear them)":"Audio Test failed: "+(diagnosis.message.empty()?std::string(pa_strerror(error)):diagnosis.message+"; "+pa_strerror(error));
            bsdr_audio_transport_cancel(nullptr);
        }
        {std::lock_guard lock(mutex);completed=std::move(result);}
        busy=false;
    });
    return true;
}
std::string AudioTest::takeResult() {
    std::lock_guard lock(mutex);
    std::string result;result.swap(completed);return result;
}

std::string AudioTest::takePermissionOffer() {
    std::lock_guard lock(mutex);
    std::string result;result.swap(permissionOffer);return result;
}
bool AudioTest::changeAccess(const std::string& action,const std::string& card) {
    if(action!="configure" && action!="undo")return false;
    if(busy.exchange(true))return false;
    if(worker.joinable())worker.join();
    cancel=false;
    worker=std::thread([this,action,card] {
        const char* server=std::getenv("PULSE_SERVER");
        auto reply=server && *server?audio_diagnostics::Reply{1,"Custom audio server; host access changes disabled"}:
            command({"/usr/bin/sudo","-A","/usr/bin/python3",accessHelper(),action,"--card",card,"--uid",std::to_string(getuid())},cancel);
        std::string result=cancel?"Audio access cancelled":reply.code==0?reply.output:
            "Audio access failed: "+reply.output+" (administrator authentication / sudo askpass required)";
        for(char& ch:result)if(static_cast<unsigned char>(ch)<32)ch=' ';
        if(reply.code==0 && action=="configure" && !cancel) {
            auto routing=command({"systemctl","--user","restart","phone-audio.service"},cancel);
            result+="; run F10 again to verify playback";
            // Generic systems need not have the phone-specific routing service.
            (void)routing;
        }
        {std::lock_guard lock(mutex);completed=std::move(result);}
        busy=false;
    });
    return true;
}

// Cheap permission samples retain evidence when access returns before F10 is pressed.
// Resolve the public sd-login API dynamically; unsupported systems simply skip it.
void AudioTest::observeAccess() {
    const char* server=std::getenv("PULSE_SERVER");
    if(server && *server)return;
    auto now=std::chrono::steady_clock::now();
    if(now<nextObservation)return;
    nextObservation=now+std::chrono::milliseconds(500);
    static void* library=dlopen("libsystemd.so.0",RTLD_LAZY|RTLD_LOCAL);
    using SeatActive=int(*)(const char*,char**,uid_t*);
    static SeatActive seatActive=library?reinterpret_cast<SeatActive>(dlsym(library,"sd_seat_get_active")):nullptr;
    if(!seatActive)return;
    uid_t uid=static_cast<uid_t>(-1);
    int state=seatActive("seat0",nullptr,&uid);
    if((state>=0 && uid==getuid()) || (state<0 && state!=-ENODATA))return;
    std::error_code error;
    for(const auto& card:std::filesystem::directory_iterator("/sys/class/sound",error)) {
        auto name=card.path().filename().string();
        if(!name.starts_with("card") || name.size()<5 || !std::all_of(name.begin()+4,name.end(),[](char c){return c>='0' && c<='9';}))continue;
        auto node="/dev/snd/controlC"+name.substr(4);
        if(access(node.c_str(),R_OK|W_OK)==0 || errno!=EACCES)continue;
        std::string identity;std::ifstream input(card.path()/"id");std::getline(input,identity);
        if(!identity.empty()) {std::lock_guard lock(mutex);observedDenied.insert(identity);}
    }
}
