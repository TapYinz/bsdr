// SPDX-License-Identifier: GPL-3.0-or-later
#include <jni.h>
#include <pty.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <thread>
#include <mutex>
#include <atomic>
#include <algorithm>
#include <string>
#include <vector>
#include <cstdlib>
#include <cerrno>
#include <iostream>
#include <dsd-neo/io/rtl_device.h>
int bsdr_terminal_main(int,char**);
static std::thread terminal;
static std::atomic<int> master{-1};
static std::atomic<int> canvasCols{120},canvasRows{24};
static int device=-1;
static std::mutex lifecycle;
static std::atomic<bool> active{false};
int bsdr_android_fd(){return device;}
void bsdr_android_prepare_usb(){rtl_device_set_preopened_fd(device);}
static std::string string(JNIEnv* e,jstring s){const char* p=e->GetStringUTFChars(s,nullptr);std::string out=p;e->ReleaseStringUTFChars(s,p);return out;}
extern "C" JNIEXPORT void JNICALL Java_org_tapyinz_bsdr_Native_start(JNIEnv* e,jclass,jstring home,jint fd,jint mode,jint hz){
 std::lock_guard lock(lifecycle);if(terminal.joinable())return;
 if(fd>=0 && !rtl_device_preopened_fd_supported()){e->ThrowNew(e->FindClass("java/lang/IllegalStateException"),"USB descriptor backend unavailable");return;}
 auto path=string(e,home);setenv("HOME",path.c_str(),1);setenv("BSDR_ADAPTIVE_UI","1",1);setenv("BSDR_PREALLOC_BUFFERS","1",1);setenv("XDG_CONFIG_HOME",(path+"/config").c_str(),1);setenv("XDG_STATE_HOME",(path+"/state").c_str(),1);setenv("XDG_DATA_HOME",(path+"/share").c_str(),1);
 int slave=-1;winsize size{};size.ws_col=canvasCols.load();size.ws_row=canvasRows.load();
 int opened=-1;if(openpty(&opened,&slave,nullptr,nullptr,&size)<0)return;master=opened;
 if(fd>=0){device=dup(fd);rtl_device_set_preopened_fd(device);}else rtl_device_set_preopened_fd(-1);
 dup2(slave,STDIN_FILENO);dup2(slave,STDOUT_FILENO);dup2(slave,STDERR_FILENO);close(slave);std::cout.clear();active=true;
 bool replay=fd==-2;terminal=std::thread([fd,replay,mode,hz]{std::vector<std::string> args{"bsdr","--decode","--fps","60"};
 if(fd==-1)args.push_back("--offline");
 if(!replay && mode>=1 && mode<=3 && hz>=24000000 && hz<=1766000000){
    args.insert(args.end(),{"--single",std::to_string(mode),std::to_string(hz)});
 }
 if(replay){args.push_back("--aliases");args.push_back(std::string(getenv("HOME"))+"/config/bsdr/aliases.tsv");args.push_back("--conventional");args.push_back("--profile");args.push_back(std::string(getenv("HOME"))+"/fixtures/fixture.ini");args.push_back("--replay");args.push_back(std::string(getenv("HOME"))+"/fixtures/p25p1_cqpsk_vc.iq.json");args.push_back("--loop");}std::vector<char*> argv;for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);bsdr_terminal_main(args.size(),argv.data());active=false;});
}
extern "C" JNIEXPORT jbyteArray JNICALL Java_org_tapyinz_bsdr_Native_read(JNIEnv* e,jclass){
 char buffer[16384];int fd=master;if(fd<0)return nullptr;
 ssize_t n=-1;while(active){pollfd ready{fd,POLLIN,0};int rc=poll(&ready,1,100);if(rc>0){n=read(fd,buffer,sizeof buffer);break;}if(rc<0&&errno!=EINTR)break;}if(n<=0)return nullptr;
 auto out=e->NewByteArray(n);e->SetByteArrayRegion(out,0,n,reinterpret_cast<jbyte*>(buffer));return out;
}
extern "C" JNIEXPORT void JNICALL Java_org_tapyinz_bsdr_Native_write(JNIEnv* e,jclass,jbyteArray value){
 if(master<0 || !active)return;jsize n=e->GetArrayLength(value);std::vector<char> data(n);e->GetByteArrayRegion(value,0,n,reinterpret_cast<jbyte*>(data.data()));size_t offset=0;while(offset<data.size()){ssize_t wrote=write(master,data.data()+offset,data.size()-offset);if(wrote<=0)break;offset+=wrote;}
}
extern "C" JNIEXPORT void JNICALL Java_org_tapyinz_bsdr_Native_resize(JNIEnv*,jclass,jint cols,jint rows){canvasCols=std::clamp(static_cast<int>(cols),1,1000);canvasRows=std::clamp(static_cast<int>(rows),1,1000);if(master<0)return;winsize size{};size.ws_col=canvasCols.load();size.ws_row=canvasRows.load();ioctl(master,TIOCSWINSZ,&size);}
extern "C" JNIEXPORT void JNICALL Java_org_tapyinz_bsdr_Native_stop(JNIEnv*,jclass){
 std::lock_guard lock(lifecycle);if(terminal.joinable()){if(active && master>=0){const char quit[]="\033\033q";write(master,quit,sizeof quit-1);}terminal.join();}
 rtl_device_set_preopened_fd(-1);if(device>=0){close(device);device=-1;}if(master>=0){close(master);master=-1;}
}

extern "C" JNIEXPORT jint JNICALL Java_org_tapyinz_bsdr_Native_selfTest(JNIEnv*,jclass){
 char name[]="bsdr",option[]="--self-test";char* argv[]={name,option,nullptr};return bsdr_terminal_main(2,argv);
}
