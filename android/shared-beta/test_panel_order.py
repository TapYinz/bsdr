#!/usr/bin/env python3
"""Saved lower-page order, validation, and mixed alias states across navigation/restart."""
import fcntl,os,pathlib,pty,re,select,struct,subprocess,sys,tempfile,termios,time
from native.test_isolation import hide_rtl
binary=os.path.abspath(sys.argv[1]);CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
with tempfile.TemporaryDirectory(prefix='bsdr-order-') as directory:
    tmp=pathlib.Path(directory);cfg=tmp/'bsdr';cfg.mkdir()
    (cfg/'aliases.tsv').write_text('109\tFire one\n111\tFire two\n')
    prefs=cfg/'aliases.tsv.listening.tsv';prefs.write_text('109\t1\n111\t0\n');original=prefs.read_bytes()
    env=dict(os.environ,XDG_CONFIG_HOME=directory,XDG_STATE_HOME=directory,XDG_DATA_HOME=directory,PULSE_SERVER='unix:'+directory+'/no-speaker')
    hide_rtl(env,tmp)
    for restart in (False,True):
        master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,100,0,0))
        proc=subprocess.Popen([binary,'--decode'],stdin=slave,stdout=slave,stderr=slave,env=env)
        def read(seconds=.2):
            data=bytearray();end=time.monotonic()+seconds
            while time.monotonic()<end:
                if select.select([master],[],[],max(0,end-time.monotonic()))[0]:data.extend(os.read(master,65536))
            return CSI.sub(b'',data).decode(errors='replace')
        def send(keys):os.write(master,keys);return read()
        try:
            assert 'Profile Setup' in read(.5)
            if not restart:
                send(b'\x1b[20~');assert 'EDIT Panel order' in send(b'd')
                assert 'Use each page once' in send(b'1323\r')
                send(b'\x1bd');text=send(b'1423x\r');assert '1423x' not in text
                assert 'Panel order\t1423\n' in (cfg/'settings.tsv').read_text()
                send(b'\x1b')
            aliases=send(b'\x1b[C');assert '2 Aliases' in aliases and 'Unmuted' in aliases and 'Muted' in aliases and 'Stopped' in aliases
            assert '2 Now Playing' in send(b'\x1b[C')
            assert '2 Events' in send(b'\x1b[C')
            assert '2 Profile Setup' in send(b'\x1b[C')
            aliases=send(b'\x1b[C');assert 'Unmuted' in aliases and 'Muted' in aliases
            send(b'\x1b[20~');assert 'Unmuted' in send(b'\x1b')
            assert prefs.read_bytes()==original,'Navigation changed saved alias choices'
            send(b'q');proc.wait(timeout=5);assert proc.returncode==0
        finally:
            if proc.poll() is None:proc.kill();proc.wait()
            os.close(master);os.close(slave)
print('PASS panel order validation/persistence and mixed alias states across pages, Settings and app restart')
