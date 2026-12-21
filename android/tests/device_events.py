"""Verify the full-width Events footer and the panel 2 header on an isolated Demo preview."""
from device_alias_mute import android, package, read, tap, wait
import subprocess
import time

for mode,width in [('portrait',56),('landscape',96)]:
    subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity',
                            '--es','test_orientation',mode],check=True)
    s=wait(lambda s,l:s['cols']==width and len(l)==s['rows'] and '[+] Events' in l[-1] and 'DEMO' in l[0])
    time.sleep(.8)
    lines=read()
    header=lines[s['lowerPanelRow']]
    assert header.index('Profiles')-header.index('Now Playing')-len('Now Playing')>=3,header
    assert header.endswith('╮') and all(k in header for k in ('Flt:' if width==56 else 'Filter:', 'Sort:', 'Hold:')),header
    assert lines[-2].startswith('╰') and lines[-1][13:].strip()
    tap(s,width-6,len(lines)-1)
    s=wait(lambda t,l:any('[-] Events' in row for row in l[:-1]))
    lines=read()
    y=next(i for i,r in enumerate(lines) if '[-] Events' in r)
    assert lines[y-1].startswith('╰') and lines[y+1].strip()
    tap(s,5,y)
    wait(lambda t,l:'[+] Events' in l[-1])
    tap(s,header.index('Profiles')+3,s['lowerPanelRow'])
    wait(lambda t,l:t['profileField']==-3 and '2 Profiles' in l[t['lowerPanelRow']])
    lines=read()
    y=next(i for i,r in enumerate(lines) if ' Close ' in r)
    tap(s,lines[y].index(' Close ')+3,y)
    wait(lambda t,l:'[+] Events' in l[-1] and t['profileField']==-2)
    print('PASS',mode,'Events expands and collapses, Profiles opens panel 2',flush=True)
