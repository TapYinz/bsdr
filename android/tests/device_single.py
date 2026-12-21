"""Exercise only the isolated offline preview with test_capture enabled."""
from device_alias_mute import android,package,read,tap,wait
import subprocess,time,sys
def rotate(mode):
    subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity','--es','test_orientation',mode],check=True)
    time.sleep(1)
    return wait(lambda t,l:t['cols']==(56 if mode=='portrait' else 96) and len(l)==t['rows'] and 'Input / None' in l[0])
def inp(*args):
    active=subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
    assert any('topResumedActivity=' in r and package+'/' in r for r in active.splitlines())
    subprocess.run(android+['/system/bin/cmd','input',*map(str,args)],check=True)
def point(s,x,y):
    return round(x+s['screenX']),round(y+s['screenY'])
def press(name):
    s=wait(lambda s,l:name in s['dialControls'])
    inp('tap',*point(s,*s['dialControls'][name]))
def menu(s):
    tap(s,11,0)
    state=wait(lambda t,l:t['inputMenu'] and len(t['tiles'])>1)
    assert not any(label.startswith(('Refresh','Cancel','Demo')) for label in state['menuItems'])
    assert all(abs(r-l-b+t)<1 for l,t,r,b in state['tiles'])
    return state
def tile(s,i):
    l,t,r,b=s['tiles'][i-s['menuScroll']]
    assert abs((r-l)-(b-t))<1
    inp('tap',*point(s,(r+l)/2,(t+b)/2))
def ready(mode):
    return wait(lambda t,l:t['singleMode']==mode and 'plus' in t['dialControls'] and any(('%.6f'%(t['tuneHz']/1e6))+' MHz' in line for line in l))
if __name__=='__main__':
    s=rotate('portrait')
    if not s['singleMode']:
        s=s if s['inputMenu'] else menu(s)
        inp('keyevent','22')
        wait(lambda t,l:t['menuSelected']==1)
        tap(s,4,s['lowerPanelRow']+1)
        wait(lambda t,l:not t['inputMenu'] and t['singleMode']==0)
        s=menu(s)
        print('PASS outside dismissal and reopen')
        print(s['menuItems'],s['tiles'])
        if 'menu' in sys.argv:sys.exit()
        tile(s,1)
        time.sleep(1)
    s=wait(lambda s,l:s['singleMode']!=0)
    s=ready(s['singleMode'])
    print('PASS single mode',s['singleMode'],s['tuneHz'])
    if 'show' in sys.argv:sys.exit()
    for orientation in ['portrait','landscape']:
        s=rotate(orientation)
        for m in [1,2,3,1]:
            if m!=s['singleMode']:
                press('mode'+str(m));time.sleep(.9)
            s=ready(m)
            prior=s['tuneHz']
            press('plus')
            wait(lambda t,l:t['tuneHz']>prior)
            press('minus')
            wait(lambda t,l:t['tuneHz']==prior)
            s=ready(m)
            print('PASS',orientation,m,prior,flush=True)
        x,y=point(s,*s['dialControls']['digit5'])
        inp('swipe',x,y,x,y-100,300)
        wait(lambda t,l:t['tuneHz']>prior)
        print('PASS wheel swipe',flush=True)
    press('mode0')
    wait(lambda t,l:t['singleMode']==0 and any('Now Playing' in line for line in l))
    print('PASS return to Trunk')
