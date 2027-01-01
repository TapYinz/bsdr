"""Run on offline preview with the bundled PSERN profile."""
from device_demo_profile import open_profiles,click,profile,dashboard
from device_single import inp,rotate,wait,read

def picker():
    wait(lambda t,l:t['profileField']==-3 and '2 Profiles' in l[t['lowerPanelRow']])
    assert not any(' Select ' in r or ' Close ' in r for r in read() if r.startswith('╰'))

rotate('portrait')
dashboard(False)
open_profiles()
picker()
profile('PSERN')
wait(lambda t,l:any('SITES BY NAME' in r for r in l))
click('? Info')
wait(lambda t,l:not any('SITES BY NAME' in r for r in l))
inp('keyevent','4')
wait(lambda t,l:any('SITES BY NAME' in r for r in l))
inp('swipe',250,1100,850,1100,240)
picker()
inp('keyevent','4')
dashboard(False)
print('PASS Info, sites, swipe to picker, Android Back to dashboard')
