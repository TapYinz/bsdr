"""Swipe a site and confirm from different parts of panel 2 on the offline preview."""
import subprocess
from device_alias_mute import android
from device_demo_profile import open_profiles,open_sites,profile,dashboard,click
from device_single import rotate,wait,read,inp,tap,point

step=round(44*int(subprocess.check_output(android+['/system/bin/wm','density'],text=True).split()[-1])/160)
sites=['Seattle-Eastside','Seattle Perimeter','Northeast King','South King']

def highlighted(lines):
    return next((i for i,name in enumerate(sites)
                 if any(line.startswith('│>') and name in line for line in lines)),None)

for mode in ['portrait','landscape']:
    rotate(mode)
    dashboard(False)
    open_profiles()
    profile('PSERN')
    for area in ('blank','details','different row','header'):
        s=wait(lambda t,l:'2 Sites' in l[t['lowerPanelRow']] and highlighted(l)!=None)
        current=highlighted(read())
        direction=1 if current<3 else -1
        expected=current+direction
        x,y=point(s,10*s['cw'],(s['lowerPanelRow']+5)*s['ch'])
        inp('swipe',x,y,x,y+direction*step,280)
        wait(lambda t,l:highlighted(l)==expected)
        lines=read()
        if area=='blank':
            col,row=s['cols']-4,s['rows']-4
            assert lines[row][col]==' '
        elif area=='details':
            row=next(i for i,line in enumerate(lines) if 'Control:' in line)
            col=lines[row].index('Control:')+2
        elif area=='different row':
            row=next(i for i,line in enumerate(lines) if sites[current] in line)
            col=5
        else:
            col,row=5,s['lowerPanelRow']
        tap(s,col,row)
        dashboard(False)
        open_sites()
        wait(lambda t,l:highlighted(l)==expected)
        print('PASS',mode,area,sites[expected],flush=True)
    click(' Profiles ')
    wait(lambda t,l:t['profileField']==-3)
    inp('keyevent','4')
    dashboard(False)
