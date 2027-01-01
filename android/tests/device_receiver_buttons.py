"""Run on a fresh offline preview with test_capture. Record only simulated data."""
from device_demo_profile import dashboard,open_profiles,profile
from device_single import inp,rotate,point,wait
from device_alias_mute import android,package,tap
import pathlib,subprocess,sys,time

def capture(mode):
    if len(sys.argv)==1:return
    active=subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
    assert any('topResumedActivity=' in r and package+'/' in r for r in active.splitlines())
    with (pathlib.Path(sys.argv[1])/('header-'+mode+'.png')).open('wb') as out:
        subprocess.run(android+['/system/bin/screencap','-p'],stdout=out,check=True)

dashboard(False)
open_profiles()
profile('Demo / simulated')
dashboard(True)
for mode in ('portrait','landscape'):
    rotate(mode)
    s=dashboard(True)
    assert s['recRight']-s['recLeft']>=11.9*s['cw']
    assert s['recBottom']-s['recTop']>1.3*s['ch']
    tap(s,11,0)
    wait(lambda t,l:t['inputMenu'])
    inp('keyevent','4')
    wait(lambda t,l:not t['inputMenu'])
    time.sleep(.6)
    capture(mode)
    x,y=point(s,(s['recLeft']+s['recRight'])/2,(s['recTop']+s['recBottom'])/2)
    inp('tap',x,y)
    time.sleep(.7)
    assert not dashboard(True)['recording']
    inp('swipe',x,y,x,y,900)
    wait(lambda t,l:t['recording'])
    inp('tap',x,y)
    wait(lambda t,l:not t['recording'])
    print('PASS',mode,'Input, Rec tap ignored, hold starts and tap stops',flush=True)
