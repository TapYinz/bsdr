"""Run in an isolated Demo preview with test_capture enabled."""
from device_alias_mute import android, package, read, tap, wait
import subprocess
import time

def rotate(mode):
    subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity',
                            '--es','test_orientation',mode],check=True)
    width=96 if mode=='landscape' else 56
    wait(lambda s,l:s['cols']==width and len(l)==s['rows'] and len(l[0])==width)
    time.sleep(.7)  # Allow Android to finish rotating the touch surface.

def click(label):
    state=wait(lambda s,l:any(label in line for line in l))
    for y,line in enumerate(read()):
        if label in line:
            tap(state,line.index(label)+len(label)//2,y)
            return
    raise AssertionError(label)

def check_picker(landscape):
    s=wait(lambda s,l:s['profileField']==-3 and not s['profileInPanel1']
           and '2 Profiles' in l[s['lowerPanelRow']])
    height=max(5,(s['rows']-1)//4)+int(landscape)
    assert s['spectrumPanelRows']==height and s['lowerPanelRow']==height+int(not landscape)
    assert 'Input / DEMO' in read()[0] and s['aliasFontBottom']==0
    wait(lambda t,l:t['spectrumFrames']>s['spectrumFrames'] and t['spectrumPoints']==512)
    assert any('+ New profile' in row for row in read())

def check_swipes():
    density=subprocess.check_output(android+['/system/bin/wm','density'],text=True)
    distance=round(44*int(density.split()[-1])/160)
    def selected(lines):
        return next(i for i,line in enumerate(lines) if line.startswith('│>'))
    s=wait(lambda s,l:s['profileField']==-3 and any(line.startswith('│>') for line in l))
    initial=selected(read())
    x=round(s['screenX']+s['originX']+s['cols']*s['cw']/2)
    y=round(s['screenY']+(initial+.5)*s['ch'])
    for start,end,expected in [(y,y+distance,initial+1),(y+distance,y,initial)]:
        activities=subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
        assert any('topResumedActivity=' in line and package+'/' in line for line in activities.splitlines())
        subprocess.run(android+['/system/bin/cmd','input','swipe',str(x),str(start),str(x),str(end),'260'],check=True)
        wait(lambda t,l:t['profileField']==-3 and any(line.startswith('│>') for line in l)
             and selected(l)==expected)
    print('PASS swipe down moves highlight down, up moves it back',s['cols'],flush=True)

def check_sites():
    s=wait(lambda t,l:t['profileField']==-2 and not t['profileInPanel1']
           and '2 Profiles' in l[t['lowerPanelRow']]
           and 'Profile: Demo Regional Dispatch' in l[t['lowerPanelRow']+1])
    assert 'Input / DEMO' in read()[0] and s['aliasFontBottom']==0
    wait(lambda t,l:t['spectrumFrames']>s['spectrumFrames'] and t['spectrumPoints']==512)

def dashboard():
    wait(lambda s,l:s['profileField']==-2 and 'Now Playing' in l[s['lowerPanelRow']]
         and 'Input / DEMO' in l[0] and s['aliasFontBottom']>0)

rotate('landscape')
dashboard()
click(' Profiles ')
check_picker(True)
check_swipes()
rotate('portrait')
check_picker(False)
check_swipes()
rotate('landscape')
check_picker(True)
click(' Close ')
dashboard()
click(' Profiles ')
check_picker(True)
def highlight(label):
    lines=read()
    current=next(i for i,line in enumerate(lines) if line.startswith('│>'))
    target=next(i for i,line in enumerate(lines) if label in line)
    for _ in range(abs(target-current)):
        wait(lambda t,l:t['profileField']==-3)
        subprocess.run(android+['/system/bin/cmd','input','keyevent','20' if target>current else '19'],check=True)
    wait(lambda t,l:any(line.startswith('│>') and label in line for line in l))

highlight('Talkgroups / choose what to hear')
click('+ New profile')
dashboard()
rotate('portrait')
click(' Profiles ')
check_picker(False)
click(' Close ')
dashboard()
print('PASS landscape lower picker, live graph, rotation both ways, Close, Talkgroups, portrait lower picker')

for orientation in ('portrait','landscape'):
    rotate(orientation)
    dashboard()
    click(' Profiles ')
    check_picker(orientation=='landscape')
    highlight('Demo Regional Dispatch')
    click('+ New profile')
    check_sites()
    click('Harbor')
    wait(lambda t,l:any(row.startswith('│>') and 'Harbor' in row for row in l[t['lowerPanelRow']:]))
    click(' ? Info ')
    wait(lambda t,l:' Esc Back ' in l[t['lowerPanelRow']] and 'Input / DEMO' in l[0])
    click(' Esc Back ')
    check_sites()
    print('PASS',orientation,'panel 2 site selection and Info',flush=True)
    assert not any(' Select ' in row and ' Close ' in row for row in read())
    click(' Close ')
    dashboard()
    click(' Profiles ')
    wait(lambda s,l:any('Demo Regional Dispatch  [selected]' in row for row in l))
    click('─ Select ─')
    check_sites()
    click(' Close ')
    dashboard()
    print('PASS',orientation,'tap profile and confirm highlighted selection',flush=True)
    for target in ('blank','header','footer'):
        click(' Profiles ')
        check_picker(orientation=='landscape')
        s=wait(lambda s,l:any(row.startswith('│> Demo Regional Dispatch') for row in l))
        top=s['lowerPanelRow']
        lines=read()
        bottom=next(i for i,line in enumerate(lines) if ' Close ' in line)
        if target=='blank':
            y=next(i for i in range(top+1,bottom) if not lines[i][1:-1].strip())
        else:
            y=top if target=='header' else bottom
        tap(s,s['cols']//3,y)
        check_sites()
        click(' Close ')
        dashboard()
        print('PASS',orientation,'confirm on',target,flush=True)
