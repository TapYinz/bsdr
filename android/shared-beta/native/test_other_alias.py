#!/usr/bin/env python3
"""Catch-all UI commands, policy confirmation and saved state; no RF or speakers."""
from test_isolation import hide_rtl
import fcntl,json,os,pathlib,pty,re,select,struct,subprocess,sys,tempfile,termios,time
binary=os.path.abspath(sys.argv[1]);fixture=os.path.abspath(sys.argv[2]);CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
with tempfile.TemporaryDirectory(prefix='bsdr-other-alias-') as directory:
    tmp=pathlib.Path(directory);cfg=tmp/'bsdr';cfg.mkdir()
    (cfg/'aliases.tsv').write_text('0\tOther PSERN Talkgroups\n109\tNamed independent\n')
    prefs=cfg/'aliases.tsv.listening.tsv';prefs.write_text('0\t1\n109\t1\n')
    env=dict(os.environ,XDG_CONFIG_HOME=directory,XDG_STATE_HOME=directory,XDG_DATA_HOME=directory,PULSE_SERVER='unix:'+directory+'/no-speaker')
    hide_rtl(env,tmp)
    master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,100,0,0))
    proc=subprocess.Popen([binary,'--decode','--replay',fixture,'--loop'],stdin=slave,stdout=slave,stderr=slave,env=env)
    captured=bytearray();log=cfg/'decoder.log'
    def read(seconds=.3):
        data=bytearray();end=time.monotonic()+seconds
        while time.monotonic()<end:
            if select.select([master],[],[],max(0,end-time.monotonic()))[0]:data.extend(os.read(master,65536))
        captured.extend(data);return CSI.sub(b'',data).decode(errors='replace')
    def send(keys,seconds=.3):os.write(master,keys);return read(seconds)
    def voicebytes():
        return sum(max(0,p.stat().st_size-44) for p in (cfg/'recordings').glob('*.wav'))
    def awaitgrowth(before,seconds=8):
        end=time.monotonic()+seconds
        while time.monotonic()<end:
            read(.3)
            if voicebytes()>before+1000:return voicebytes()
        raise AssertionError(f'Voice recording did not grow beyond {before}: {voicebytes()}')
    try:
        read(.5);send(b'\x1b[C ' ,3) # Config -> Playing, start replay.
        send(b'r\x1b[C\r');awaitgrowth(0)
        send(b'\x1b[C');assert '0\t1' in prefs.read_text()
        mark=log.stat().st_size;send(b'\r',2)
        assert '0\t0' in prefs.read_text()
        assert 'BSDR alias 0: muted (decoder policy confirmed)' in log.read_text()[mark:]
        muted=voicebytes();read(1) # Recording growth is not a playback-mute measurement.
        assert '109\t1' in prefs.read_text(),'Catch-all changed named alias preference'
        send(b'\x1b[D');screen=send(b'\x1b[C');assert 'Muted' in screen
        mark=log.stat().st_size;send(b'\r',1)
        assert 'BSDR alias 0: listening (decoder policy confirmed)' in log.read_text()[mark:]
        resumed=awaitgrowth(muted)
        # Mute fallback again, then add an explicit exception for the fixture's TG10384.
        send(b'\r',1);mark=log.stat().st_size
        send(b'\x1b[20~t10384\rnFixture exception\r\x1b')
        assert '10384\t0' in prefs.read_text(),'New named alias did not default to muted'
        send(b'\x1b[B\x1b[B\r',1)
        assert '0\t0' in prefs.read_text() and '10384\t1' in prefs.read_text()
        assert 'BSDR alias 10384: listening (decoder policy confirmed)' in log.read_text()[mark:]
        exception=awaitgrowth(voicebytes())
        # Change fallback both ways; the named exception must stay enabled.
        send(b'\x1b[A\x1b[A\r',1);send(b'\r',1)
        assert '0\t0' in prefs.read_text() and '10384\t1' in prefs.read_text()
        awaitgrowth(voicebytes())
        # Stop/restart with fallback muted and named exception enabled.
        send(b'\x1b[D ' ,2);mark=log.stat().st_size;send(b' ',3)
        tail=log.read_text()[mark:]
        assert 'BSDR alias 0: muted (decoder policy confirmed)' in tail
        assert 'BSDR alias 10384: listening (decoder policy confirmed)' in tail
        send(b'q');proc.wait(timeout=8);assert proc.returncode==0
        report={'result':'pass','recorded_bytes_at_mute':muted,'after_unmute':resumed,'named_exception_voice_bytes':exception,'catchall_mute_policy_confirmed':True,'named_exception_independent':True,'restart_restored_policy':True,'speaker_playback':False}
        output=pathlib.Path.home()/'.cache/bsdr/build/other-alias-test';output.mkdir(exist_ok=True)
        (output/'result.json').write_text(json.dumps(report,indent=2)+'\n');(output/'decoder.log').write_text(log.read_text());(output/'screen.out').write_bytes(captured)
        print(json.dumps(report))
    except Exception:
        output=pathlib.Path.home()/'.cache/bsdr/build/other-alias-test';output.mkdir(exist_ok=True)
        if log.exists():(output/'failure.log').write_text(log.read_text())
        (output/'failure-screen.out').write_bytes(captured)
        raise
    finally:
        if proc.poll() is None:proc.terminate();read(1)
        if proc.poll() is None:proc.kill()
        proc.wait();os.close(master);os.close(slave)
