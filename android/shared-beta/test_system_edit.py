#!/usr/bin/env python3
"""System Edit shortcut, every site reachable, isolated save and cancellation."""
import os,pathlib,pty,fcntl,termios,struct,subprocess,select,time,re,sys,tempfile
from native.test_isolation import hide_rtl
with tempfile.TemporaryDirectory(prefix='bsdr-system-edit-') as d:
    root=pathlib.Path(d);config=root/'bsdr';config.mkdir();profile=root/'original.ini'
    profile.write_text('[profile]\nversion = 1\nname = Local\nsystem = Network\nprotocol = P25\ncategory = Public Safety\n'+''.join(f'\n[site Site {i:02}]\ncontrols = {851+i*.025:.5f}\n' for i in range(12)))
    env=dict(os.environ,XDG_CONFIG_HOME=d,XDG_STATE_HOME=d,XDG_DATA_HOME=str(root/'data'),PULSE_SERVER='unix:'+d+'/no-audio');hide_rtl(env,root)
    master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',20,90,0,0))
    proc=subprocess.Popen([sys.argv[1],'--decode','--profile',str(profile)],stdin=slave,stdout=slave,stderr=slave,env=env)
    def read(seconds=.2):
        data=b'';end=time.monotonic()+seconds
        while time.monotonic()<end:
            if select.select([master],[],[],max(0,end-time.monotonic()))[0]:data+=os.read(master,65536)
        return re.sub(rb'\x1b\[[0-?]*[ -/]*[@-~]',b'',data).decode(errors='replace')
    def send(keys):os.write(master,keys);return read()
    try:
        read(.8);screen=send(b'e');assert 'Edit selected profile/site' not in screen
        screen=send(b'\\');assert 'SYSTEM EDIT / SITE SETUP' in screen and 'Site 00' in screen
        listing=screen
        for _ in range(12):listing+=send(b'\x1b[B')
        listing+=send(b'\x1b[F')
        assert all(f'Site {i:02}' in listing for i in range(12)) and '+ Add site' in listing,repr(listing)
        send(b'\x1b[A');screen=send(b'\r');assert 'PROFILE SETUP' in screen
        # Preserve profile/system; edit only the last site's name and controls.
        for value in ['', '', 'Last Ridge', '853.875', '', '', '']:send(value.encode()+b'\r')
        saved=list((config/'profiles').glob('*.ini'));assert len(saved)==1
        text=saved[0].read_text();assert text.count('[site ')==12
        assert '[site Last Ridge]\ncontrols = 853.875' in text and '[site Site 00]\ncontrols = 851.00000' in text
        assert profile.read_text().count('[site ')==12
        send(b'\x1b[D\x1b[D');screen=send(b'\\');assert 'SITE SETUP' in screen
        send(b'\x1b');assert not (config/'frames.log').exists()
        os.write(master,b'q');read();proc.wait(timeout=5);assert proc.returncode==0
        print('PASS backslash System Edit, removed menu entry, all 12 sites reachable, one-site save preserves other sites, no implicit decoder start')
    finally:
        if proc.poll() is None:proc.kill();proc.wait()
        os.close(master);os.close(slave)
