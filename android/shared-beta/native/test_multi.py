#!/usr/bin/env python3
"""Multi beta terminal startup/stop isolation; no hardware or host audio."""
from test_isolation import hide_rtl
import os,pty,fcntl,termios,struct,subprocess,select,time,re,sys,tempfile
binary=sys.argv[1]
with tempfile.TemporaryDirectory(prefix='bsdr-multi-ui-') as directory:
    env=dict(os.environ,XDG_CONFIG_HOME=directory,XDG_STATE_HOME=directory,PULSE_SERVER='unix:'+directory+'/absent')
    hide_rtl(env,directory)
    master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',28,110,0,0))
    p=subprocess.Popen([binary,'--multi','--device','999'],stdin=slave,stdout=slave,stderr=slave,env=env)
    def read(seconds):
        data=b'';end=time.monotonic()+seconds
        while time.monotonic()<end:
            if select.select([master],[],[],max(0,end-time.monotonic()))[0]:
                try:data+=os.read(master,65536)
                except OSError:break
        return re.sub(rb'\x1b\[[0-?]*[ -/]*[@-~]',b'',data).decode(errors='replace')
    try:
        screen=read(1);assert 'Stopped' in screen
        assert not os.path.exists(directory+'/bsdr/frames.log')
        os.write(master,b'1f851.375\r ');screen=read(1)
        assert 'Failed' in screen and 'Requested RTL device unavailable' in screen,screen
        # No automatic acquisition loop after an explicit failed start.
        assert 'Starting' not in read(3.2)
        os.write(master,b'q');read(.2);p.wait(timeout=4);assert p.returncode==0
        print('PASS multi terminal: manual start, missing device, no auto retry, clean quit')
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(master);os.close(slave)
