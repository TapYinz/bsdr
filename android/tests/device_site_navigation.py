"""Exercise panel 2 navigation from a fresh offline preview with test_capture."""
from device_demo_profile import open_sites,click,profile,dashboard
from device_single import rotate,wait,read,inp,tap
import sys,subprocess,pathlib
from device_alias_mute import android,package

def capture(name):
    if len(sys.argv)==1:return
    active=subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
    assert any('topResumedActivity=' in r and package+'/' in r for r in active.splitlines())
    with (pathlib.Path(sys.argv[1])/(name+'.png')).open('wb') as f:
        subprocess.run(android+['/system/bin/screencap','-p'],stdout=f,check=True)

def picker():
    click(' Profiles ')
    wait(lambda t,l:t['profileField']==-3 and '2 Profiles' in l[t['lowerPanelRow']])

for mode in ('portrait','landscape'):
    rotate(mode)
    dashboard(False)
    capture('now-'+mode)
    open_sites()
    picker()
    profile('PSERN')
    s=wait(lambda t,l:'2 Sites' in l[t['lowerPanelRow']] and any('South King' in r for r in l))
    row=next(i for i,line in enumerate(read()) if 'South King' in line)
    selected=next(i for i,line in enumerate(read()) if line.startswith('│>'))
    for _ in range(row-selected):inp('keyevent','20')
    wait(lambda t,l:l[row].startswith('│>'))
    tap(s,4,row)
    dashboard(False)
    s=open_sites()
    wait(lambda t,l:any(r.startswith('│>') and 'South King' in r for r in l))
    lines=read()
    header=s['lowerPanelRow']
    footer=next(i for i in range(header+1,len(lines)) if lines[i].startswith('╰'))
    assert ' Profiles ' in lines[header]
    assert '? Info' in lines[footer] and ' Profiles ' not in lines[footer]
    capture('sites-'+mode)
    click('? Info')
    wait(lambda t,l:'Esc Back' in l[t['lowerPanelRow']])
    inp('keyevent','4')
    wait(lambda t,l:'2 Sites' in l[t['lowerPanelRow']])
    picker()
    wait(lambda t,l:any(r.startswith('│>') and 'PSERN' in r for r in l))
    inp('keyevent','4')
    dashboard(False)
    print('PASS',mode,'Now Playing -> Sites -> Profiles, saved site and selected profile, Back',flush=True)
