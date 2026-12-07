// SPDX-License-Identifier: Apache-2.0
// Unsigned interleaved 8-bit I/Q from Osmocom rtl_sdr, through a bounded pipe.
#pragma once
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <complex>
#include <csignal>
#include <cstdint>
#include <fcntl.h>
#include <fstream>
#include <numbers>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

struct IQSpectrum {
    static constexpr size_t count=2048;
    std::array<unsigned char,count*2+2> ring{};
    size_t cursor=0;
    uint64_t bytes=0, frames=0;
    std::vector<double> db;
    void reset() { cursor=0; bytes=frames=0; db.clear(); }
    void append(const unsigned char* data,size_t size) {
        for(size_t i=0;i<size;++i) {ring[cursor]=data[i];cursor=(cursor+1)%ring.size();}
        bytes+=size;
    }
    bool transform() {
        if(bytes<count*2) return false;
        // Ignore an incomplete final I/Q pair without swapping I and Q.
        size_t start=(cursor+ring.size()-count*2-bytes%2)%ring.size();
        std::vector<std::complex<double>> fft(count);
        std::complex<double> mean{};
        for(size_t i=0;i<count;++i) {
            size_t p=(start+i*2)%ring.size();
            fft[i]={(ring[p]-127.5)/127.5,(ring[(p+1)%ring.size()]-127.5)/127.5};
            mean+=fft[i];
        }
        mean/=static_cast<double>(count);
        double sum=0;
        for(size_t i=0;i<count;++i) {
            double window=.5-.5*std::cos(2*std::numbers::pi*i/(count-1));
            fft[i]=(fft[i]-mean)*window;sum+=window;
        }
        for(size_t i=1,j=0;i<count;++i) {
            size_t bit=count>>1;
            for(;j&bit;bit>>=1) j^=bit;
            j^=bit;if(i<j) std::swap(fft[i],fft[j]);
        }
        for(size_t length=2;length<=count;length<<=1) {
            auto step=std::polar(1.0,-2*std::numbers::pi/length);
            for(size_t i=0;i<count;i+=length) {
                std::complex<double> w{1,0};
                for(size_t j=0;j<length/2;++j) {
                    auto a=fft[i+j],b=fft[i+j+length/2]*w;
                    fft[i+j]=a+b;fft[i+j+length/2]=a-b;w*=step;
                }
            }
        }
        bool first=db.empty();if(first) db.resize(count,-120);
        for(size_t i=0;i<count;++i) {
            double power=std::norm(fft[(i+count/2)%count])/(sum*sum);
            double value=std::clamp(10*std::log10(std::max(power,1e-12)),-120.0,0.0);
            db[i]=first?value:.65*value+.35*db[i];
        }
        ++frames;return true;
    }
};

class RtlInput {
    pid_t child=-1;
    int pipefd=-1;
    std::string command,device,logPath;
    using Time=std::chrono::steady_clock;
    Time::time_point retry{},lastSample{};
    bool dirty=false;
    void stop() {
        if(pipefd>=0) {close(pipefd);pipefd=-1;}
        if(child>0) {
            kill(child,SIGTERM);
            int status=0;bool reaped=false;
            for(int i=0;i<20;++i) {
                if(waitpid(child,&status,WNOHANG)!=0) {reaped=true;break;}
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            if(!reaped) {kill(child,SIGKILL);waitpid(child,&status,0);}
            child=-1;
        }
    }
    void failed(const std::string& text) {
        stop(); spectrum.reset();message=text; retry=Time::now()+std::chrono::seconds(3);
    }
public:
    IQSpectrum spectrum;
    std::string message="Waiting for RTL-SDR";
    RtlInput(std::string executable,std::string index,std::string log):
        command(std::move(executable)),device(std::move(index)),logPath(std::move(log)){}
    virtual ~RtlInput() {stop();}
    RtlInput(const RtlInput&)=delete;
    RtlInput& operator=(const RtlInput&)=delete;
    virtual double frequencyMHz() const {return 0;}
    virtual double spanMHz() const {return 0;}
    virtual bool fresh() const {return !spectrum.db.empty() && Time::now()-lastSample<std::chrono::seconds(2);}
    virtual void restart() {stop();spectrum.reset();retry={};dirty=false;message="Retuning RTL-SDR";}
    virtual void update(const std::string& frequency,const std::string& sampleRate,const std::string& gain) {
        if(child<0 && Time::now()>=retry) {
            std::string hz=std::to_string(static_cast<uint32_t>(std::stod(frequency)*1e6));
            std::string rate=std::to_string(static_cast<uint32_t>(std::stod(sampleRate)*1e6));
            int descriptors[2];
            if(pipe(descriptors)!=0) {failed("Cannot open IQ pipe");return;}
            child=fork();
            if(child==0) {
                close(descriptors[0]);dup2(descriptors[1],STDOUT_FILENO);close(descriptors[1]);
                int log=open(logPath.c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600);
                if(log>=0) {dup2(log,STDERR_FILENO);close(log);}
                else {int nullfd=open("/dev/null",O_WRONLY);if(nullfd>=0){dup2(nullfd,STDERR_FILENO);close(nullfd);}}
                int nullfd=open("/dev/null",O_RDONLY);if(nullfd>=0){dup2(nullfd,STDIN_FILENO);close(nullfd);}
                execlp(command.c_str(),command.c_str(),"-d",device.c_str(),"-f",hz.c_str(),"-s",rate.c_str(),"-g",gain.c_str(),"-b","16384","-",nullptr);
                _exit(127);
            }
            close(descriptors[1]);
            if(child<0) {close(descriptors[0]);failed("Cannot start rtl_sdr");return;}
            pipefd=descriptors[0];fcntl(pipefd,F_SETFL,fcntl(pipefd,F_GETFL)|O_NONBLOCK);
            retry=Time::now()+std::chrono::seconds(3);message="Opening RTL-SDR / waiting for IQ";
        }
        if(pipefd<0) return;
        std::array<unsigned char,65536> chunk{};
        // Bound each drain so input and rendering cannot starve under load.
        for(int i=0;i<16;++i) {
            ssize_t n=read(pipefd,chunk.data(),chunk.size());
            if(n>0) {
                spectrum.append(chunk.data(),static_cast<size_t>(n));
                lastSample=Time::now();dirty=true;message="Live RTL-SDR IQ";
            } else if(n==0) {
                std::ifstream log(logPath);std::string line,last;
                while(std::getline(log,line)) if(!line.empty()) last=line;
                for(char& c:last) if(c<32 || c>126) c=' ';
                failed(last.empty()?"RTL-SDR stopped; check USB / device access":last.substr(0,100));return;
            } else if(errno==EAGAIN || errno==EINTR) break;
            else {failed("RTL-SDR IQ read failed");return;}
        }
        if(child>0 && !fresh() && Time::now()>=retry && spectrum.bytes==0)
            failed("No IQ received; retrying RTL-SDR");
        else if(child>0 && spectrum.bytes>0 && Time::now()-lastSample>std::chrono::seconds(3))
            failed("RTL-SDR stream stalled; reconnect USB");
    }
    virtual void process() {if(dirty) {spectrum.transform();dirty=false;}}
};
