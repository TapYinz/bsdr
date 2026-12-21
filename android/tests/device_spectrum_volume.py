"""Check rate position and vertical volume in the isolated Demo preview."""
from device_alias_mute import android,package,read,tap,wait
import re,subprocess,time
density=int(subprocess.check_output(android+['/system/bin/wm','density'],text=True).split()[-1])/160
def volume(lines):
    match=re.search(r'Volume (\d+)%',' '.join(lines[:5]))
    return int(match[1]) if match else -1
def swipe(x,y,dx,dy):
    active=subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
    assert any('topResumedActivity=' in r and package+'/' in r for r in active.splitlines())
    subprocess.run(android+['/system/bin/cmd','input','swipe',*map(str,map(round,[x,y,x+dx,y+dy])),'240'],check=True)
    time.sleep(.2)
for mode,width in [('portrait',56),('landscape',96)]:
    subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity','--es','test_orientation',mode],check=True)
    s=wait(lambda t,l:t['cols']==width and len(l)>=5 and len(l[0])==width and 'DEMO' in l[0] and t['spectrumPoints']==512 and volume(l)>0)
    time.sleep(.7)
    lines=read()
    bottom=s['spectrumPanelRows']-1
    fps=next(i for i,line in enumerate(lines) if ' FPS' in line)
    rate=fps+1
    assert 'Sample rate: 1.536 Msps (auto)' in lines[rate],lines[rate]
    assert lines[fps].index('FPS')+3==lines[rate].index('(auto)')+6
    assert 'Freq' in lines[bottom] and 'Squelch:' not in lines[bottom] and 'Gain:' not in lines[bottom]
    vr=rate+1 if mode=='portrait' else fps
    def check_volume_position(line,muted):
        end=line.index('% M' if muted else '%')+(3 if muted else 1)
        if mode=='portrait':
            assert end==lines[rate].index('(auto)')+6
        else:
            assert line[end:].startswith('  SIM / '),line
    check_volume_position(lines[vr],False)
    col=lines[vr].index('Volume')+4
    tap(s,col,vr)
    wait(lambda t,l:len(l)>vr and '% M' in l[vr])
    check_volume_position(read()[vr],True)
    tap(s,col,vr)
    wait(lambda t,l:len(l)>vr and '% M' not in l[vr])
    v=volume(lines)
    x=s['screenX']+s['originX']+10*s['cw']
    y=s['screenY']+(s['spectrumTop']+s['spectrumBottom'])/2
    travel=min(round(42*density),round(y-s['screenY']-3))
    swipe(x,y,0,-travel)
    wait(lambda t,l:volume(l)>v)
    swipe(x,y,0,travel)
    wait(lambda t,l:volume(l)==v)
    swipe(x,y,travel,0)
    assert volume(read())==v and read()[bottom]==lines[bottom]
    print('PASS',mode,'single control row, FPS and rate aligned, vertical volume only',flush=True)
    rx=s['screenX']+s['originX']+(lines[rate].index('Msps')+1)*s['cw']
    ry=s['screenY']+(rate+.5)*s['ch']
    swipe(rx,ry,0,round(38*density))
    if '(auto)' in lines[rate]:
        swipe(rx,ry,0,-round(38*density))
        wait(lambda t,l:'1.024 Msps' in l[rate] and '(auto)' not in l[rate] and volume(l)==v)
        swipe(rx,ry,0,round(38*density))
        wait(lambda t,l:'1.536 Msps (auto)' in l[rate] and volume(l)==v)
        print('PASS',mode,'rate swipe independent of volume',flush=True)
