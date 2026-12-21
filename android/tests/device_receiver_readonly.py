"""Check that only the frequency control is read-only on the Android dashboard."""
from device_alias_mute import android,package,read,tap,wait
import time,subprocess
for mode,width in [('portrait',56),('landscape',96)]:
    subprocess.run(android+['/system/bin/am','start','-n',package+'/org.tapyinz.bsdr.MainActivity','--es','test_orientation',mode],check=True)
    s=wait(lambda t,l:t['cols']==width and len(l[0])==width and 'Input / None' in l[0] and 'Freq' in l[t['spectrumPanelRows']-1])
    time.sleep(.7)
    row=s['spectrumPanelRows']-1
    initial=read()[row]
    left=initial.index('Freq')
    right=width-initial.index('MHz')-3
    assert abs(left-right)<=1,initial
    print('PASS',mode,'centered frequency',left,right,flush=True)
    col=left+6
    tap(s,col,row)
    time.sleep(.3)
    assert read()[row]==initial and wait(lambda t,l:t['profileField']==-2 and not t['oskVisible'])
    x=round(s['screenX']+s['originX']+(col+.5)*s['cw'])
    y=round(s['screenY']+(row+.5)*s['ch'])
    def key(code):
        active=subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
        assert any('topResumedActivity=' in line and package+'/' in line for line in active.splitlines())
        subprocess.run(android+['/system/bin/cmd','input',*code],check=True)
    key(['swipe',str(x),str(y),str(x),str(y-150),'250'])
    key(['keyevent','34'])
    time.sleep(.3)
    assert read()[row]==initial and wait(lambda t,l:t['profileField']==-2 and not t['oskVisible'])
    assert initial.index('⚙')==width-5 and '⚙' not in read()[-1]
    assert ' Rec . ' in read()[0]
    tap(s,initial.index('⚙'),row)
    panel=s['lowerPanelRow']
    wait(lambda t,l:'2 Settings' in l[panel] and 'Gain:' in l[panel+3] and 'Squelch:' in ''.join(l[panel:]))
    for label,field in [('Gain:',7),('Squelch:',8)]:
        editrow=next(i for i,line in enumerate(read()) if label in line)
        tap(s,read()[editrow].index(label)+1,editrow)
        wait(lambda t,l:t['profileField']==field)
        key(['keyevent','111'])
        wait(lambda t,l:t['profileField']==-2 and label in l[editrow])
    tap(s,initial.index('⚙'),row)
    wait(lambda t,l:l[row]==initial and 'Now Playing' in l[panel])
    print('PASS',mode,'frequency tap, swipe, F ignored, Gain and Squelch edit and cancel',flush=True)
