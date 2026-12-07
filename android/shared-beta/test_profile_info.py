#!/usr/bin/env python3
"""Read-only profile/site info, audience metadata, scrolling, context and provenance."""
import fcntl,os,pathlib,pty,re,select,shutil,struct,subprocess,sys,tempfile,termios,time
from native.test_isolation import hide_rtl
binary=os.path.abspath(sys.argv[1]);root=pathlib.Path(__file__).parent
CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
with tempfile.TemporaryDirectory(prefix='bsdr-info-test-') as tmp:
    tmp=pathlib.Path(tmp);profiles=tmp/'bsdr/profiles';profiles.mkdir(parents=True)
    for p in (root/'config/profiles').iterdir():shutil.copy2(p,profiles/p.name)
    env=dict(os.environ,XDG_CONFIG_HOME=str(tmp),XDG_DATA_HOME=str(tmp/'data'),XDG_STATE_HOME=str(tmp),PULSE_SERVER='unix:'+str(tmp/'no-speaker'))
    hide_rtl(env,tmp)
    valid=(profiles/'sno911.ini').read_text();bad=tmp/'bad.ini';bad.write_text(valid)
    audience=tmp/'bad.audience.tsv'
    for content,reason in [
        ('1\tName\tAgency\tDesc\tTag\tnonsense\n','encryption must be'),
        ('65536\tName\tAgency\tDesc\tTag\tclear\n','ID must be'),
        ('1\tName\n','6 TSV fields'),
        ('1\tName\tAgency\tDesc\tTag\tclear\n'*2,'duplicate talkgroup'),
        ('1\tName\tAgency\tDesc\tTag\tclear\x1b\n','control character'),
    ]:
        audience.write_text(content)
        result=subprocess.run([binary,'--demo','--profile',str(bad)],env=env,capture_output=True,text=True,timeout=4)
        assert result.returncode==1 and reason in result.stderr,(reason,result.stderr)
    def session(check):
        master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,100,0,0))
        proc=subprocess.Popen([binary,'--decode','--device','999','--profile',str(profiles/'sno911.ini')],stdin=slave,stdout=slave,stderr=slave,env=env)
        def read(seconds=.18):
            data=bytearray();end=time.monotonic()+seconds
            while time.monotonic()<end:
                if select.select([master],[],[],max(0,end-time.monotonic()))[0]:data.extend(os.read(master,65536))
            return CSI.sub(b'',data).decode(errors='replace')
        def send(keys):os.write(master,keys);return read()
        def allinfo():
            text=send(b'\x1b[F')+send(b'\x1b[H')
            for _ in range(22):text+=send(b'\x1b[B'*6)
            return text
        try:
            check(read,send,allinfo,master,slave)
            os.write(master,b'q');read();proc.wait(timeout=5);assert proc.returncode==0
        finally:
            if proc.poll() is None:proc.kill();proc.wait()
            os.close(master);os.close(slave)
    def readonly(read,send,allinfo,master,slave):
        first=read(.5);assert 'Decoder stopped' in first and 'Frequency: Not set' in first
        info=send(b'?');assert '2 Site Info' in info and 'WHO YOU MAY HEAR' in info and 'Fire / EMS' in info
        site=allinfo()
        for text in ['TG 37','Everett/Marysville','[Encrypted]','TG 635','Chosen control: Not chosen','Historical last heard: 854.5625','Site location: Unknown','Source: https://']:
            assert text in site,(text,site[-1000:])
        profile=send(b'\r');assert '2 Profile Info' in profile
        details=allinfo();assert 'Area: Everett' in details and 'Sites: 5' in details and 'Audience file:' in details
        assert '2 Profile Setup' in send(b'\x1b')
        # Info button matches keyboard and remains inside the lower border.
        assert '2 Site Info' in send(b'\x1b[<0;94;9M')
        assert '2 Profile Setup' in send(b'\x1b')
        send(b'e');send(b'\x1b[A') # Highlight PSERN without selecting it.
        assert '2 Profile Info' in send(b'?')
        candidate=allinfo();assert 'Seattle Police' in candidate and '[Partial encryption]' in candidate
        assert '2 Select Profile' in send(b'\x1b')
        setup=send(b'\x1b');assert 'Sno911 - Everett area' in setup,'Preview changed selected profile'
        assert not (tmp/'bsdr/settings.tsv').exists(),'Read-only info changed settings'
        assert not (tmp/'bsdr/aliases.tsv').exists(),'Audience examples became aliases'
        # A pending numeric editor must capture ?, not open another surface.
        assert 'EDIT Frequency' in send(b'1f')
        assert 'Site Info' not in send(b'?')
        send(b'\x1b')
        # Small terminal, scroll, restore; no editor/config/data loss.
        send(b'?');fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',20,80,0,0));small=read(.3)
        assert '2 Site Info' in small
        send(b'\x1b[F');fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,100,0,0));assert 'Audience file:' in read(.3)
        send(b'\x1b')
        # A deliberate manual frequency change records provenance, separately
        # from the unchanged frequency cache format used by older binaries.
        send(b'1f854.5625\r')
        assert '\t854.5625\tmanual\n' in (tmp/'bsdr/control-origins.tsv').read_text()
        send(b'?');assert 'Control origin: Manual entry' in allinfo()
        log=tmp/'bsdr/decoder.log';assert not log.exists() or log.stat().st_size==0,'Info started the receiver'
    session(readonly)
    origins=tmp/'bsdr/control-origins.tsv';origins.write_text(origins.read_text().replace('\tmanual','\tcalibrated'))
    def persisted(read,send,allinfo,master,slave):
        read(.5);send(b'?');assert 'Control origin: Control calibration' in allinfo()
        assert 'Chosen control: 854.5625' in allinfo()
    session(persisted)
    origins.unlink();(profiles/'sno911.audience.tsv').unlink()
    def unknown(read,send,allinfo,master,slave):
        read(.5);text=send(b'?');assert 'Not configured.' in text
        text=allinfo();assert 'Unknown (older saved choice)' in text
    session(unknown)
print('PASS profile/site info, audience validation, encrypted/partial labels, preview/editor isolation, resize, provenance and no decoder start')
