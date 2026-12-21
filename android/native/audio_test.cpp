// SPDX-License-Identifier: GPL-3.0-or-later
#include "../shared-beta/native/audio_test.hpp"
#include <aaudio/AAudio.h>
#include <cmath>
#include <algorithm>
static std::atomic<bool> offline{false};
extern "C" int bsdr_audio_offline(){return offline?1:0;}
AudioTest::~AudioTest(){cancel=true;if(worker.joinable())worker.join();}
void AudioTest::observeAccess(){}
std::string AudioTest::takePermissionOffer(){return {};}
bool AudioTest::changeAccess(const std::string&,const std::string&){return false;}
std::string AudioTest::takeResult(){std::lock_guard lock(mutex);auto out=completed;completed.clear();return out;}
bool AudioTest::start(int volume,bool muted){
 if(busy)return false;if(worker.joinable())worker.join();cancel=false;busy=true;
 worker=std::thread([this,volume,muted]{
  std::string result;
  if(muted || volume<=0)result="Audio Test muted / enable playback first";
  else {
   AAudioStreamBuilder* b=nullptr;AAudioStream* stream=nullptr;
   aaudio_result_t rc=AAudio_createStreamBuilder(&b);
   if(rc==AAUDIO_OK){AAudioStreamBuilder_setDirection(b,AAUDIO_DIRECTION_OUTPUT);AAudioStreamBuilder_setFormat(b,AAUDIO_FORMAT_PCM_I16);AAudioStreamBuilder_setChannelCount(b,1);AAudioStreamBuilder_setSampleRate(b,48000);AAudioStreamBuilder_setUsage(b,AAUDIO_USAGE_MEDIA);rc=AAudioStreamBuilder_openStream(b,&stream);AAudioStreamBuilder_delete(b);}
   if(rc==AAUDIO_OK)rc=AAudioStream_requestStart(stream);
   for(int block=0;rc==AAUDIO_OK && block<100 && !cancel;++block){int16_t samples[480];for(int i=0;i<480;++i){int n=block*480+i;double edge=std::min({1.0,n/2400.0,(48000-n)/2400.0});samples[i]=std::sin(n*2*3.141592653589793*660/48000)*12000*volume/100.0*edge;}int offset=0;while(offset<480 && !cancel){int written=AAudioStream_write(stream,samples+offset,480-offset,100000000);if(written<0){rc=written;break;}if(written==0){rc=AAUDIO_ERROR_TIMEOUT;break;}offset+=written;}}
   if(stream){AAudioStream_requestStop(stream);AAudioStream_close(stream);}offline=rc<0;
   result=rc<0?std::string("Audio Test failed: ")+AAudio_convertResultToText(rc):cancel?"Audio Test cancelled":"Audio Test complete / Android AAudio";
  }
  {std::lock_guard lock(mutex);completed=result;}busy=false;
 });return true;
}
