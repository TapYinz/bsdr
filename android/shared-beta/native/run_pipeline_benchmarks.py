#!/usr/bin/env python3
"""Run offline pipeline comparisons serially, without builds or host audio."""
import argparse,pathlib,subprocess
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--placement',choices=['auto','split'],default='split');p.add_argument('--seconds',type=int,default=8);p.add_argument('--repeats',type=int,default=3);a=p.parse_args()
root=pathlib.Path(__file__).resolve().parents[2];v=pathlib.Path.home()/'.cache/bsdr/build/variants';base=v/'pipeline'
commands=[]
cmd=['python3',str(root/'beta/native/benchmark_placement_multi.py')]
for label,path in [('reference',v/'placement'/('bsdr_multi_test-'+a.placement)),('baseline',base/('bsdr_multi_test-baseline-'+a.placement)),('buffers',base/('bsdr_multi_test-buffers-'+a.placement))]:cmd+=['--build',label+'='+str(path)]
cmd+=['--expected-placement',a.placement,'--repeats',str(a.repeats),'--output',str(base/'multi-comparison')];commands.append(('multi-comparison.log',cmd))
cmd=['python3',str(root/'beta/native/benchmark_builds.py')]
for label,path in [('reference',v/'placement'/('bsdr-'+a.placement)),('baseline',base/('bsdr-baseline-'+a.placement)),('combined',base/('bsdr-combined-'+a.placement))]:cmd+=['--build',label+'='+str(path)]
cmd+=['--expected-placement',a.placement,'--placement-check','--fps','60','--now-playing','--navigation-case','--idle-case','--spectrum-case','--skip-phase2','--seconds',str(a.seconds),'--repeats',str(a.repeats),'--output',str(base/'ui-comparison')];commands.append(('ui-comparison.log',cmd))
for name,cmd in commands:
    with (base/name).open('w') as out:
        print('RUN',cmd,file=out,flush=True);subprocess.run(cmd,stdout=out,stderr=subprocess.STDOUT,check=True)
    print('Completed',name,flush=True)
