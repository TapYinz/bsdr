#!/usr/bin/env python3
"""Exercise the actual patched capture planner with stubbed USB calls, no RF."""
import pathlib,tempfile,shutil,subprocess,re,argparse
parser=argparse.ArgumentParser();parser.add_argument('--source',type=pathlib.Path,required=True);args=parser.parse_args()
root=pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix='bsdr-capture-plan-') as work:
 base=pathlib.Path(work);source=base/'source/src/io/radio/rtl_sdr_fm.cpp';source.parent.mkdir(parents=True);shutil.copy2(args.source/'src/io/radio/rtl_sdr_fm.cpp',source)
 subprocess.run(['python3',str(root/'patch_decoder.py'),'--source',str(base/'source')],check=True)
 text=source.read_text()
 def function(name):
  match=re.search(r'\b'+name+r'\([^)]*\)\s*\{',text);assert match,name
  start=match.start();end=match.end();depth=1
  while depth:
   if text[end]=='{':depth+=1
   elif text[end]=='}':depth-=1
   end+=1
  return 'static int '+text[start:end]+'\n'
 names=['rtl_floor_log2_nonzero','rtl_choose_passes_near_good_rate','rtl_downsample_passes_for_rate_in','rtl_choose_passes_for_actual_rate','demod_output_rate_for_capture_rate','optimal_settings']
 pre='''#include <algorithm>
#include <cassert>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <initializer_list>
#define UNUSED(x) (void)(x)
#define LOG_ERROR(...) ((void)0)
constexpr int kMaxDownsamplePasses=10,kCaptureFrequencyOutOfRange=-5;
constexpr long long kMinCaptureRateHz=225000,kMaxCaptureRateHz=3200000;
constexpr float kMonitorDiscriminatorOutputScale=0.318309886f;
struct demod_state {int bsdr_input_hz=0,rate_in=48000,downsample_passes=0,capture_rate_device_forced=0,rate_out=0,post_downsample=1;float output_scale=0;} demod;
void* rtl_device_handle=nullptr;uint32_t hardwareRate=0,storedRate=0,storedFreq=0;
int rtl_device_nearest_supported_rate(void*,uint32_t request,uint32_t* actual){*actual=hardwareRate?hardwareRate:request;return 0;}
int capture_frequency_for_rate(uint32_t center,uint32_t rate,uint32_t* freq){*freq=center+rate/4;return 0;}
void log_capture_frequency_out_of_range(uint32_t,uint32_t){}
void store_dongle_frequency(uint32_t freq){storedFreq=freq;}
void store_dongle_rate(uint32_t rate){storedRate=rate;}
'''
 main='''int main(){
 unsetenv("BSDR_RTL_CAPTURE_RATE_HZ");assert(optimal_settings(851375000,0)==0);assert(storedRate==1536000&&demod.capture_rate_device_forced==0);
 int cases=0;
 for(int dsp:{24000,48000,60000,72000})for(unsigned rate:{1024000U,1536000U,2048000U,2400000U,2560000U,2880000U,3200000U}){
  char value[32];snprintf(value,sizeof value,"%u",rate);setenv("BSDR_RTL_CAPTURE_RATE_HZ",value,1);demod.rate_in=dsp;
  assert(optimal_settings(851375000,0)==0);assert(storedRate==rate&&storedFreq==851375000+rate/4);
  assert(demod.capture_rate_device_forced==1&&demod.rate_in==dsp&&demod.rate_out>=dsp&&demod.rate_out<dsp*2);++cases;
 }
 demod.rate_in=48000;hardwareRate=2048001;setenv("BSDR_RTL_CAPTURE_RATE_HZ","2048000",1);assert(optimal_settings(851375000,0)==0);assert(storedRate==2048001&&demod.capture_rate_device_forced==1);
 hardwareRate=0;setenv("BSDR_RTL_CAPTURE_RATE_HZ","1234567",1);assert(optimal_settings(851375000,0)==-1);
 setenv("BSDR_RTL_CAPTURE_RATE_HZ","2048000oops",1);assert(optimal_settings(851375000,0)==-1);
 unsetenv("BSDR_RTL_CAPTURE_RATE_HZ");assert(optimal_settings(851375000,0)==0&&storedRate==1536000&&demod.capture_rate_device_forced==0);
 printf("PASS actual capture planner: Auto, %d manual/protocol plans, device rate coercion, invalid input, restore Auto\\n",cases);
}'''
 cpp=base/'test.cpp';cpp.write_text(pre+''.join(map(function,names))+main)
 subprocess.run(['g++','-std=c++17','-D__ANDROID__','-O0',str(cpp),'-o',str(base/'test')],check=True)
 subprocess.run([str(base/'test')],check=True)
