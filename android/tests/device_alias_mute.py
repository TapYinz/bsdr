"""Exercise the isolated Android preview in Demo with test_capture enabled."""
from pathlib import Path
import re
import subprocess
import time
import json

home = Path('/proc/1/root/data/user/0/org.tapyinz.bsdr.preview/files')
android = ['chroot', '/proc/1/root']
package = 'org.tapyinz.bsdr.preview'

def read():
    return (home/'screen.txt').read_text().splitlines()

def wait(predicate):
    end = time.monotonic()+10
    while time.monotonic()<end:
        try:
            state = json.loads((home/'ui-state.json').read_text())
            if state['windowFocus'] and predicate(state,read()):
                return state
        except (ValueError,FileNotFoundError):
            pass
        time.sleep(.1)
    raise AssertionError(read())

def tap(state,x,y):
    activities = subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
    assert any('topResumedActivity=' in line and package+'/' in line for line in activities.splitlines())
    subprocess.run(android+['/system/bin/cmd','input','tap',
        str(round(state['screenX']+state['originX']+(x+.5)*state['cw'])),
        str(round(state['screenY']+(y+.5)*state['ch']))],check=True)

def statuses(lines):
    return [line[-11:-2].strip() for line in lines if line[-11:-2].strip() in ('[Muted]','[Unmuted]')]

if __name__ == '__main__':
    for mode,width in [('portrait',56),('landscape',96)]:
        subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity',
                                '--es','test_orientation',mode],check=True)
        s=wait(lambda s,l:s['cols']==width and len(statuses(l))>=2 and len(l[0])==width and 'DEMO' in l[0])
        time.sleep(.7)
        lines=read()
        assert all('[Play]' not in line and '[Stop]' not in line for line in lines)
        for expanded in (False,True):
            if expanded:
                tap(s,5,s['rows']-1)
                s=wait(lambda t,l:any('[-] Events' in r for r in l) and t['aliasFontBottom']<s['aliasFontBottom'])
            time.sleep(.4)
            s=wait(lambda t,l:t["aliasFontTop"]==next((i for i,r in enumerate(l) if "TG / ALIAS" in r),-1) and (("[-] Events" in "".join(l))==expanded))
            before=statuses(read())
            first=s['aliasFontTop']+1
            height=(s['aliasFontBottom']-first)/len(before)
            assert height>=1
            assert abs(s['aliasRowHeight']/s['ch']-height)<.001
            scale=s['dashboardTextSize']/s['baseTextSize']
            assert abs(scale-min(1.28,s['callRowHeight']/s['ch'],height))<.001
            if not expanded:
                assert abs(scale-(1.28 if mode=='portrait' else 1))<.001
            print('table scale',mode,expanded,round(scale,3),flush=True)
            for i in (len(before)-1,len(before)//2,0):
                for x in (width-11,width-5):
                    previous=statuses(read())
                    tap(s,x,first+(i+.5)*height-.5)
                    wait(lambda t,l:len(statuses(l))==len(before) and statuses(l)[i]!=previous[i])
                    after=statuses(read())
                    assert after[:i]+after[i+1:]==before[:i]+before[i+1:]
                    assert {previous[i],after[i]}=={'[Muted]','[Unmuted]'}
                assert statuses(read())==before
            print('PASS',mode,'expanded',expanded,'alias height',height,'first/middle/last',flush=True)
        tap(s,5,next(i for i,r in enumerate(read()) if '[-] Events' in r))
        s=wait(lambda t,l:'[+] Events' in l[-1])
        lines=read()
        y=next(i for i,line in enumerate(lines[:3]) if ' Volume ' in line)
        initial=' M ' in lines[y]
        for muted in (not initial,initial):
            tap(s,6,y)
            wait(lambda s,l:(' M ' in l[y])==muted)
        print('PASS',mode,'scaled status rows, neighbors unchanged, global mute',flush=True)
