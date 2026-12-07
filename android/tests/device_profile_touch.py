"""Rooted 7T Demo-only profile keyboard/hotplug check; emits no hardware keys."""
import subprocess,time,json,pathlib,hashlib,evdev
home=pathlib.Path('/proc/1/root/data/user/0/org.tapyinz.bsdr/files');results=[]
def state():
 for _ in range(30):
  try:return json.loads((home/'ui-state.json').read_text())
  except (ValueError,FileNotFoundError):time.sleep(.05)
 raise RuntimeError('UI state unavailable')
def screen():return (home/'screen.txt').read_text()
def wait(test):
 deadline=time.time()+5
 while time.time()<deadline:
  s=state()
  if test(s):return s
  time.sleep(.1)
 raise AssertionError(state())
def inp(*args):
 activity=subprocess.check_output(['chroot','/proc/1/root','/system/bin/dumpsys','activity','activities'],text=True)
 assert any('topResumedActivity=' in line and 'org.tapyinz.bsdr/' in line for line in activity.splitlines()),'BSDR lost foreground'
 subprocess.run(['chroot','/proc/1/root','/system/bin/cmd','input',*map(str,args)],check=True);time.sleep(.65)
def cell(col,row):
 s=state();inp('tap',s.get('screenX',68)+s['originX']+(col+.5)*s['cw'],s.get('screenY',0)+(row+.5)*s['ch'])
def rowContaining(text):
 matches=[i for i,line in enumerate(screen().splitlines()) if text in line];assert matches,(text,screen());return matches[0]
def key(label):
 s=wait(lambda s:s['oskVisible'] and any(k['label']==label for k in s['keys']));k=next(k for k in s['keys'] if k['label']==label);inp('tap',s.get('screenX',68)+(k['left']+k['right'])/2,s.get('screenY',0)+(k['top']+k['bottom'])/2)
def screenshot(name):subprocess.run(['chroot','/proc/1/root','/system/bin/screencap','-p','/data/local/tmp/'+name+'.png'],check=True)
def hashes():return {str(p.relative_to(home)):hashlib.sha256(p.read_bytes()).hexdigest() for p in home.rglob('*.ini')}
assert "Input / DEMO" in screen().splitlines()[0] and time.time()-(home/"screen.txt").stat().st_mtime<3,"Run only in a fresh visible Demo with test_capture=true"
before=hashes();assert not state()['oskVisible']
inp('swipe',800,800,1800,800,300);assert '2 Profile Setup' in screen();split=(state()['rows']-1)//2
cell(12,split+1);wait(lambda s:s['profileField']==-3 and not s['oskVisible']);cell(8,rowContaining('+ New profile'));wait(lambda s:s['profileField']==0 and s['oskVisible'] and len(s['keys'])>0)
screenshot('bsdr-profile-keyboard7');key('a');assert '> a' in screen();results.append('Profile keyboard types into selected field')
codes=evdev.ecodes;buttons=[getattr(codes,'KEY_'+c) for c in 'ABCDEFGHIJKLMNOPQRSTUVWXYZ']+[codes.KEY_SPACE,codes.KEY_ENTER,codes.KEY_BACKSPACE,codes.KEY_LEFTSHIFT]
with evdev.UInput({codes.EV_KEY:buttons},name='BSDR keyboard detection test',bustype=codes.BUS_USB):
 wait(lambda s:s['hardwareKeyboard'] and not s['oskVisible'] and s['profileField']==0);assert '> a' in screen();screenshot('bsdr-profile-hardware7');results.append('Hardware keyboard detection hides OSK without losing draft')
wait(lambda s:not s['hardwareKeyboard'] and s['oskVisible'] and s['profileField']==0);assert '> a' in screen();results.append('Unplug restores keyboard with draft intact');time.sleep(1.3)
for field in [1,2,3]:
 key('Next');wait(lambda s:s['profileField']==field and s['oskVisible'])
 if field<3:key('a')
tick=state()['tickRequests']
for label in ['8','5','1','.','3','7','5',',','Space','8','5','2']:key(label)
assert '> 851.375, 852' in screen(),screen();wait(lambda s:s['tickRequests']>tick)
value=screen().splitlines()[split+4];tick=state()['tickRequests'];key('@');assert screen().splitlines()[split+4]==value and state()['tickRequests']==tick
key('Bksp');assert '> 851.375, 85' in screen();results.append('Numeric profile input, numeric haptics, invalid symbol rejection and backspace work')
key('Esc');wait(lambda s:s['profileField']==-2 and not s['oskVisible']);assert hashes()==before;results.append('Cancel discards draft without profile file changes')
cell(12,split+1);wait(lambda s:s['profileField']==-3);cell(8,rowContaining('Demo Regional Dispatch'));wait(lambda s:s['profileField']==-2)
cell(25,split);wait(lambda s:s['profileField']==-1 and not s['oskVisible']);cell(8,rowContaining('Harbor'));wait(lambda s:s['profileField']==0 and s['oskVisible']);key('Prev');wait(lambda s:s['profileField']==-1 and not s['oskVisible']);cell(104,split);wait(lambda s:s['profileField']==-2 and not s['oskVisible']);results.append('Border Edit, site selection, Prev and Cancel accessible without bottom keys')
header=screen().splitlines()[0];cell(header.index(' Settings ')+4,0);assert 'Settings' in screen().splitlines()[0];cell(15,4);assert 'EDIT Calibration time' in screen() and not state()['oskVisible'];inp('keyevent',4);inp('keyevent',4);assert not state()['oskVisible'];results.append('Non-profile settings never show embedded keyboard')
assert hashes()==before;report={'pass':True,'checks':results,'state':state(),'profile_files_unchanged':True,'hardware_test':'Temporary uinput alphabetic USB keyboard, no keys emitted; removed automatically'}
pathlib.Path('/root/Projects/bsdr-android/dist/profile-keyboard-beta7.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
