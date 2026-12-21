"""Run in a fresh offline beta47 preview with the HD1901 pinch helper."""
from device_demo_profile import click, dashboard, restart
from device_single import inp, rotate, wait, read
import os, subprocess, time

def settings(state):
    wait(lambda t,l:any('Text Size = ['+state+']' in line for line in l))
    rows=[i for i,line in enumerate(read()) if 'Show Demo profile' in line or 'Gain:' in line]
    assert len(rows)==2 and rows[1]-rows[0]==(4 if len(read()[0])==56 else 2), read()[:6]
    print('PASS spaced settings',state)

def pinch(before,after,expected):
    dashboard(False)
    subprocess.run(['bash',os.path.join(os.environ['BSDR_WORKSPACE'],'runpinch'),
                    '540','940',str(before),str(after)],check=True)
    time.sleep(.7)
    s=dashboard(False)
    assert abs(s['Now PlayingZoom']-expected)<.01,s['Now PlayingZoom']
    print('PASS pinch',expected)

rotate('portrait')
pinch(300,450,1.5)
click('⚙')
settings('Unlocked')
click('Text Size')
settings('Locked')
click(' Close ')
pinch(300,200,1.5)
restart()
dashboard(False)
click('⚙')
settings('Locked')
assert any("Limit:" in r for r in read())
settings('Locked')
click('Text Size')
settings('Unlocked')
click(' Close ')
rotate('portrait')
pinch(300,200,1)
