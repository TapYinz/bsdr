import subprocess,time,json,pathlib,evdev
home=pathlib.Path('/proc/1/root/data/user/0/org.tapyinz.bsdr/files');checks=[]
def state():
 for _ in range(30):
  try:return json.loads((home/'ui-state.json').read_text())
  except (ValueError,FileNotFoundError):time.sleep(.05)
 raise RuntimeError('state unavailable')
def screen():return (home/'screen.txt').read_text()
def wait(test):
 end=time.time()+6
 while time.time()<end:
  s=state()
  if test(s):return s
  time.sleep(.12)
 raise AssertionError((state(),screen()))
def inp(*args):
 a=subprocess.check_output(['chroot','/proc/1/root','/system/bin/dumpsys','activity','activities'],text=True)
 assert any('topResumedActivity=' in l and 'org.tapyinz.bsdr/' in l for l in a.splitlines())
 subprocess.run(['chroot','/proc/1/root','/system/bin/cmd','input',*map(str,args)],check=True);time.sleep(.6)
def cell(c,r):
 s=state();inp('tap',s['screenX']+s['originX']+(c+.5)*s['cw'],s['screenY']+(r+.5)*s['ch'])
def taptext(label):
 for r,l in enumerate(screen().splitlines()):
  if label in l:cell(l.index(label)+2,r);return
 raise AssertionError((label,screen()))
def key(label):
 s=wait(lambda s:s['oskVisible'] and any(k['label']==label for k in s['keys']));k=next(k for k in s['keys'] if k['label']==label);inp('tap',s['screenX']+(k['left']+k['right'])/2,s['screenY']+(k['top']+k['bottom'])/2)
def value(label):
 for l in screen().splitlines():
  if label+':' in l:return l.split(label+':',1)[1].strip().split()[0]
 raise AssertionError(screen())
def shot(name):subprocess.run(['chroot','/proc/1/root','/system/bin/screencap','-p','/data/local/tmp/'+name+'.png'],check=True)
wait(lambda s:s['windowFocus'] and not s['oskVisible']);assert 'Input / DEMO' in screen().splitlines()[0] and time.time()-(home/'screen.txt').stat().st_mtime<3
inp('keyevent',111);wait(lambda s:'EDIT ' not in screen().splitlines()[-1])
original=value('Frequency')
taptext('Frequency:');wait(lambda s:s['profileField']==9 and s['oskVisible'])
for char in '854.1255':key(char)
assert value('Frequency')=='854.1255'
inp('text','abc');assert value('Frequency')=='854.1255'
key('Enter');wait(lambda s:s['profileField']==-2 and not s['oskVisible']);assert value('Frequency')=='854.1255'
checks.append('Frequency tap opens numeric OSK, decimal typing applies with Enter, letters rejected')
taptext('Frequency:');wait(lambda s:s['profileField']==9);key('9');key('Esc');wait(lambda s:s['profileField']==-2);assert value('Frequency')=='854.1255'
checks.append('Escape cancels pending frequency without applying')
c=evdev.ecodes
with evdev.UInput({c.EV_KEY:[getattr(c,"KEY_"+letter) for letter in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"]+[c.KEY_ENTER,c.KEY_SPACE]},name='BSDR beta9 keyboard test',bustype=c.BUS_USB):
 wait(lambda s:s['hardwareKeyboard']);time.sleep(1.2)
 taptext('Frequency:');wait(lambda s:s['profileField']==9 and not s['oskVisible']);inp('text',original);inp('keyevent',66);wait(lambda s:s['profileField']==-2);assert value('Frequency')==original
 taptext('Frequency:');wait(lambda s:s['profileField']==9 and not s['oskVisible']);inp('text','854.2')
wait(lambda s:not s['hardwareKeyboard'] and s['profileField']==9 and s['oskVisible']);time.sleep(1.2);assert value('Frequency')=='854.2';shot('bsdr-frequency9');key('Esc');wait(lambda s:s['profileField']==-2);assert value('Frequency')==original
checks.append('Hardware keyboard hides OSK, Enter works, unplug restores OSK and draft; original frequency restored')
assert (home/'core-selftest.txt').read_text().strip()=='result=0'
report={'pass':True,'checks':checks,'restored_frequency':original,'state':state()};pathlib.Path('/root/Projects/bsdr-android/dist/frequency-beta9.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
