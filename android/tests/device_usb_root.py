"""Fresh preview with attached RTL-SDR. Preview always exercises the non-root path."""
from device_single import rotate,wait,menu,tile,inp,point
from device_alias_mute import android
import time, subprocess

for orientation in ('portrait','landscape'):
    s=menu(rotate(orientation))
    labels=s['menuItems']
    assert all(x.startswith(('RTL-SDR / ','Unsupported / ')) for x in labels[2:])
    index=next(i for i,x in enumerate(labels) if x.startswith('RTL-SDR / '))
    assert index<len(s['tiles'])
    if orientation=='portrait':
        tile(s,index)
    else:
        left,top,right,bottom=s['tiles'][index]
        x,y=point(s,(left+right)/2,(top+bottom)/2)
        inp('swipe',x,y,x,y,1050)
    for attempt in range(20):
        time.sleep(.25)
        activities=subprocess.check_output(android+['/system/bin/dumpsys','activity','activities'],text=True)
        if any('topResumedActivity=' in line and 'UsbPermissionActivity' in line for line in activities.splitlines()):
            break
    else:
        raise AssertionError('USB permission dialog missing')
    subprocess.run(android+['/system/bin/cmd','input','keyevent','4'],check=True)
    wait(lambda t,l:not t['inputMenu'] and 'Input / None' in l[0])
    print('PASS',orientation,'single receiver tile, Android USB permission and cancel',flush=True)
