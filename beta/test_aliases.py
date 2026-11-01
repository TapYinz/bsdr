#!/usr/bin/env python3
"""Alias page: isolated preferences, keyboard/mouse, resize and restart persistence."""
import fcntl,os,pathlib,pty,re,select,struct,subprocess,sys,tempfile,termios,time
CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
binary=os.path.abspath(sys.argv[1])
with tempfile.TemporaryDirectory(prefix='bsdr-alias-page-') as tmp:
    names=pathlib.Path(tmp)/'aliases.tsv'
    names.write_text(''.join(f'{i}\tAlias {i:03d}\n' for i in range(1,31)))
    prefs=pathlib.Path(str(names)+'.listening.tsv')
    def run(reload=False):
        master,slave=pty.openpty()
        fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',20,80,0,0))
        env=dict(os.environ,XDG_CONFIG_HOME=tmp,XDG_STATE_HOME=tmp)
        proc=subprocess.Popen([binary,'--demo','--aliases',str(names)],stdin=slave,stdout=slave,stderr=slave,env=env)
        def read(seconds=.25):
            data=bytearray();end=time.monotonic()+seconds
            while time.monotonic()<end:
                if select.select([master],[],[],max(0,end-time.monotonic()))[0]:data.extend(os.read(master,65536))
            return CSI.sub(b'',data).decode(errors='replace')
        def send(keys):os.write(master,keys);return read()
        try:
            read();screen=send(b'\x1b[C\x1b[C')
            assert '2 Aliases' in screen and 'MUTE STATUS' in screen and 'Alias 001' in screen
            if reload:
                assert '[Play]' in screen and 'Muted' in screen
                assert '1\t0' in prefs.read_text()
                return
            send(b'\r');assert '1\t0' in prefs.read_text()
            send(b'\x1b[<0;68;11M');assert '1\t1' in prefs.read_text()
            send(b' ');assert '1\t0' in prefs.read_text()
            assert 'Alias 030' in send(b'\x1b[B'*29)
            fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,100,0,0))
            assert 'Alias 030' in read()
            assert 'EDIT Frequency' in send(b'1f');before=prefs.read_text();send(b' ')
            assert prefs.read_text()==before, 'Editor activated alias action'
            send(b'\x1b')
        finally:
            os.write(master,b'q');read();proc.wait(timeout=4)
            os.close(master);os.close(slave)
            assert proc.returncode==0
    run();run(reload=True)
print('PASS alias page keyboard/mouse, scrolling/resize, editor isolation, saved mute reload')
