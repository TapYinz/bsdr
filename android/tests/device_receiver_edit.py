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
assert screen().splitlines()[0].index(' Input /')>=8
inp('keyevent',111);wait(lambda s:'EDIT ' not in screen().splitlines()[-1])
original={k:value(k) for k in ['Gain','Squelch']}
taptext(' Input /');wait(lambda s:s['inputMenu']);shot('bsdr-input8');assert state()['menuTitle']=='Select input' and not state()['oskVisible'];inp('keyevent',20);inp('keyevent',20);inp('keyevent',66);wait(lambda s:not s['inputMenu']);checks.append('Separate Input button opens themed in-panel picker; arrows/Enter Cancel')
for label,mode,new in [('Gain',7,'31'),('Squelch',8,'-67')]:
 taptext(label+':');wait(lambda s:s['profileField']==mode and s['oskVisible']);shot('bsdr-numeric8')
 for c in new:key(c)
 assert value(label)==new,(label,screen())
 inp('text','abc');assert value(label)==new
 # Tapping another setting must not replace the one active editor.
 taptext(('Squelch' if label=='Gain' else 'Gain')+':');assert state()['profileField']==mode
 key('Enter');wait(lambda s:s['profileField']==-2 and not s['oskVisible']);assert value(label)==new
 checks.append(label+' OSK typed value, rejected letters, isolated editor, Enter applied')
 taptext(label+':');wait(lambda s:s['profileField']==mode and s['oskVisible']);key('9');key('Esc');wait(lambda s:s['profileField']==-2);assert value(label)==new;checks.append(label+' Escape discards pending change')
 # Restore through same editor.
 taptext(label+':');wait(lambda s:s['profileField']==mode);inp('text',original[label]);key('Enter');wait(lambda s:s['profileField']==-2);assert value(label)==original[label]
c=evdev.ecodes;buttons=[getattr(c,'KEY_'+x) for x in 'ABCDEFGHIJKLMNOPQRSTUVWXYZ']+[c.KEY_SPACE,c.KEY_ENTER,c.KEY_BACKSPACE,c.KEY_LEFTSHIFT]
with evdev.UInput({c.EV_KEY:buttons},name='BSDR beta8 keyboard detection test',bustype=c.BUS_USB):
 wait(lambda s:s['hardwareKeyboard']);time.sleep(1.2)
 for label,mode,new in [('Gain',7,'32'),('Squelch',8,'-68')]:
  taptext(label+':');wait(lambda s:s['profileField']==mode and not s['oskVisible']);inp('text',new);inp('keyevent',66);wait(lambda s:s['profileField']==-2);assert value(label)==new
  taptext(label+':');wait(lambda s:s['profileField']==mode);inp('text',original[label]);inp('keyevent',66);wait(lambda s:s['profileField']==-2);assert value(label)==original[label]
 checks.append('Both receiver values editable with hardware keyboard; OSK stays hidden')
 taptext('Gain:');wait(lambda s:s['profileField']==7 and not s['oskVisible']);inp('text','33')
wait(lambda s:not s['hardwareKeyboard'] and s['profileField']==7 and s['oskVisible']);time.sleep(1.2);assert value('Gain')=='33';key('Esc');wait(lambda s:s['profileField']==-2);assert value('Gain')==original['Gain'];checks.append('Unplug restores numeric OSK preserving draft; Cancel restores original')
# Existing profile keyboard remains available.
inp('swipe',800,800,1800,800,300);wait(lambda s:'2 Profile Setup' in screen());split=(state()['rows']-1)//2
cell(12,split+1);wait(lambda s:s['profileField']==-3)
taptext('+ New profile');wait(lambda s:s['profileField']==0 and s['oskVisible']);key('a');assert '> a' in screen();key('Esc');wait(lambda s:s['profileField']==-2);checks.append('Profile keyboard still types and cancels')
assert {k:value(k) for k in original}==original
assert (home/'core-selftest.txt').read_text().strip()=='result=0'
report={'pass':True,'checks':checks,'restored_values':original,'state':state()};pathlib.Path('/root/Projects/bsdr-android/dist/input-edit-beta8.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
