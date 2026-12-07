#!/usr/bin/env python3
"""Check BSDR's real Phase 2 IQ path without hardware or speaker output."""
import fcntl,os,pathlib,pty,select,struct,subprocess,sys,tempfile,termios,time
binary=sys.argv[1]
fixture=sys.argv[2]
with tempfile.TemporaryDirectory(prefix='bsdr-phase2-') as tmp:
    master,slave=pty.openpty()
    fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,100,0,0))
    env=dict(os.environ,XDG_STATE_HOME=tmp,XDG_CONFIG_HOME=tmp,
             PULSE_SERVER='unix:'+tmp+'/no-speaker')
    proc=subprocess.Popen([binary,'--replay',fixture,'--loop','--p25-phase','2','--fps','30'],stdin=slave,stdout=slave,stderr=slave,env=env)
    captured=bytearray()
    def read(seconds):
        end=time.monotonic()+seconds
        while time.monotonic()<end:
            if select.select([master],[],[],max(0,end-time.monotonic()))[0]:captured.extend(os.read(master,65536))
    try:
        read(.5)
        assert 'Decoder stopped / Space Start' in captured.decode(errors='replace')
        os.write(master,b' ');read(10)
        assert proc.poll() is None,'Phase 2 reception terminated UI'
        log=(pathlib.Path(tmp)/'bsdr/decoder.log').read_text()
        pathlib.Path('/home/tapyinz/.cache/bsdr/build/phase2-replay.log').write_text(log)
        assert 'Phase 1=0 Phase 2=1 DMR=0; QPSK=1' in log,log[-3000:]
        assert 'P25p2 SACCH' in log,log[-3000:]
        assert 'SIMULATED' not in captured.decode(errors='replace')
        os.write(master,b' ');read(4)
        assert 'Decoder stopped / Space Start' in captured.decode(errors='replace')
        before=log.count('P25p2 SACCH')
        os.write(master,b' ');read(8)
        log=(pathlib.Path(tmp)/'bsdr/decoder.log').read_text()
        pathlib.Path('/home/tapyinz/.cache/bsdr/build/phase2-replay.log').write_text(log)
        assert log.count('P25p2 SACCH')>before,'Phase 2 failed after restart'
        print('PASS native Phase 2 carrier mode, Phase 2 SACCH IQ decode, stop/restart')
    finally:
        if proc.poll() is None:os.write(master,b'q');read(2)
        try:proc.wait(timeout=6)
        except subprocess.TimeoutExpired:proc.kill();proc.wait();raise
        os.close(master);os.close(slave)
        assert proc.returncode==0
