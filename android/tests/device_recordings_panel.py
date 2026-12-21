"""Run on offline test_capture preview with multiple Demo recordings."""
from device_single import inp,rotate,wait,menu,tile,point
import time

def recordings():
    return wait(lambda s,l:s.get('panelTitle')=='Recordings' and s['panelPitch']>0)

s=rotate('landscape')
tile(menu(s),0)
s=recordings()
assert s['panelCount']>=8
x=s['originX']+s['cw']*12
top=s['panelStart']
pitch=s['panelPitch']
inp('swipe',*point(s,x,top+3.5*pitch),*point(s,x,top+.5*pitch),300)
s=wait(lambda t,l:t.get('panelFirst',0)>0)
first=s['panelFirst']
inp('tap',*point(s,x,top+1.5*pitch))
wait(lambda t,l:t.get('replayOpen'))
time.sleep(.7)
inp('keyevent',66)
time.sleep(.6)
rotate('portrait')
wait(lambda t,l:t.get('replayOpen'))
inp('keyevent',4)
assert recordings()['panelIndex']==first+1
print('PASS recording scroll, direct tap, replay, rotation and Back to selection')
inp('keyevent',66)
wait(lambda t,l:t.get('replayOpen'))
inp('tap',500,220)
recordings()
inp('swipe',180,1200,900,1200,250)
wait(lambda t,l:not t.get('replayOpen') and not t.get('panelTitle'))
print('PASS Enter, outside dismissal and back swipe')
