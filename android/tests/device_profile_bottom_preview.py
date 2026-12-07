import subprocess,time,json,pathlib,evdev
home=pathlib.Path('/proc/1/root/data/user/0/org.tapyinz.bsdr.preview/files');checks=[]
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
 assert any('topResumedActivity=' in l and 'org.tapyinz.bsdr.preview/' in l for l in a.splitlines())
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
wait(lambda s:s['windowFocus'] and not s['oskVisible']);assert 'Input / DEMO' in screen().splitlines()[0]
inp('swipe',800,800,1800,800,300);wait(lambda s:'2 Profile Setup' in screen());split=(state()['rows']-1)//2
cell(12,split+1);wait(lambda s:s['profileField']==-3);taptext('+ New profile');wait(lambda s:s['profileField']==0 and s['profileKeyboardBottom'])
for text in ['Temp','Network','Tower']:
 inp('text',text);key('Next')
wait(lambda s:s['profileField']==3);inp('text','854562500');key('Next');wait(lambda s:s['profileField']==3 and '24-1766 MHz' in screen())
s=state();assert s['profileKeyboardBottom'] and s['keyboardTop']>s['rows']*s['ch']/2
shot('bsdr-bottom-keyboard12');inp('text','854.5625');key('Next');wait(lambda s:s['profileField']==4)
# Cancel moved native border is visibly in row1; map must reach native lower border.
cell(104,1);wait(lambda s:s['profileField']==-2 and not s['oskVisible']);checks.append('Bottom profile OSK, frequency range rejection/correction and translated Cancel hit target')
c=evdev.ecodes
cell(12,split+1);wait(lambda s:s['profileField']==-3);taptext('+ New profile');wait(lambda s:s['profileField']==0);key('a')
with evdev.UInput({c.EV_KEY:[getattr(c,'KEY_'+letter) for letter in 'ABCDEFGHIJKLMNOPQRSTUVWXYZ']+[c.KEY_ENTER,c.KEY_SPACE]},name='BSDR bottom keyboard test',bustype=c.BUS_USB):
 wait(lambda s:s['hardwareKeyboard'] and not s['oskVisible'] and not s['profileKeyboardBottom']);assert '> a' in screen()
wait(lambda s:not s['hardwareKeyboard'] and s['profileKeyboardBottom']);time.sleep(1.2);assert '> a' in screen();key('Esc');wait(lambda s:s['profileField']==-2)
checks.append('Hardware keyboard hides OSK; unplug restores bottom OSK with draft intact')
taptext('Gain:');wait(lambda s:s['profileField']==7 and s['oskVisible']);s=state();assert not s['profileKeyboardBottom'] and s['keyboardTop']<s['rows']*s['ch']/2;key('Esc');wait(lambda s:s['profileField']==-2)
checks.append('Gain numeric OSK remains in spectrum')
pathlib.Path('/root/Projects/bsdr-android/dist/bottom-keyboard-beta12.json').write_text(json.dumps({'pass':True,'checks':checks,'state':state()},indent=2));print('PASS bottom OSK layout, range checks, Cancel target, hotplug, numeric OSK location')
