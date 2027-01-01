"""Exercise the panel 2 header on a fresh test_capture, test_keyboard preview."""
from device_demo_profile import open_profiles,click,profile,dashboard
from device_single import rotate,read,tap,inp,wait

def header(*labels,field=-2):
    return wait(lambda s,l:len(l)==s['rows'] and s['profileField']==field
                and 'Input /' in l[0] and 'Freq' in l[s['spectrumPanelRows']-1]
                and all(word in l[s['lowerPanelRow']] for word in ('Now Playing',*labels)))

def swipe(label,dx,dy):
    s=header(label)
    r=s['lowerPanelRow']
    x=round(s['screenX']+s['originX']+(read()[r].index(label)+2)*s['cw'])
    y=round(s['screenY']+(r+.5)*s['ch'])
    inp('swipe',x,y,x+dx,y+dy,260)

def key(label):
    s=wait(lambda t,l:t['oskVisible'] and any(k['label']==label for k in t['keys']))
    k=next(k for k in s['keys'] if k['label']==label)
    inp('tap',round(s['screenX']+(k['left']+k['right'])/2),round(s['screenY']+(k['top']+k['bottom'])/2))

rotate('portrait')
dashboard(False)
open_profiles()
profile('Demo / simulated')
dashboard(True)
for orientation in ('portrait','landscape'):
    s=rotate(orientation)
    tag='Flt:' if orientation=='portrait' else 'Filter:'
    header('Sort:Name','Hold:Off',tag+'All')
    click('Sort:')
    header('Sort:Stat')
    swipe('Sort:',0,-160)
    header('Sort:Freq')
    swipe('Sort:',-190,0)
    header('Sort:Stat')
    swipe('Sort:',0,160)
    header('Sort:Name')
    click('Hold:')
    header('Hold:On')
    swipe('Hold:',-170,0)
    header('Hold:Off')
    print('PASS',orientation,'tap, vertical and horizontal swipe')
    click(tag)
    s=header(tag,field=0)
    assert s['keyboardTop']>s['lowerPanelRow']*s['ch']
    for letter in 'fire':key(letter)
    key('Enter')
    s=header(tag+'fi')
    assert 'Fire Dispatch' in read()[s['lowerPanelRow']+2]
    click(tag)
    header(tag,field=0)
    key('x')
    tap(s,6,2)
    header(tag+'fi')
    click(tag)
    header(tag,field=0)
    click('⚙')
    header(tag+'fi')
    click(tag)
    header(tag,field=0)
    key('Bksp')
    key('Enter')
    header(tag+'All')
    print('PASS',orientation,'inline filter, Enter, outside cancellation and clear')
