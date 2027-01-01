"""Test tap dismissal on the isolated offline preview, with test_keyboard enabled, starting in Trunk."""
from device_demo_profile import open_profiles,click,profile
from device_single import rotate,wait,read,tap,inp,menu,tile

def editing(mode):
    return wait(lambda t,l:t['profileField']==mode and (mode<0 or (t['oskVisible'] and len(t['keys'])>0)))

def settings():
    return wait(lambda t,l:'2 Settings' in l[t['lowerPanelRow']] and 'Gain:' in ''.join(l) and 'Input /' in l[0])

def check(orientation):
    rotate(orientation)
    click('⚙')
    s=settings()
    split=s['lowerPanelRow']
    before=read()[split+3]
    click('Gain:')
    s=editing(7)
    assert s['keyboardBottom']<=split*s['ch']+1
    tap(s,10,split+3)
    editing(7)
    key=next(k for k in s['keys'] if k['label']=='3')
    tap(s,((key['left']+key['right'])/2-s['originX'])/s['cw']-.5,(key['top']+key['bottom'])/2/s['ch']-.5)
    wait(lambda t,l:'Gain: 3' in l[split+3])
    click('Squelch:')
    editing(-2)
    assert read()[split+3]==before
    print('PASS',orientation,'panel 2, inside tap, keyboard, outside cancel')
    if not s['singleMode']:
        for name,mode in [('Name:',0),('Pause:',10)]:
            click(name)
            editing(mode)
            click(' Close ')
            editing(-2)
            settings()
        print('PASS text and choice, no click through')
    click(' Close ')
    wait(lambda t,l:'2 Settings' not in ''.join(l))

check('portrait')
check('landscape')
rotate('portrait')
open_profiles()
profile('+ New profile')
s=editing(0)
inp('text','abc')
wait(lambda t,l:'> abc' in ''.join(l))
tap(s,5,1)
wait(lambda t,l:not t['oskVisible'] and 'Tap the field to resume' in ''.join(l))
click('> abc')
editing(0)
click(' Cancel ')
editing(-3)
inp('keyevent','4')
editing(-2)
print('PASS profile draft retained')
s=rotate('portrait')
tile(menu(s),1)
wait(lambda t,l:t['singleMode']!=0)
check('portrait')
print('PASS single mode')
