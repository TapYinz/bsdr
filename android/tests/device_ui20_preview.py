import pathlib,subprocess,json,time,re
home=pathlib.Path('/proc/1/root/data/user/0/org.tapyinz.bsdr.preview/files');checks=[]
def state():
 for _ in range(30):
  try:return json.loads((home/'ui-state.json').read_text())
  except (ValueError,FileNotFoundError):time.sleep(.05)
 raise RuntimeError('state unavailable')
def screen():return (home/'screen.txt').read_text()
def wait(test):
 end=time.time()+8
 while time.time()<end:
  s=state()
  if test(s):return s
  time.sleep(.1)
 raise AssertionError((state(),screen()))
def inp(*args):
 a=subprocess.check_output(['chroot','/proc/1/root','/system/bin/dumpsys','activity','activities'],text=True)
 assert any('topResumedActivity=' in l and 'org.tapyinz.bsdr.preview/' in l for l in a.splitlines())
 subprocess.run(['chroot','/proc/1/root','/system/bin/cmd','input',*map(str,args)],check=True);time.sleep(.65)
def cell(c,r):
 s=state();inp('tap',s['screenX']+s['originX']+(c+.5)*s['cw'],s['screenY']+(r+.5)*s['ch'])
def key(label):
 s=wait(lambda s:s['oskVisible'] and any(k['label']==label for k in s['keys']));k=next(k for k in s['keys'] if k['label']==label);inp('tap',s['screenX']+(k['left']+k['right'])/2,s['screenY']+(k['top']+k['bottom'])/2)
def rotate(mode):
 subprocess.run(['chroot','/proc/1/root','/system/bin/am','start','-n','org.tapyinz.bsdr.preview/org.tapyinz.bsdr.MainActivity','--es','test_orientation',mode],check=True)
 wait(lambda s:s['windowFocus'] and s['cols']==(56 if mode=='portrait' else 96));time.sleep(1)
def shot(name):subprocess.run(['chroot','/proc/1/root','/system/bin/screencap','-p','/data/local/tmp/'+name+'.png'],check=True)
wait(lambda s:s['windowFocus'] and s['spectrumPoints']==512)
for mode in ['portrait','landscape']:
 rotate(mode);lines=screen().splitlines();split=state()['spectrumPanelRows']
 if mode=='portrait':
  assert 'Gain:' in lines[split-2] and 'Squelch:' in lines[split-2]
  assert 'Frequency:' in lines[split-1] and 'Sample rate:' in lines[split-1]
  row=split-2;cell(lines[row].index('Gain:')+2,row);wait(lambda s:s['profileField']==7 and s['oskVisible']);key('Esc');wait(lambda s:s['profileField']==-2)
  lines=screen().splitlines();s=state();sample=lines[split-1].index('Sample rate:')+7;px=s['screenX']+s['originX']+(sample+.5)*s['cw'];py=s['screenY']+(split-.5)*s['ch']
  inp('swipe',px,py,px,py-160,400);wait(lambda s:'Sample rate: Auto' not in screen());assert 'Frequency: 853.50000' in screen()
  inp('swipe',px,py,px,py+160,400);wait(lambda s:'Sample rate: Auto' in screen())
 else:
  line=lines[split-1];assert line.index('Frequency:')<line.index('Gain:')<line.index('Squelch:')<line.index('Sample rate:')
 time.sleep(2);shot('bsdr-ui20-'+mode);checks.append(mode+': receiver field order and complete labels')
pathlib.Path('/root/Projects/bsdr-android/dist/ui-beta20.json').write_text(json.dumps({'pass':True,'checks':checks,'state':state()},indent=2));print(checks)
