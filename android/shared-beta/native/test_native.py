#!/usr/bin/env python3
"""Exercise the integrated DSP/decoder and terminal lifecycle using real IQ fixtures."""
from test_isolation import hide_rtl
import fcntl,os,pathlib,pty,re,select,signal,struct,subprocess,sys,tempfile,time
binary=sys.argv[1]
fixtures=pathlib.Path(sys.argv[2])
CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
def run(fixture=None,audioFault=False,mutedDefaults=False):
    with tempfile.TemporaryDirectory(prefix='bsdr-native-') as directory:
        master,slave=pty.openpty()
        fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,100,0,0))
        original=termios.tcgetattr(slave)
        env=dict(os.environ,XDG_STATE_HOME=directory,XDG_CONFIG_HOME=directory,
                 PULSE_SERVER="unix:"+directory+"/test-only-no-speaker")
        hide_rtl(env,directory)
        if audioFault:env["PULSE_SERVER"]="unix:"+directory+"/missing-pulse"
        args=[binary,'--decode','--fps','60']
        if fixture: args+=['--replay',str(fixture),'--loop']
        else: args+=['--device','999']
        if fixture:
            cfg=pathlib.Path(directory)/'bsdr';cfg.mkdir(exist_ok=True)
            (cfg/'aliases.tsv').write_text('10384\tFixture voice\n')
            if not mutedDefaults:(cfg/'aliases.tsv.listening.tsv').write_text('10384\t1\n')
        p=subprocess.Popen(args,stdin=slave,stdout=slave,stderr=slave,env=env)
        captured=bytearray()
        def read(seconds):
            end=time.monotonic()+seconds
            while time.monotonic()<end:
                if select.select([master],[],[],max(0,end-time.monotonic()))[0]:
                    captured.extend(os.read(master,65536))
        try:
            read(.5 if fixture else 3.5)
            initial=CSI.sub(b'',captured).decode(errors='replace')
            assert 'Decoder stopped / Space '+('Start' if fixture else 'Select') in initial
            logpath=pathlib.Path(directory)/'bsdr/decoder.log'
            assert not logpath.exists() or logpath.stat().st_size==0, 'Startup opened the decoder before Start'
            # Receiver fields must be editable before the decoder exists.
            os.write(master,b'1f852.8625\r');read(.2)
            assert 'Frequency\t852.8625' in (pathlib.Path(directory)/'bsdr/settings.tsv').read_text()
            os.write(master,b' ');read(8 if fixture else 1.5)
            assert p.poll() is None, 'Decoder failure terminated the terminal UI'
            text=CSI.sub(b'',captured).decode(errors='replace')
            assert 'SIMULATED' not in text and 'County Services' not in text
            assert 'Decoder running' in text or 'Decoder failed' in text
            if mutedDefaults:
                assert 'BSDR alias 10384: muted (decoder policy confirmed)' in logpath.read_text()
                assert not (pathlib.Path(directory)/'bsdr/aliases.tsv.listening.tsv').exists()
                os.write(master,b'q');p.wait(timeout=8)
                assert p.returncode==0
                print('PASS new aliases default muted in the native decoder, without a saved preference')
                return
            if audioFault: assert 'audio offline' in text
            os.write(master,b'\x1b[20~');read(.25)
            assert 'Settings' in CSI.sub(b'',captured).decode(errors='replace')
            if fixture:
                os.write(master,b'\x1b\x1b[Cv42\r');read(.35)
                os.write(master,b'\x1b[20~');read(.2)
                path=pathlib.Path(directory)/'bsdr/settings.tsv'
                assert path.exists() and 'Volume\t42' in path.read_text(), 'Setting was not saved'
                os.write(master,b't10384\rnTest alias\r');read(.35)
                assert '10384\tTest alias' in (pathlib.Path(directory)/'bsdr/aliases.tsv').read_text()
                if 'vc.' in fixture.name:
                    os.write(master,b'\x1br\x1b[C\r');read(1.5)
                    os.write(master,b'\x1b[20~');read(.2)
            os.write(master,b'\x1b');read(.2)
            if fixture:
                captured.clear()
                os.write(master,b'\x1b[C');read(.3)
                assert '2 Aliases' in CSI.sub(b'',captured).decode(errors='replace')
                os.write(master,b'\r');read(1)
                prefs=pathlib.Path(directory)/'bsdr/aliases.tsv.listening.tsv'
                assert prefs.exists() and '10384\t0' in prefs.read_text(), 'Alias mute was not saved'
                logpath=pathlib.Path(directory)/'bsdr/decoder.log'
                read(.5)
                assert 'BSDR alias 10384: muted (decoder policy confirmed)' in logpath.read_text(), 'Native mute policy not applied'
                captured.clear()
                os.write(master,b'\x1b[<0;88;11M');read(1)
                assert '10384\t1' in prefs.read_text(), 'Mouse Play did not enable alias'
                assert 'BSDR alias 10384: listening (decoder policy confirmed)' in logpath.read_text(), 'Native Play policy not applied'
                assert 'Unmuted' in CSI.sub(b'',captured).decode(errors='replace')
                captured.clear()
                # Shared top button stops reception even with the alias list focused.
                os.write(master,b'\x1b[<0;60;1M');read(5)
                assert '10384\t1' in prefs.read_text(), 'Receiver button changed alias listening'
                os.write(master,b'\x1b[D');read(.2)
                stopped=CSI.sub(b'',captured).decode(errors='replace')
                assert 'Decoder stopped / Space Start' in stopped, stopped[-1500:]
                captured.clear();read(3.5)
                assert 'Decoder running' not in CSI.sub(b'',captured).decode(errors='replace'), 'Manual stop auto-restarted'
                os.write(master,b' ');read(6)
                assert 'Decoder running' in CSI.sub(b'',captured).decode(errors='replace'), 'Manual restart failed'
            os.write(master,b'q')
            end=time.monotonic()+8
            while p.poll() is None and time.monotonic()<end: read(.1)
            if p.poll() is None:
                log=pathlib.Path(directory)/'bsdr/decoder.log'
                pathlib.Path('/home/tapyinz/.cache/bsdr/build/native-failure.log').write_text(log.read_text())
            p.wait(timeout=.1)
            assert p.returncode==0
            assert termios.tcgetattr(slave)==original, 'Terminal state leaked'
            log=(pathlib.Path(directory)/'bsdr/decoder.log').read_text()
            assert 'Unrecognized option' not in log, log
            assert 'Phase 1=1 Phase 2=1 DMR=0; QPSK=1' in log, 'Combined P25 mode not enabled'
            if fixture:
                assert 'Group Voice Channel User' in log or 'Group Voice Channel Grant' in log or 'WACN:' in log, log[-4000:]
                assert 'No supported devices' not in log
                if 'vc.' in fixture.name:
                    wavs=list((pathlib.Path(directory)/'bsdr/recordings').glob('*.wav'))
                    assert any(w.stat().st_size>44 for w in wavs), 'No decoded voice WAV was recorded'
                print('PASS native IQ decode, settings, shutdown:',fixture.name)
            else:
                assert 'Decoder failed' in text, text[-1500:]
                print('PASS missing USB keeps dashboard responsive and cleans up')
        except Exception:
            log=pathlib.Path(directory)/'bsdr/decoder.log'
            if log.exists(): pathlib.Path('/home/tapyinz/.cache/bsdr/build/native-last-failure.log').write_text(log.read_text())
            pathlib.Path('/home/tapyinz/.cache/bsdr/build/native-last-screen.out').write_bytes(captured)
            raise
        finally:
            if p.poll() is None:
                p.send_signal(signal.SIGTERM)
                end=time.monotonic()+5
                while p.poll() is None and time.monotonic()<end: read(.1)
                try:p.wait(timeout=.1)
                except subprocess.TimeoutExpired:p.kill();p.wait();raise
            os.close(master);os.close(slave)
import termios
if '--voice-only' in sys.argv:
    run(fixtures/'p25p1_cqpsk_vc.iq.json')
    run(fixtures/'p25p1_cqpsk_vc.iq.json',mutedDefaults=True)
elif '--audio-fault' in sys.argv:
    run(fixtures/'p25p1_cqpsk_vc.iq.json',audioFault=True)
else:
    run()
    run(fixtures/'p25p1_cqpsk_vc.iq.json')
    run(fixtures/'p25p1_cqpsk_vc.iq.json',mutedDefaults=True)
    run(fixtures/'p25p1_cqpsk_cc_simulcast.iq.json')
