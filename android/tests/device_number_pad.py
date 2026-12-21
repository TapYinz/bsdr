"""Run in Demo preview with test_capture and test_keyboard enabled."""
from device_alias_mute import android, package, read, tap, wait
import pathlib, re, subprocess, sys, time

def press(s,label):
    box=next(k for k in s['keys'] if k['label']==label)
    tap(s,((box['left']+box['right'])/2-s['originX'])/s['cw']-.5,
        (box['top']+box['bottom'])/2/s['ch']-.5)
    time.sleep(.14)

def open_pad(width):
    s=wait(lambda s,l:s['cols']==width and len(l[0])==width and 'DEMO' in l[0] and s['profileField']==-2)
    y=next(i for i,line in enumerate(read()) if 'Gain:' in line)
    tap(s,read()[y].index('Gain:')+2,y)
    return wait(lambda s,l:s['profileField']==7 and s['oskVisible'] and len(s['keys'])==17)

for mode,width,value in [('portrait',56,'31'),('landscape',96,'32')]:
    subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity',
                            '--es','test_orientation',mode],check=True)
    time.sleep(.8)
    s=open_pad(width)
    bottom=sorted([k for k in s['keys'] if abs(k['bottom']-s['keyboardBottom'])<5],key=lambda k:k['left'])
    assert [k['label'] for k in bottom]==['Left','Bksp','Enter','Right']
    assert abs(bottom[0]['left']-min(k['left'] for k in s['keys']))<1
    assert abs(bottom[-1]['right']-max(k['right'] for k in s['keys']))<1
    if len(sys.argv)>1:
        time.sleep(.3)
        with (pathlib.Path(sys.argv[1])/('pad-'+mode+'.png')).open('wb') as picture:
            subprocess.run(android+['/system/bin/screencap','-p'],stdout=picture,check=True)
    for key in ['2','3','Left','Bksp','Right',value[-1],'Enter']:
        press(s,key)
    wait(lambda t,l:t['profileField']==-2 and re.search(r'Gain:\s*'+value+r'\b',' '.join(l)))
    s=open_pad(width)
    press(s,'Esc')
    wait(lambda t,l:t['profileField']==-2 and not t['oskVisible'])
    print('PASS',mode,'bottom row, cursor movement, delete, commit',value,'and cancel',flush=True)
