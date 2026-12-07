#!/usr/bin/env python3
"""Train fresh pipeline profiles with isolated IQ/UI/audio-capture workloads."""
import os,pathlib,subprocess
root=pathlib.Path(__file__).resolve().parents[2];base=pathlib.Path.home()/'.cache/bsdr/build/variants/pipeline';fixtures=pathlib.Path.home()/'.cache/bsdr/sources/dsd-neo/tests/fixtures/iq'
commands=[['cmake','--build',str(base/'native'),'--target','bsdr','-j2'],['python3',str(root/'beta/test_workflow.py'),str(base/'bsdr-combined-split')],['python3',str(root/'beta/test_system_edit.py'),str(base/'bsdr-combined-split')],['python3',str(root/'beta/native/test_audio_access_ui.py'),str(base/'native/bin/bsdr')]]
for output,extra in [('training-ui',['--navigation-case','--idle-case','--now-playing']),('training-spectrum',['--spectrum-only'])]:
    cmd=['python3',str(root/'beta/native/benchmark_builds.py')]
    for mode in ['baseline','adaptive','buffers','combined']:cmd+=['--build',mode+'='+str(base/('bsdr-'+mode+'-split'))]
    cmd+=['--placement-check','--expected-placement','split','--fps','60','--seconds','2','--repeats','1','--output',str(base/output),*extra]
    commands.append(cmd)
for mode in ['baseline','buffers']:commands.append([str(base/('bsdr_multi_test-'+mode+'-split')),str(fixtures),str(base/('training-multi-'+mode))])
with (base/'training-integrated.log').open('w') as log:
    for cmd in commands:
        print('RUN',cmd,file=log,flush=True);subprocess.run(cmd,stdout=log,stderr=subprocess.STDOUT,env=dict(os.environ,PULSE_SERVER='unix:/tmp/bsdr-training-no-host-audio',LD_LIBRARY_PATH=str(pathlib.Path.home()/'.local/share/bsdr/optimized/current/lib')+':'+str(pathlib.Path.home()/'.local/share/bsdr/lib')),check=True,timeout=300)
print('Trained baseline/adaptive/buffers/combined profiles without receiver hardware or host audio.')
