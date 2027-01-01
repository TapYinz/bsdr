"""Run on an offline preview with test_capture and the bundled PSERN profile."""
from device_demo_profile import open_profiles,click,profile
from device_single import rotate,tap,wait,read,inp

def row(lines,text):
    return next(i for i,line in enumerate(lines) if text in line)

def check(mode):
    open_profiles()
    profile("PSERN")
    s=wait(lambda t,l:len(l)==t['rows'] and 'CONTROL / MHz' in ''.join(l))
    lines=read()
    header=lines[row(lines,'2 Sites')]
    assert header.index(' Profiles ') < header.index('Edit') and '? Info' not in header
    assert lines[row(lines,'? Info')].startswith('╰')
    heading=row(lines,'SITES BY NAME')
    control=row(lines,'CONTROL / MHz')
    last=row(lines,'South King')
    candidates=row(lines,'Control candidates:')
    if mode=='portrait':
        assert control>last and lines[heading].index('SITES')==lines[control].index('CONTROL')
        assert control<row(lines,'Control:')<candidates
        target=s['cols']-5
    else:
        assert heading==control and lines[control].index('CONTROL')>s['cols']//3
        target=5
    selected=next(i for i,line in enumerate(lines) if line.startswith('│>'))
    for _ in range(last-selected):inp('keyevent','20')
    expected=('851.4625','851.8125','852.8125','853.1750')
    wait(lambda t,l:any(r.startswith('│>') and 'South King' in r for r in l)
         and all(freq in ' '.join(l[candidates+1:]) for freq in expected))
    if mode=='portrait':
        inp('keyevent','19')
        wait(lambda t,l:any(r.startswith('│>') and 'Northeast King' in r for r in l))
    tap(s,target,last)
    wait(lambda t,l:'2 Now Playing' in l[t['lowerPanelRow']])
    print('PASS',mode,'candidate preview and site tap to Now Playing',flush=True)

for mode in ('portrait','landscape'):
    rotate(mode)
    check(mode)
