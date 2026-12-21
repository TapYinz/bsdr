"""Run against a focused offline BSDR preview with test_capture."""
from device_alias_mute import android,package,read,tap,wait
import subprocess,time
def rotate(mode,width):
    subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity','--es','test_orientation',mode],check=True)
    s=wait(lambda s,l:s['cols']==width and len(l[0])==width and 'Input / None' in l[0])
    time.sleep(.7)
    header=read()[0]
    left=header.index(' Input /')
    end=header.index('─',left)
    assert left==8 and end-left==(14 if width==56 else 19)
    assert header.index('⚙')==width-7
    tap(s,end-1,0)
    wait(lambda t,l:t['inputMenu'])
    tap(s,5,s['lowerPanelRow']+1)
    wait(lambda t,l:not t['inputMenu'])
    print('PASS',mode,'fixed Input right edge and gear position',flush=True)
    return s
def swipe(s,dy):
    assert wait(lambda t,l:t['cols']==s['cols'])['windowFocus']
    x=round(s['screenX']+s['originX']+10*s['cw'])
    y=round(s['screenY']+s['ch']*3.5)
    subprocess.run(android+['/system/bin/cmd','input','swipe',str(x),str(y),str(x),str(y+dy),'220'],check=True)
s=rotate('landscape',96)
tap(s,read()[0].index('⚙'),0)
def arrows(lines):
    return ''.join(c for line in lines[:s['spectrumPanelRows']] for c in line if c in '▲▼')
wait(lambda t,l:'Settings' in l[0] and arrows(l)=='▼')
density=int(subprocess.check_output(android+['/system/bin/wm','density'],text=True).split()[-1])
for direction,expected in [(-1,'▲▼')]*4+[(-1,'▲')]+[(1,'▲▼')]*4+[(1,'▼')]:
    swipe(s,direction*round(44*density/160))
    wait(lambda t,l:arrows(l)==expected)
print('PASS Settings top/middle/bottom and reverse',flush=True)
tap(s,read()[0].index(' Close ')+3,0)
wait(lambda t,l:'Input /' in l[0])
tap(s,read()[0].index('Input /')+3,0)
s=wait(lambda t,l:t['inputMenu'] and t['menuVisible']>0)
if len(s['menuItems'])>s['menuVisible']:
    swipe(s,round((len(s['menuItems'])-.7)*s['ch']))
    wait(lambda t,l:t['menuScroll']>0 and t['menuScroll']+t['menuVisible']==len(t['menuItems']))
    print('PASS Input overflow and last entry',flush=True)
    tap(s,5,s['lowerPanelRow']+1)
else:
    tap(s,5,s['lowerPanelRow']+1)
wait(lambda t,l:not t['inputMenu'])
s=rotate('portrait',56)
tap(s,read()[0].index('⚙'),0)
wait(lambda t,l:' Close ' in l[0] and not arrows(l))
print('PASS no arrows when all Settings fit',flush=True)
tap(s,read()[0].index(' Close ')+3,0)
