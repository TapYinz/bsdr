"""Check Demo visibility and isolation in the offline Android preview."""
from device_single import rotate,inp,menu
from device_alias_mute import android,package,home,read,tap,wait
import subprocess,time

def click(label):
    s=wait(lambda t,l:len(l)==t['rows'] and any(label in line for line in l))
    for i,line in enumerate(read()):
        if label in line:
            tap(s,line.index(label)+len(label)//2,i)
            return
    raise AssertionError(label)

def open_sites():
    s=wait(lambda t,l:'2 Now Playing' in l[t['lowerPanelRow']])
    header=read()[s['lowerPanelRow']]
    assert ' Sites ' in header and ' Profiles ' not in header
    tap(s,header.index(' Sites ')+3,s['lowerPanelRow'])
    return wait(lambda t,l:'2 Sites' in l[t['lowerPanelRow']] and t['profileField']==-2
                and any(' Profiles ' in line for line in l))

def open_profiles():
    s=wait(lambda t,l:len(l)==t['rows'] and any(label in l[t['lowerPanelRow']] for label in ('2 Now Playing','2 Sites')))
    if '2 Now Playing' in read()[s['lowerPanelRow']]:
        open_sites()
    click(' Profiles ')
    wait(lambda t,l:t['profileField']==-3 and '2 Profiles' in l[t['lowerPanelRow']])

def profile(label):
    s=wait(lambda t,l:t['profileField']==-3 and any(line.startswith('│>') for line in l))
    lines=read()
    source=next(i for i,line in enumerate(lines) if line.startswith('│>'))
    target=next(i for i,line in enumerate(lines) if label in line)
    for i in range(abs(source-target)):inp('keyevent','20' if target>source else '19')
    wait(lambda t,l:any(line.startswith('│>') and label in line for line in l))
    tap(s,5,s['lowerPanelRow'])

def toggle(on):
    click('Show Demo profile')
    wait(lambda t,l:any('Show Demo profile' in r and ('[On]' if on else '[Off]') in r for r in l))

def restart():
    subprocess.run(android+['/system/bin/am','force-stop',package],check=True)
    subprocess.run(android+['/system/bin/am','start','-W','-n',package+'/org.tapyinz.bsdr.MainActivity','--ez','test_capture','true','--ez','core_selftest','true','--es','test_orientation','landscape'],check=True)
    time.sleep(1)

def dashboard(demo):
    return wait(lambda t,l:len(l)==t['rows'] and 'Now Playing' in l[t['lowerPanelRow']] and
        any(('DEMO /' if demo else 'IDLE /') in r for r in l[:5]) and
        any('North Dispatch' in r for r in l)==demo)

if __name__=='__main__':
    s=rotate('portrait')
    dashboard(False)
    tile=menu(s)
    print('PASS no Demo input',tile['menuItems'],flush=True)
    tap(tile,4,tile['lowerPanelRow']+1)
    wait(lambda t,l:not t['inputMenu'])
    click('⚙')
    if any('Show Demo profile' in r and '[Off]' in r for r in read()):toggle(True)
    click(' Close ')
    open_profiles()
    profile('Demo / simulated')
    dashboard(True)
    print('PASS Demo simulated traffic',flush=True)
    open_profiles()
    profile('PSERN')
    wait(lambda t,l:any('Profile: PSERN' in r for r in l))
    inp('keyevent','4')
    wait(lambda t,l:t['profileField']==-3)
    inp('keyevent','4')
    dashboard(False)
    saved=home/'config/bsdr/settings.tsv'
    assert 'Profile\tPSERN' in saved.read_text()
    before=saved.read_bytes()
    open_profiles()
    profile('Demo / simulated')
    dashboard(True)
    click('⚙')
    toggle(False)
    click(' Close ')
    dashboard(False)
    assert saved.read_bytes()==before
    print('PASS restore RF settings on hide',flush=True)
    restart()
    dashboard(False)
    open_profiles()
    wait(lambda t,l:any('│> PSERN' in r for r in l))
    assert not any('Demo' in r for r in read())
    inp('keyevent','4')
    dashboard(False)
    click('⚙')
    toggle(True)
    click(' Close ')
    open_profiles()
    profile('Demo / simulated')
    dashboard(True)
    print('PASS hidden after restart, restored in landscape',flush=True)
