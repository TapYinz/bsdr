#!/usr/bin/env python3
"""Profiles: strict parsing, selector, learned-control isolation, bounded missing-USB scan."""
import fcntl,os,pathlib,pty,re,select,struct,subprocess,sys,tempfile,termios,time,shutil
from native.test_isolation import hide_rtl
binary=os.path.abspath(sys.argv[1]);root=pathlib.Path(__file__).parent
CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
with tempfile.TemporaryDirectory(prefix='bsdr-profile-page-') as tmp:
    tmp=pathlib.Path(tmp)
    env=dict(os.environ,XDG_CONFIG_HOME=str(tmp),XDG_DATA_HOME=str(tmp/'data'),XDG_STATE_HOME=str(tmp),PULSE_SERVER='unix:'+str(tmp/'no-speaker'))
    hide_rtl(env,tmp)
    profiles=tmp/'bsdr/profiles';profiles.mkdir(parents=True)
    for source in (root/'config/profiles').glob('*.ini'):shutil.copy2(source,profiles)
    valid=(profiles/'sno911.ini').read_text();bad=tmp/'bad.ini'
    for content,reason in [
        (valid.replace('version = 1','version = 2'),'unsupported profile version'),
        (valid.replace('protocol = P25\n',''),'protocol and category are required'),
        (valid.replace('start_mhz =\nlast_heard','start_mhz = 850.0\nlast_heard'),'listed control candidate'),
        (valid.replace('start_mhz =\nlast_heard','start_mhz = nan\nlast_heard'),'frequency'),
        (valid.replace('calibration_seconds = 8','calibration_seconds = 0'),'calibration_seconds must be 1-60'),
        (valid.replace('system = Sno911','system = Sno911\nsystem = Other'),'duplicate key'),
        (valid.replace('last_heard_mhz =','last_heard ='),'unknown site key'),
        (valid.replace('[site North Simulcast]','[site South Simulcast]'),'duplicate site name'),
    ]:
        bad.write_text(content)
        result=subprocess.run([binary,'--demo','--profile',str(bad)],env=env,capture_output=True,text=True,timeout=4)
        assert result.returncode==1 and reason in result.stderr,(reason,result.stderr)
    def session(args,check):
        master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,100,0,0))
        proc=subprocess.Popen([binary,'--decode','--device','999',*args],stdin=slave,stdout=slave,stderr=slave,env=env)
        captured=[]
        def read(seconds=.25):
            data=bytearray();end=time.monotonic()+seconds
            while time.monotonic()<end:
                if select.select([master],[],[],max(0,end-time.monotonic()))[0]:data.extend(os.read(master,65536))
            text=CSI.sub(b'',data).decode(errors='replace');captured.append(text);return text
        def send(keys):os.write(master,keys);return read()
        try:
            check(read,send,captured)
            os.write(master,b'q');read();proc.wait(timeout=6);assert proc.returncode==0
        finally:
            if proc.poll() is None:proc.kill();proc.wait()
            os.close(master);os.close(slave)
    def empty(read,send,output):
        first=read(.5);assert '2 Profile Setup' in first and '< 1/4 >' in first
        assert 'Frequency: Not set' in first and 'Profile: None' in first
        assert 'Space Select' in first
        assert '2 Select Profile' in send(b' ')
        assert '2 Profile Setup' in send(b'\r')
        log=tmp/'bsdr/decoder.log';assert not log.exists() or log.stat().st_size==0
    session([],empty)
    def browse(read,send,output):
        first=read(.5);assert 'Frequency: Not set' in first and 'Control: not chosen' in first
        assert '2 Select Profile' in send(b'e')
        assert 'Sno911 - Everett area' in ''.join(output)
        send(b'\x1b[A');send(b'\x1b[B');assert '2 Profile Setup' in send(b'\x1b')
        assert '853.5875' in send(b'\x1b[B')
        assert 'No saved control' in send(b'\r')
        send(b'\x1b[A')
        assert '2 Now Playing' in send(b'\x1b[C')
        assert '2 Select Profile' in send(b'e'),'Selector hotkey must work from another page'
        assert '2 Profile Setup' in send(b' ')
        assert 'Frequency\t\n' in (tmp/'bsdr/settings.tsv').read_text()
        # Pending numeric editor captures e and Enter; it cannot open/select profiles.
        send(b'1f');send(b'e');send(b'\x1b');
        read(3.2)
        log=tmp/'bsdr/decoder.log';assert not log.exists() or log.stat().st_size==0
    session(['--profile',str(profiles/'sno911.ini')],browse)
    # Simulate a previously learned choice. A changed candidate list or another
    # site/system must never inherit this control, nor the global Frequency.
    controls=tmp/'bsdr/control-channels.tsv'
    key='Sno911\tSouth Simulcast\t853.8500,854.0125,854.2125,854.5625,'
    controls.write_text(key+'\t854.5625\n')
    def learned(read,send,output):
        first=read(.5);assert 'Control: 854.5625' in first and 'Frequency: 854.5625' in first
        assert 'Control: not chosen' in send(b'\x1b[B')
        assert 'Frequency: Not set' in ''.join(output)
        send(b'e');send(b'\x1b[A');changed=send(b'\r')
        assert 'PSERN' in changed and 'Control: not chosen' in changed
    session(['--profile',str(profiles/'sno911.ini')],learned)
    changed=tmp/'changed.ini';changed.write_text(valid.replace('853.8500, ',''))
    def changed_candidates(read,send,output):
        first=read(.5);assert 'Control: not chosen' in first and 'Frequency: Not set' in first
    session(['--profile',str(changed)],changed_candidates)
    with controls.open('a') as out:out.write('Sno911\tNorth Simulcast\t853.5875,853.6125,853.7500,853.9250,\t853.5875\n')
    with (tmp/'bsdr/settings.tsv').open('a') as out:out.write('Profile site\tSno911 - Everett area\tNorth Simulcast\n')
    def restored_site(read,send,output):
        first=read(.5);assert 'Control: 853.5875' in first and 'Frequency: 853.5875' in first
    session(['--profile',str(profiles/'sno911.ini')],restored_site)
    # All missing-device candidates must finish and save no false winner; Stop
    # during acquisition cancels without automatic retry.
    controls.unlink();log=tmp/'bsdr/decoder.log';log.write_text('')
    scan=tmp/'scan.ini';scan.write_text(valid.replace('calibration_seconds = 8','calibration_seconds = 1'))
    def failure(read,send,output):
        read(.5);started=send(b' ');assert 'Calibrating' in started and 'Space Cancel' in started
        read(5)
        text=''.join(output);assert 'Calibration failed' in text,text[-1800:]
        assert not controls.exists(),'Failed calibration saved a control'
        assert 'Frequency\t\n' in (tmp/'bsdr/settings.tsv').read_text()
        engine=log.read_text();assert engine.count('BSDR calibration ')==4,engine[-1800:]
        before=log.stat().st_size;read(3.2);assert log.stat().st_size==before,'Failed scan auto-restarted'
        send(b' ');send(b'\x1b[<0;60;1M');read(2) # Same primary button cancels the scan.
        assert 'Calibration cancelled' in ''.join(output)
        before=log.stat().st_size;read(3.2);assert log.stat().st_size==before,'Cancelled scan auto-restarted'
    session(['--profile',str(scan)],failure)
print('PASS profile parser/selector, unset defaults, per-system/site cache, calibration failure/cancel and no automatic retry')
