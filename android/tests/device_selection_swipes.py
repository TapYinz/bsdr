"""Verify vertical selection in Demo without activating entries."""
from device_alias_mute import android, package, read, tap, wait
import subprocess
import time

density=int(subprocess.check_output(android+['/system/bin/wm','density'],text=True).split()[-1])

def swipe(x,y,dy):
    active=subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
    assert any('topResumedActivity=' in l and package+'/' in l for l in active.splitlines())
    subprocess.run(android+['/system/bin/cmd','input','swipe',
                          *map(str,map(round,[x,y,x,y+dy])), '270'],check=True)

for mode,width in [('landscape',96),('portrait',56)]:
    subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity',
                            '--es','test_orientation',mode],check=True)
    s=wait(lambda s,l:s['cols']==width and len(l)==s['rows'] and len(l[0])==width
           and any('DEMO /' in line for line in l[:5]) and 'Now Playing' in l[s['lowerPanelRow']] and s['aliasFontBottom']>0)
    time.sleep(.7)
    wait(lambda t,l: any("STATUS" in row for row in l) and any("TG / ALIAS" in row for row in l))
    lines=read()
    for alias in (False,True):
        start=next(i for i,row in enumerate(lines) if ('TG / ALIAS' if alias else 'STATUS') in row)+1
        col=(width//2+1 if width==96 else 2) if alias else 1
        x=s['screenX']+s['originX']+(col+6)*s['cw']
        y=s['screenY']+(start+.5)*s['ch']
        step=round(44*density/160)
        for offset in [1,0]:
            swipe(x,y if offset else y+step,step if offset else -step)
            if alias:
                wait(lambda t,l:l[start+offset][col]=='>')
            else:
                time.sleep(.35)
                assert not any(row[1]=='>' for row in read()[start:start+2])
                tap(s,col+5,start)
                time.sleep(.25)
                assert not any(row[1]=='>' for row in read()[start:start+2])
        print('PASS',mode,'Aliases' if alias else 'Now Playing',flush=True)
    tap(s,lines[0].index('Input /')+3,0)
    s=wait(lambda s,l:s['inputMenu'] and s['menuSelected']==0 and s['recBottom']>s['recTop'])
    x=s['screenX']+(s['recLeft']+s['recRight'])/2
    y=s['screenY']+(s['recTop']+s['recBottom'])/2
    delta=round(s['ch']*1.3)
    for offset in [1,0]:
        swipe(x,y if offset else y+delta,delta if offset else -delta)
        wait(lambda t,l:t['inputMenu'] and t['menuSelected']==offset and not t['recording']
             and s['startRequests']==t['startRequests'])
    tap(s,10,s['lowerPanelRow']+2)
    wait(lambda s,l:not s['inputMenu'])
    print('PASS',mode,'Input selection, recording unchanged',flush=True)
    tap(s,lines[0].index('Input /')+3,0)
    s=wait(lambda t,l:t['inputMenu'] and t['menuSelected']==0 and t['recBottom']>t['recTop'])
    assert not any(label.startswith(('Refresh','Cancel')) for label in s['menuItems'])
    for row in (0,s['lowerPanelRow']+2):
        swipe(x,y,delta)
        wait(lambda t,l:t['inputMenu'] and t['menuSelected']==1)
        tap(s,3,row)
        wait(lambda t,l:not t['inputMenu'] and t['singleMode']==0 and not t['recording'])
        tap(s,lines[0].index('Input /')+3,0)
        s=wait(lambda t,l:t['inputMenu'] and t['menuSelected']==0)
    tap(s,3,0)
    wait(lambda t,l:not t['inputMenu'])
    print('PASS',mode,'Input refresh on open and outside dismissal',flush=True)
