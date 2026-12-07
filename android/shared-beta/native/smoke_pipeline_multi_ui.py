#!/usr/bin/env python3
"""Validate combined UI + IQ ring using the generated real control-channel replay."""
import fcntl,json,os,pathlib,pty,re,select,struct,subprocess,tempfile,time
from test_isolation import hide_rtl
base=pathlib.Path.home()/'.cache/bsdr/build/variants/pipeline'
fixture=base/'multi-comparison/buffers-0/wideband.cu8'
with tempfile.TemporaryDirectory(prefix='bsdr-pipeline-multi-ui-') as directory:
    p=pathlib.Path(directory);cfg=p/'bsdr';cfg.mkdir();stats=p/'stats';stats.mkdir()
    (cfg/'settings.tsv').write_text('Frequency\t851.375\nVolume\t10\nMute\tOff\n')
    (cfg/'aliases.tsv').write_text('10384\tFixture voice\n')
    (cfg/'aliases.tsv.listening.tsv').write_text('0\t0\n10384\t0\n')
    env=dict(os.environ,XDG_CONFIG_HOME=directory,XDG_STATE_HOME=directory,PULSE_SERVER='unix:'+directory+'/no-host-speaker',BSDR_PIPELINE_STATS_DIR=str(stats))
    hide_rtl(env,directory);master,slave=pty.openpty();fcntl.ioctl(slave,0x5414,struct.pack('HHHH',24,100,0,0))
    proc=subprocess.Popen([str(base/'bsdr-combined-split'),'--multi-iq',str(fixture),'--fps','60'],stdin=slave,stdout=slave,stderr=slave,env=env)
    captured=bytearray()
    def read(seconds):
        end=time.monotonic()+seconds
        while time.monotonic()<end:
            if select.select([master],[],[],max(0,end-time.monotonic()))[0]:captured.extend(os.read(master,65536))
    try:
        read(.5);os.write(master,b'\x1b[C');read(.3);os.write(master,b' ');read(2)
        children=pathlib.Path(f'/proc/{proc.pid}/task/{proc.pid}/children').read_text().split();assert len(children)==1,children
        for pid in [proc.pid,*map(int,children)]:
            for thread in pathlib.Path(f'/proc/{pid}/task').iterdir():
                tid=int(thread.name);mask=next(l.split(':',1)[1].strip() for l in (thread/'status').read_text().splitlines() if l.startswith('Cpus_allowed_list:'))
                assert mask==('0-3' if tid==proc.pid else '4-7') and os.sched_getscheduler(tid)==0,(tid,mask)
        read(6);os.write(master,b'q')
        for _ in range(100):
            if proc.poll() is not None:break
            read(.1)
        proc.wait(timeout=3);assert proc.returncode==0
        log=(cfg/'decoder.log').read_text(errors='replace');(base/'multi-ui-smoke.log').write_text(log)
        assert 'Group Voice Channel Grant' in log
        data=json.loads((stats/(str(proc.pid)+'.json')).read_text())
        assert data['renders']>70 and data['skips']>0 and data['iq_peak_bytes']>0 and data['iq_capacity_growths']==0,data
        (base/'multi-ui-smoke.json').write_text(json.dumps(data,indent=2)+'\n')
        print('PASS native multi UI, real control decode, live FFT-driven adaptive refresh, preallocated IQ ring, correct core masks; no hardware/audio',data)
    finally:
        if proc.poll() is None:proc.kill();proc.wait()
        os.close(master);os.close(slave)
