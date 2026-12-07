#!/usr/bin/env python3
"""Verify Audio Test keyboard/mouse routing, mute and a missing audio server."""
from test_isolation import hide_rtl
import fcntl,os,pty,re,select,signal,struct,subprocess,sys,tempfile,termios,time
binary=sys.argv[1]
CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
with tempfile.TemporaryDirectory(prefix='bsdr-audio-') as directory:
    master,slave=pty.openpty()
    fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',20,90,0,0))
    original=termios.tcgetattr(slave)
    env=dict(os.environ,PULSE_SERVER='unix:'+directory+'/missing-server',XDG_STATE_HOME=directory,XDG_CONFIG_HOME=directory)
    # Missing RTL is intentional: the tone must work independently of the engine's exit flag.
    hide_rtl(env,directory)
    p=subprocess.Popen([binary,'--decode','--device','999'],stdin=slave,stdout=slave,stderr=slave,env=env)
    def read(seconds=.3):
        data=bytearray();end=time.monotonic()+seconds
        while time.monotonic()<end:
            if select.select([master],[],[],max(0,end-time.monotonic()))[0]:data.extend(os.read(master,65536))
        return CSI.sub(b'',data).decode(errors='replace')
    def send(data,seconds=.3):os.write(master,data);return read(seconds)
    try:
        assert 'F10 Audio Test' in read(1)
        send(b'1f851.375\r ',1) # Explicitly start the missing-USB path; startup itself stays stopped.
        assert 'Audio Test failed:' in send(b'\x1b[21~',1)
        assert p.poll() is None
        # F10 works via CSI as well and cannot interrupt an inline editor.
        assert 'EDIT Frequency' in send(b'1f')
        assert 'Audio Test failed:' not in send(b'\x1b[21~')
        send(b'\x1b')
        # Top-right button: 90 columns, F9 at x75, Audio Test x60 (zero-based).
        send(b'\x1b[<0;64;1M',1)
        assert send(b'\x1b[C\x1b[C\x1b[C').count('Audio Test failed:')>=2
        os.write(master,b'q');read(.3);p.wait(timeout=4)
        assert termios.tcgetattr(slave)==original
        # Demo has editable controls without requiring a running decoder session.
        p=subprocess.Popen([binary,'--demo'],stdin=slave,stdout=slave,stderr=slave,env=env)
        read(.5)
        send(b'2m\x1b[C\r')
        assert 'muted' in send(b'\x1b[21~',.5)
        send(b'm\x1b[D\r')
        assert 'Audio Test failed:' in send(b'\x1b[<0;64;1M',1)
        os.write(master,b'q')
        end=time.monotonic()+4
        while p.poll() is None and time.monotonic()<end:read(.1)
        p.wait(timeout=.1)
        assert p.returncode==0 and termios.tcgetattr(slave)==original
        print('PASS Audio Test: keyboard, mouse, missing RTL/audio, mute, editor isolation, cleanup')
    finally:
        if p.poll() is None:p.kill();p.wait()
        os.close(master);os.close(slave)
