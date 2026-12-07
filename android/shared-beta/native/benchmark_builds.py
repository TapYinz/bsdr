#!/usr/bin/env python3
"""Alternate real IQ replays; measure process CPU time at fixed terminal FPS.

No USB capture, host audio, user settings or governor changes. Optional placement
wrappers control affinity; the harness verifies their masks without changing them.
CPU percent is relative to one core (100%); this is a paced replay, not max throughput.
"""
import argparse, fcntl, hashlib, json, os, pathlib, pty, select, struct
import subprocess, tempfile, time, statistics, re
from test_isolation import hide_rtl

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--build', action='append', required=True, help='LABEL=/absolute/launcher')
p.add_argument('--seconds',type=float,default=12)
p.add_argument('--repeats',type=int,default=3)
p.add_argument('--output',type=pathlib.Path,required=True)
p.add_argument('--fps',type=int,default=30)
p.add_argument('--placement-check',action='store_true',help='Verify auto/split masks and SCHED_OTHER')
p.add_argument('--expected-placement',choices=['auto','split'],help='Expected mask when build labels identify feature variants')
p.add_argument('--navigation-case',action='store_true',help='Add a control-channel replay with balanced arrow navigation')
p.add_argument('--navigation-only',action='store_true',help='Run only the control-channel navigation case')
p.add_argument('--idle-case',action='store_true',help='Add a manually stopped native receiver case')
p.add_argument('--now-playing',action='store_true',help='Enter Now Playing before starting or measuring')
p.add_argument('--spectrum-only',action='store_true',help='Synthetic 15 Hz FFT input without hardware')
p.add_argument('--spectrum-case',action='store_true',help='Add synthetic 15 Hz FFT input')
p.add_argument('--skip-phase2',action='store_true')
a=p.parse_args()
fixtures=pathlib.Path.home()/'.cache/bsdr/sources/dsd-neo/tests/fixtures/iq'
a.output.mkdir(parents=True,exist_ok=True)
builds=[x.split('=',1) for x in a.build]
rows=[]
def cpu(pid):
    fields=pathlib.Path(f'/proc/{pid}/stat').read_text().rsplit(')',1)[1].split()
    return (int(fields[11])+int(fields[12]))/os.sysconf('SC_CLK_TCK')
def temps():
    return {p.parent.name:int(p.read_text()) for p in pathlib.Path('/sys/class/thermal').glob('thermal_zone*/temp') if p.exists()}
def frequencies():
    return {p.parent.name:int(p.read_text()) for p in pathlib.Path('/sys/devices/system/cpu/cpufreq').glob('policy*/scaling_cur_freq')}
def memory(pid):
    values={}
    for line in pathlib.Path(f'/proc/{pid}/status').read_text().splitlines():
        if line.startswith(('VmRSS:', 'VmHWM:')):
            key,value,*_=line.split();values[key.rstrip(':')]=int(value)
    return values
def threads(pid):
    result=[]
    for path in pathlib.Path(f'/proc/{pid}/task').iterdir():
        try:
            status=path.joinpath('status').read_text().splitlines()
            mask=next(x.split(':',1)[1].strip() for x in status if x.startswith('Cpus_allowed_list:'))
            result.append(dict(tid=int(path.name),mask=mask,policy=os.sched_getscheduler(int(path.name)),cpu_seconds=cpu_thread(path)))
        except (FileNotFoundError,ProcessLookupError):pass
    return result
def cpu_thread(path):
    fields=path.joinpath('stat').read_text().rsplit(')',1)[1].split()
    return (int(fields[11])+int(fields[12]))/os.sysconf('SC_CLK_TCK')
def check_threads(pid,label,snapshot,idle=False):
    if not a.placement_check:return
    mode=a.expected_placement or label
    assert mode in ['auto','split'] and len(snapshot)>=(1 if idle else 2),(label,snapshot)
    for thread in snapshot:
        expected='0-7' if mode=='auto' else '0-3' if thread['tid']==pid else '4-7'
        assert thread['mask']==expected,(label,thread,expected)
        assert thread['policy']==os.SCHED_OTHER,(label,thread,'unexpected scheduling class')
cases=[('p25p1_cqpsk_vc','Group Voice Channel User',[],False),
       ('p25p1_cqpsk_cc_simulcast','Group Voice Channel Grant',[],False),
       ('p25p2_cc','P25p2 SACCH',['--p25-phase','2'],False)]
if a.navigation_case:cases.append(('p25p1_cqpsk_cc_simulcast','Group Voice Channel Grant',[],True))
if a.navigation_only:cases=[('p25p1_cqpsk_cc_simulcast','Group Voice Channel Grant',[],True)]
if a.idle_case:cases.append(('idle','',[],False))
if a.skip_phase2:cases=[c for c in cases if c[0]!='p25p2_cc']
if a.spectrum_case:cases.append(('spectrum15','Auto ',[],False))
if a.spectrum_only:cases=[('spectrum15','Auto ',[],False)]
for repeat in range(a.repeats):
    for fixture,marker,extra,navigate in cases:
        for label,binary in (builds if repeat%2==0 else list(reversed(builds))):
            with tempfile.TemporaryDirectory(prefix='bsdr-benchmark-') as tmp:
                env=dict(os.environ,XDG_CONFIG_HOME=tmp,XDG_STATE_HOME=tmp,
                         PULSE_SERVER='unix:'+tmp+'/no-host-speaker',TERM='xterm-256color')
                hide_rtl(env,tmp)
                cfg=pathlib.Path(tmp)/'bsdr';cfg.mkdir()
                statdir=pathlib.Path(tmp)/'pipeline-stats';statdir.mkdir();env['BSDR_PIPELINE_STATS_DIR']=str(statdir)
                if fixture=='spectrum15':
                    source=pathlib.Path(tmp)/'iq-source'
                    source.write_text('''#!/usr/bin/env python3
import os,math,time,signal
signal.signal(signal.SIGTERM,lambda *args:exit(0))
chunks=[]
for k in range(16):
 b=bytearray()
 for i in range(256):
  angle=2*math.pi*(10+3*k)*i/256
  b.extend((int(127+50*math.cos(angle)),int(127+50*math.sin(angle))))
 chunks.append(bytes(b)*64)
next=time.monotonic();i=0
while True:
 os.write(1,chunks[i%16]);i+=1;next+=1/15;time.sleep(max(0,next-time.monotonic()))
''');source.chmod(0o755)
                    env['BSDR_RTL_SDR']=str(source);env['BSDR_RTL_LOG']=tmp+'/rtl.log'
                (cfg/'aliases.tsv').write_text('10384\tBenchmark voice\n')
                (cfg/'aliases.tsv.listening.tsv').write_text('10384\t1\n')
                master,slave=pty.openpty()
                fcntl.ioctl(slave,0x5414,struct.pack('HHHH',24,100,0,0))
                args=([binary,'--rtl'] if fixture=='spectrum15' else [binary,'--decode','--device','999'] if fixture=='idle' else [binary,'--replay',str(fixtures/(fixture+'.iq.json')),'--loop'])+['--fps',str(a.fps),*extra]
                proc=subprocess.Popen(args,
                                      stdin=slave,stdout=slave,stderr=slave,env=env)
                captured=bytearray()
                measuring=False;frame_times=[];carry=b'';nextkey=0;keys=0
                ack_expected=None;ack_buffer=b'';ack_sent=0.;ack_times=[];missed_acks=0
                def drain(seconds):
                    # Per-run state is at module scope, shared with this closure.
                    global carry,nextkey,keys,ack_expected,ack_buffer,ack_sent,missed_acks
                    end=time.monotonic()+seconds
                    while time.monotonic()<end:
                        now=time.monotonic()
                        if measuring and navigate and now>=nextkey:
                            if ack_expected is not None:missed_acks+=1
                            ack_expected=(b'2 Aliases' if a.now_playing else b'2 Now Playing') if keys%2==0 else (b'2 Now Playing' if a.now_playing else b'2 Profile Setup');ack_buffer=b'';ack_sent=now
                            os.write(master,b'\x1b[C' if keys%2==0 else b'\x1b[D');keys+=1;nextkey+=.1
                        if select.select([master],[],[],max(0,min(.005,end-time.monotonic())))[0]:
                            try:
                                data=os.read(master,65536);captured.extend(data)
                                token=b'\x1b[?25l';combined=carry+data
                                if measuring:frame_times.extend([time.monotonic()]*combined.count(token))
                                if measuring and ack_expected is not None:
                                    ack_buffer=(ack_buffer+data)[-65536:]
                                    plain=re.sub(rb'\x1b\[[0-?]*[ -/]*[@-~]',b'',ack_buffer)
                                    if ack_expected in plain:ack_times.append((time.monotonic()-ack_sent)*1000);ack_expected=None
                                carry=combined[-(len(token)-1):]
                            except OSError: break
                try:
                    drain(.5)
                    if a.now_playing and fixture!='spectrum15':
                        os.write(master,b'\x1b[C');drain(.3)
                        assert b'2 Now Playing' in re.sub(rb'\x1b\[[0-?]*[ -/]*[@-~]',b'',captured),'Now Playing setup failed'
                    if fixture not in ['idle','spectrum15']:os.write(master,b' ')
                    drain(2)
                    initial_threads=threads(proc.pid);check_threads(proc.pid,label,initial_threads,fixture in ['idle','spectrum15'])
                    start_ui=next(t['cpu_seconds'] for t in initial_threads if t['tid']==proc.pid)
                    starttemp=temps();startfreq=frequencies();startmemory=memory(proc.pid);startcpu=cpu(proc.pid);start=time.monotonic();nextkey=start;measuring=True
                    drain(a.seconds)
                    measuring=False;elapsed=time.monotonic()-start;used=cpu(proc.pid)-startcpu
                    final_threads=threads(proc.pid);check_threads(proc.pid,label,final_threads,fixture in ['idle','spectrum15'])
                    ui_used=next(t['cpu_seconds'] for t in final_threads if t['tid']==proc.pid)-start_ui
                    endtemp=temps();endfreq=frequencies();endmemory=memory(proc.pid)
                    os.write(master,b'q')
                    for _ in range(100):
                        if proc.poll() is not None:break
                        drain(.1)
                    proc.wait(timeout=3)
                    log=(cfg/'decoder.log').read_text(errors='replace') if (cfg/'decoder.log').exists() else ''
                    if fixture=='spectrum15':log=re.sub(rb'\x1b\[[0-?]*[ -/]*[@-~]',b'',captured).decode(errors='replace')
                    pipeline_stats={p.name:json.loads(p.read_text()) for p in statdir.glob('*.json')}
                    case=fixture+('-navigation' if navigate else '')
                    name=f'{label}-{case}-{repeat}'
                    (a.output/(name+'.log')).write_text(log)
                    assert proc.returncode==0, (name,proc.returncode)
                    assert marker in log,(name,'missing decode evidence',marker)
                    if fixture=='idle':assert not log,'Stopped receiver unexpectedly started decoding'
                    if navigate:assert missed_acks==0 and ack_expected is None and len(ack_times)==keys,(name,'missing UI navigation acknowledgments',keys,len(ack_times))
                    gaps=sorted((y-x)*1000 for x,y in zip(frame_times,frame_times[1:]))
                    row=dict(build=label,fixture=case,repeat=repeat,cpu_seconds=used,
                             wall_seconds=elapsed,cpu_percent=100*used/elapsed,decode_markers=log.count(marker),
                             temperature_start=starttemp,temperature_end=endtemp,
                             frequency_start_khz=startfreq,frequency_end_khz=endfreq,
                             memory_start_kib=startmemory,memory_end_kib=endmemory,
                             threads_start=initial_threads,threads_end=final_threads,
                             ui_cpu_percent=100*ui_used/elapsed,worker_cpu_percent=100*(used-ui_used)/elapsed,
                             ui_flushes_per_second=len(frame_times)/elapsed,
                             ui_gap_p95_ms=gaps[int(.95*(len(gaps)-1))] if gaps else None,
                             ui_gap_max_ms=max(gaps) if gaps else None,
                             coalesced_flush_gaps=sum(x==0 for x in gaps),navigation_keys=keys)
                    row['pipeline_stats']=pipeline_stats
                    row['parent_pid']=proc.pid
                    latency=sorted(ack_times)
                    row['navigation_ack_count']=len(latency)
                    row['navigation_ack_p95_ms']=latency[int(.95*(len(latency)-1))] if latency else None
                    row['navigation_ack_max_ms']=max(latency) if latency else None
                    rows.append(row)
                    (a.output/'results.json').write_text(json.dumps(rows,indent=2))
                    print(json.dumps({k:v for k,v in row.items() if not k.startswith('temperature')}),flush=True)
                finally:
                    if proc.poll() is None:proc.kill();proc.wait()
                    os.close(master);os.close(slave)
for label,_ in builds:
    for fixture in sorted({r['fixture'] for r in rows}):
        values=[r['cpu_percent'] for r in rows if r['build']==label and r['fixture']==fixture]
        print(label,fixture,'median CPU %',round(statistics.median(values),2),flush=True)
