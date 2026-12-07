#!/usr/bin/env python3
"""Exercise the real F10 worker/commands with fake routing and a PCM stub only."""
import os,pathlib,subprocess,tempfile
source=pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix='bsdr-repair-') as tmp:
    root=pathlib.Path(tmp)
    (root/'harness.cpp').write_text(r'''
#include "audio_test.hpp"
#include <pulse/simple.h>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
extern "C" void bsdr_audio_transport_cancel(const std::atomic<bool>*) {}
extern "C" pa_simple* pa_simple_new(const char*,const char*,pa_stream_direction_t,const char*,const char*,const pa_sample_spec*,const pa_channel_map*,const pa_buffer_attr*,int* e) {
 if(std::getenv("FAIL_PCM")){*e=6;return nullptr;}return reinterpret_cast<pa_simple*>(1);
}
extern "C" int pa_simple_write(pa_simple*,const void*,size_t,int*) {return 0;}
extern "C" int pa_simple_drain(pa_simple*,int*) {return 0;}
extern "C" void pa_simple_free(pa_simple*) {}
extern "C" const char* pa_strerror(int) {return "connection failed";}
int main(int argc,char**) {
 auto start=std::chrono::steady_clock::now();
 { AudioTest test;assert(test.start(65,false));assert(!test.start(65,false));
 if(argc>1){std::this_thread::sleep_for(std::chrono::milliseconds(150));}
 else {while(test.active())std::this_thread::sleep_for(std::chrono::milliseconds(10));std::cout<<test.takeResult()<<"\n";}}
 assert(std::chrono::steady_clock::now()-start<std::chrono::seconds(5));
}
''')
    subprocess.run(['c++','-std=c++20','-pthread','-I'+str(source),'-I'+os.environ.get('PULSEAUDIO_INCLUDE_DIR',str(pathlib.Path.home()/'.local/share/bsdr/native-deps/usr/include')),str(root/'harness.cpp'),str(source/'audio_test.cpp'),'-o',str(root/'test')],check=True)
    script='''#!/usr/bin/python3
import os,sys,pathlib,time
root=pathlib.Path(os.environ['FAKE_ROOT'])
with (root/'commands').open('a') as f:f.write(' '.join(sys.argv)+'\\n')
args=sys.argv[1:]
if os.environ.get('STALL'):time.sleep(20)
if pathlib.Path(sys.argv[0]).name=='wpctl':
 if args[0]=='inspect':print('node.name = '+('auto_null' if (root/'dummy').exists() else 'alsa_output.platform-sound.pro-output-2'))
 else:print('Volume: 0.50'+(' [MUTED]' if os.environ.get('MUTED') else ''))
elif args[1]=='is-failed':sys.exit(1)
elif args[1]=='show':print('loaded')
elif args[1]=='restart':
 if os.environ.get('FAIL_REPAIR'):sys.exit(1)
 (root/'dummy').unlink(missing_ok=True)
'''
    for name in ['systemctl','wpctl']:
        (root/name).write_text(script);(root/name).chmod(0o755)
    env=dict(os.environ,PATH=tmp+':'+os.environ['PATH'],FAKE_ROOT=tmp)
    env.pop('PULSE_SERVER',None)
    def run(**extra):return subprocess.check_output([str(root/'test')],env=dict(env,**extra),text=True,timeout=6)
    assert 'tones sent' in run()
    (root/'dummy').touch();assert 'routing repaired; tones sent' in run()
    assert 'system output is muted' in run(MUTED='1')
    (root/'dummy').touch();assert 'repair failed' in run(FAIL_REPAIR='1')
    (root/'dummy').unlink();assert 'connection failed' in run(FAIL_PCM='1')
    before=(root/'commands').read_text();assert 'tones sent' in run(PULSE_SERVER='unix:/isolated')
    assert before==(root/'commands').read_text()
    subprocess.run([str(root/'test'),'cancel'],env=dict(env,STALL='1'),check=True,timeout=5)
    print('PASS real AudioTest worker: tones, repair, mute, repair/playback failure, custom isolation, duplicate activation, cancellation of stalled command; no host audio touched')
