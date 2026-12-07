#!/usr/bin/env python3
"""Compare a two-second, four-process decode window in the existing multi test.

The full integration test must pass. Fixture generation and start/stop phases
are excluded from the CPU window. No UI is rendered by this test executable.
"""
import json,os,pathlib,re,subprocess,time,argparse
base=pathlib.Path.home()/'.cache/bsdr/build/variants/placement'
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--build',action='append',help='LABEL=/absolute/test-launcher')
p.add_argument('--expected-placement',choices=['auto','split'])
p.add_argument('--output',type=pathlib.Path)
p.add_argument('--repeats',type=int,default=3)
a=p.parse_args()
builds=[x.split('=',1) for x in a.build] if a.build else [(m,str(base/('bsdr_multi_test-'+m))) for m in ['auto','split']]
fixtures=pathlib.Path.home()/'.cache/bsdr/sources/dsd-neo/tests/fixtures/iq'
out=a.output or base/'multi-comparison';out.mkdir(parents=True,exist_ok=True)
hz=os.sysconf('SC_CLK_TCK')
def cpu(pid):
    fields=pathlib.Path(f'/proc/{pid}/stat').read_text().rsplit(')',1)[1].split()
    return (int(fields[11])+int(fields[12]))/hz
def family(pid):
    children=pathlib.Path(f'/proc/{pid}/task/{pid}/children').read_text().split()
    return [pid,*map(int,children)]
def snapshot(pid,mode):
    ids=family(pid);rows=[]
    for process in ids:
        for thread in pathlib.Path(f'/proc/{process}/task').iterdir():
            try:
                tid=int(thread.name)
                mask=next(l.split(':',1)[1].strip() for l in (thread/'status').read_text().splitlines() if l.startswith('Cpus_allowed_list:'))
                expected='0-7' if mode=='auto' else '0-3' if tid==pid else '4-7'
                policy=os.sched_getscheduler(tid)
                assert mask==expected and policy==os.SCHED_OTHER,(process,tid,mask,expected,policy)
                rows.append(dict(pid=process,tid=tid,mask=mask,policy=policy))
            except (FileNotFoundError,ProcessLookupError):pass
    return ids,rows
def temps():
    return {p.parent.name:int(p.read_text()) for p in pathlib.Path('/sys/class/thermal').glob('thermal_zone*/temp')}
rows=[]
for repeat in range(a.repeats):
    for mode,binary in (builds if repeat%2==0 else list(reversed(builds))):
        name=f'{mode}-{repeat}';logpath=out/(name+'.log')
        with logpath.open('w') as log:
            statdir=out/(name+'-stats');statdir.mkdir(exist_ok=True)
            for stale in statdir.glob('*.json'):stale.unlink()
            env=dict(os.environ,PULSE_SERVER='unix:/tmp/bsdr-placement-no-speaker',BSDR_PIPELINE_STATS_DIR=str(statdir))
            proc=subprocess.Popen([binary,str(fixtures),str(out/name)],stdout=log,stderr=subprocess.STDOUT,env=env)
            try:
                deadline=time.monotonic()+30
                while len(family(proc.pid))!=4:
                    assert proc.poll() is None,logpath.read_text()[-2000:]
                    assert time.monotonic()<deadline,'four decoder processes did not start'
                    time.sleep(.02)
                time.sleep(.5)
                ids,start_threads=snapshot(proc.pid,a.expected_placement or mode);assert len(ids)==4
                initial=sum(cpu(pid) for pid in ids);temp_start=temps();start=time.monotonic()
                time.sleep(2)
                used=sum(cpu(pid) for pid in ids)-initial;elapsed=time.monotonic()-start
                end_ids,end_threads=snapshot(proc.pid,a.expected_placement or mode);assert set(end_ids)==set(ids)
                temp_end=temps()
                proc.wait(timeout=90)
                text=logpath.read_text(errors='replace')
                assert proc.returncode==0 and 'PASS parallel IQ decode' in text,(name,proc.returncode,text[-2000:])
                row=dict(mode=mode,repeat=repeat,wall_seconds=elapsed,cpu_seconds=used,
                         cpu_percent=100*used/elapsed,threads_start=start_threads,threads_end=end_threads,
                         temperature_start=temp_start,temperature_end=temp_end,
                         control=re.findall(r'control good=(\d+) grants=(\d+)',text),
                         pcm=re.findall(r'PCM L=(\d+) R=(\d+) unequal=(\d+)',text))
                row['pipeline_stats']={path.name:json.loads(path.read_text()) for path in statdir.glob('*.json')}
                row['parent_pid']=proc.pid
                rows.append(row);(out/'results.json').write_text(json.dumps(rows,indent=2)+'\n')
                print(json.dumps({k:v for k,v in row.items() if k in ['mode','repeat','cpu_percent','control','pcm']}),flush=True)
            finally:
                if proc.poll() is None:proc.kill();proc.wait()
