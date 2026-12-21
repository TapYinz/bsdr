"""Check graph and controls on the 7T landscape Demo preview."""
from device_alias_mute import android, package, read, tap, wait
import subprocess

subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity',
                        '--es','test_orientation','landscape'],check=True)
s=wait(lambda s,l:s['cols']==96 and s['spectrumPoints']==512 and 'Now Playing' in l[s['lowerPanelRow']])
height=max(5,(s['rows']-1)//4)+1
assert s['lowerPanelRow']==s['spectrumPanelRows']==height
assert abs(s['spectrumTop']/s['ch']-2)<.01
assert abs(s['spectrumBottom']/s['ch']-(height-2))<.01
y=height-1
row=read()[y]
assert all(label in row for label in ['Frequency:', 'Gain:', 'Squelch:'])
assert 'Sample rate:' in read()[2] and 'FPS' in read()[1]
tap(s,row.index('Gain:')+2,y)
s=wait(lambda s,l:s['profileField']==7 and (s['oskVisible'] or s['hardwareKeyboard']))
assert s['lowerPanelRow']==height
if s['hardwareKeyboard']:
    activities=subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
    assert any('topResumedActivity=' in line and package+'/' in line for line in activities.splitlines())
    subprocess.run(android+['/system/bin/cmd','input','keyevent','111'],check=True)
else:
    esc=next(key for key in s['keys'] if key['label']=='Esc')
    tap(s,((esc['left']+esc['right'])/2-s['originX'])/s['cw']-.5,
        (esc['top']+esc['bottom'])/2/s['ch']-.5)
wait(lambda s,l:s['profileField']==-2 and not s['oskVisible'] and s['spectrumPoints']==512)
print('PASS landscape spectrum, axis, receiver labels and Gain tap/cancel, panel rows',height)
