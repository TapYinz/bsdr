"""Offline test with the preview package and test_capture, no USB device."""
from device_demo_profile import open_profiles,click,profile,dashboard
from device_single import rotate,wait,read,tap,inp,menu,tile
from device_alias_mute import home
import time,json,wave

rotate('portrait')
s=dashboard(False)
assert 'Rec .' in read()[0] and '⚙' in read()[s['spectrumPanelRows']-1] and '⚙' not in read()[-1]
click('⚙')
wait(lambda t,l:'2 Settings' in ''.join(l))
click(' Close ')
open_profiles()
profile('Demo / simulated')
s=dashboard(True)
x=round(s['screenX']+(s['recLeft']+s['recRight'])/2)
y=round(s['screenY']+(s['recTop']+s['recBottom'])/2)
print('PASS controls',x,y)
inp('swipe',x,y,x,y,900)
wait(lambda t,l:t['recording'])
time.sleep(5)
click(' Rec . ')
s=wait(lambda t,l:not t['recording'])
folder=home/'state/bsdr/recordings'
file=max(folder.glob('*.bsdr'),key=lambda f:f.stat().st_mtime)
frames=[json.loads(line) for line in file.read_text().splitlines()]
with wave.open(str(file.with_suffix('.wav'))) as audio:
    assert audio.getframerate()==48000 and audio.getnchannels()==1
    duration=audio.getnframes()/48
    assert 5000<=duration<11000 and not any(audio.readframes(audio.getnframes()))
assert frames[0]['audio']==file.with_suffix('.wav').name
assert frames[1]['ms']==0 and len(frames)>2 and frames[-1]['ms']<=duration
assert frames[1]['calls']!=frames[-1]['calls'] and frames[1]['events']!=frames[-1]['events']
print('PASS silent Demo WAV and synced call/event changes',len(frames),duration)
tiles=menu(s)
assert tiles['menuItems'][0]=='Playback'
tile(tiles,0)
