#!/usr/bin/env python3
"""Force a fresh scan with a saved control; preserve choices on failure/cancel."""
import fcntl,os,pathlib,pty,re,select,shutil,struct,subprocess,sys,tempfile,termios,time
from native.test_isolation import hide_rtl
binary=os.path.abspath(sys.argv[1]);root=pathlib.Path(__file__).parent
CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
with tempfile.TemporaryDirectory(prefix='bsdr-recalibrate-') as directory:
    tmp=pathlib.Path(directory);cfg=tmp/'bsdr';profiles=cfg/'profiles';profiles.mkdir(parents=True)
    source=profiles/'sno911.ini';source.write_text((root/'config/profiles/sno911.ini').read_text().replace('calibration_seconds = 8','calibration_seconds = 1'))
    key='Sno911\tSouth Simulcast\t853.8500,854.0125,854.2125,854.5625,'
    controls=cfg/'control-channels.tsv';controls.write_text(key+'\t854.5625\n');original=controls.read_bytes()
    notes=cfg/'control-origins.tsv';notes.write_text(key+'\t854.5625\tmanual\n');originalNotes=notes.read_bytes()
    env=dict(os.environ,XDG_CONFIG_HOME=str(tmp),XDG_DATA_HOME=str(tmp/'data'),XDG_STATE_HOME=str(tmp),PULSE_SERVER='unix:'+str(tmp/'no-speaker'))
    hide_rtl(env,tmp)
    master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,100,0,0))
    proc=subprocess.Popen([binary,'--decode','--profile',str(source)],stdin=slave,stdout=slave,stderr=slave,env=env)
    def read(seconds=.2):
        data=bytearray();end=time.monotonic()+seconds
        while time.monotonic()<end:
            if select.select([master],[],[],max(0,end-time.monotonic()))[0]:data.extend(os.read(master,65536))
        return CSI.sub(b'',data).decode(errors='replace')
    def send(keys,seconds=.2):os.write(master,keys);return read(seconds)
    try:
        first=read(.6);assert 'Recalibrate' in first and 'Control: 854.5625' in first
        log=cfg/'decoder.log';assert not log.exists() or log.stat().st_size==0
        # Global dwell override must persist and feed forced candidate scans.
        send(b'\x1b[20~');assert 'EDIT Calibration time' in send(b'c')
        send(b'2x\r');assert 'Calibration time\t2\n' in (cfg/'settings.tsv').read_text()
        send(b'\x1b');assert 'Calibration: 2s / candidate' in read(.1)+send(b'\x1b[C')+send(b'\x1b[D')
        text=send(b'c')+read(3)
        assert 'Calibrating' in text and 'Recalibration failed' in text,text[-2000:]
        assert log.read_text().count('BSDR calibration ')==4,'Did not scan all candidates despite saved control'
        assert controls.read_bytes()==original and notes.read_bytes()==originalNotes
        size=log.stat().st_size;read(3.2);assert log.stat().st_size==size,'Recalibration failure auto-retried'
        # Mouse equivalent at the lower-panel border, followed by Space cancellation.
        text=send(b'\x1b[<0;82;9M',.08)+send(b' ',.1)+read(1)
        assert 'Recalibration cancelled' in text,text[-1000:]
        assert controls.read_bytes()==original and notes.read_bytes()==originalNotes
        size=log.stat().st_size;read(3.2);assert log.stat().st_size==size,'Cancellation auto-retried'
        send(b'1f');send(b'c');send(b'\x1b');read(.3)
        assert log.stat().st_size==size,'Pending editor opened recalibration'
        # Recalibrate while ordinary receiver startup is still acquiring hardware.
        # It must stop/join that worker before starting the candidate trials.
        send(b' ',.02);text=send(b'c',.08)+read(3)
        assert 'Recalibration failed' in text,text[-1800:]
        assert controls.read_bytes()==original and notes.read_bytes()==originalNotes
        size=log.stat().st_size;read(3.2);assert log.stat().st_size==size
        os.write(master,b'q');read();proc.wait(timeout=5);assert proc.returncode==0
        proc=subprocess.Popen([binary,'--decode','--profile',str(source)],stdin=slave,stdout=slave,stderr=slave,env=env)
        assert 'Calibration: 2s / candidate' in read(.6),'Saved dwell override did not reload'
        send(b'\x1b[20~');assert 'Calibration time: 2' in send(b'c')+send(b'\x1b')
        send(b'q');proc.wait(timeout=5);assert proc.returncode==0
    finally:
        if proc.poll() is None:proc.kill();proc.wait()
        os.close(master);os.close(slave)
print('PASS forced recalibration with saved choice, all candidates, keyboard/mouse, cancel/failure preservation, startup handoff and editor isolation')
