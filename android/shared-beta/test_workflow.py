#!/usr/bin/env python3
"""Empty configuration -> wizard -> aliases -> isolated system switch -> reload."""
import fcntl,os,pathlib,pty,re,select,struct,subprocess,sys,tempfile,termios,time
from native.test_isolation import hide_rtl
binary=os.path.abspath(sys.argv[1]);CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
with tempfile.TemporaryDirectory(prefix='bsdr-workflow-') as tmp:
    tmp=pathlib.Path(tmp);env=dict(os.environ,XDG_CONFIG_HOME=str(tmp),XDG_DATA_HOME=str(tmp/'data'),XDG_STATE_HOME=str(tmp/'state'),PULSE_SERVER='unix:'+str(tmp/'no-audio'))
    (tmp/'bsdr').mkdir()
    (tmp/'bsdr/aliases.tsv').write_text('37\tOld Dispatch\n38\tLegacy Only\n')
    (tmp/'bsdr/aliases.tsv.listening.tsv').write_text('0\t1\n37\t1\n38\t1\n')
    hide_rtl(env,tmp)
    master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',28,110,0,0))
    proc=subprocess.Popen([binary,'--decode','--device','999'],stdin=slave,stdout=slave,stderr=slave,env=env)
    def read(seconds=.18):
        out=b'';end=time.monotonic()+seconds
        while time.monotonic()<end:
            if select.select([master],[],[],max(0,end-time.monotonic()))[0]:out+=os.read(master,65536)
        return CSI.sub(b'',out).decode(errors='replace')
    def send(keys):os.write(master,keys);return read()
    def wizard(name,system):
        send(b'e');send(b'\x1b[B'*(len(list((tmp/'bsdr/profiles').glob('*.ini')))+1)) # from None only first creation
    try:
        first=read(1);assert 'Profile: None' in first,first
        assert 'Space Select' in first
        assert '+ New profile' in send(b' ')
        # The same top button confirms the selected New profile action.
        assert 'PROFILE SETUP' in send(b'\x1b[<0;70;1M')
        # Cancellation preserves empty state, q is text in a wizard.
        send(b'q Cancel');send(b'\x1b');assert not list((tmp/'bsdr/profiles').glob('*.ini'))
        send(b'e');send(b'\x1b[B');send(b'\r')
        for value in ['Local Fire','System A','South','854.5625, 854.0125','Public Safety','https://example.test','']:
            send(value.encode()+b'\r')
        assert len(list((tmp/'bsdr/profiles').glob('*.ini')))==1
        # New profile opens Aliases. Unknown talkgroups default muted and can be enabled.
        screen=send(b'\x1b[C')+send(b'\x1b[D');assert 'Other talkgroups' in screen
        send(b' ')
        scope=tmp/'bsdr/systems'/'System A'.encode().hex()
        assert '0\t1' in (scope/'aliases.tsv.listening.tsv').read_text()
        # Add a decimal TG using the normal Settings controls.
        send(b'\x1b[20~');send(b't37\r');send(b'nFire TAC 1\r');send(b'\x1b')
        assert '37\tFire TAC 1' in (scope/'aliases.tsv').read_text()
        send(b'e');send(b'\x1b[B'*4);send(b'\r')
        assert '37\tFire TAC 1' in (scope/'aliases.tsv').read_text()
        assert '37\t0' in (scope/'aliases.tsv.listening.tsv').read_text()
        assert '38\t1' in (scope/'aliases.tsv.listening.tsv').read_text()
        # Create another profile (selector starts on Local Fire, next row is New).
        send(b'e');send(b'\x1b[B');send(b'\r')
        for value in ['County Police','System B','North','853.5','Public Safety','','']:
            send(value.encode()+b'\r')
        assert len(list((tmp/'bsdr/profiles').glob('*.ini')))==2
        # Import explicitly into a fresh scope: default-muted metadata must not
        # override the legacy user's saved enabled choices.
        send(b'e');send(b'\x1b[B'*4);send(b'\r')
        scope_b=tmp/'bsdr/systems'/'System B'.encode().hex()
        assert '37\t1' in (scope_b/'aliases.tsv.listening.tsv').read_text()
        assert '37\tOld Dispatch' in (scope_b/'aliases.tsv').read_text()
        # No System A aliases or enabled fallback leak into System B.
        send(b'\x1b[C');screen=send(b'\x1b[D');assert 'Fire TAC 1' not in screen,screen
        send(b' ');scope_b=tmp/'bsdr/systems'/'System B'.encode().hex()
        assert (scope_b/'aliases.tsv.listening.tsv').exists()
        # Switch back: selector [None, Local Fire, County Police], up selects Local Fire.
        assert 'Space Select' in send(b'e')
        send(b'\x1b[A');assert 'Space Start' in send(b'\x1b[<0;70;1M')
        screen=send(b'\x1b[C')+send(b'\x1b[C')
        assert 'Fire TAC 1' in screen
        assert '0\t1' in (scope/'aliases.tsv.listening.tsv').read_text()
        # Start is explicit; no USB retry/log decode during all setup actions.
        log=tmp/'state/bsdr/decoder.log';assert 'BSDR P25 decoder:' not in log.read_text()
        send(b'q');proc.wait(timeout=5);assert proc.returncode==0
        proc=subprocess.Popen([binary,'--decode','--device','999'],stdin=slave,stdout=slave,stderr=slave,env=env)
        assert 'Local Fire' in read(.6)
        send(b'\t');send(b'\x1b[A');assert 'Volume\t70\n' in (tmp/'bsdr/settings.tsv').read_text()
        send(b'\x1b[B'*20);assert 'Volume\t0\n' in (tmp/'bsdr/settings.tsv').read_text()
        send(b'\x1b[A'*30);assert 'Volume\t100\n' in (tmp/'bsdr/settings.tsv').read_text()
        send(b'\t');send(b'\x1b[B');assert 'Volume\t100\n' in (tmp/'bsdr/settings.tsv').read_text()
        screen=send(b'\x1b[C')+send(b'\x1b[C');assert 'Fire TAC 1' in screen
        assert '0\t1' in (scope/'aliases.tsv.listening.tsv').read_text()
        send(b'q');proc.wait(timeout=5);assert proc.returncode==0
    finally:
        if proc.poll() is None:proc.kill();proc.wait()
        os.close(master);os.close(slave)
print('PASS shared Select/Start button, empty setup, cancel, create, alias entry, listening persistence, system isolation, arrow volume/clamps and no implicit receiver start')
