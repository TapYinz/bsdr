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
checks=[]
wait(lambda s:s['windowFocus'] and s['spectrumPoints']==512)
for mode in ['portrait','landscape']:
 rotate(mode);s=state();base=max(5,(s['rows']-1)//4);top=s['lowerPanelRow'];line=screen().splitlines()[top];assert line.index('Filter:')<line.index('Sort:')<line.index('Hold:');assert line.index('Hold:')>line.index('Sort:')+len('Sort:Name');assert 'Hold:Off' in line;assert s['spectrumPanelRows']==base
 cell(line.index('Hold:')+2,top);wait(lambda s:s['profileField']==10 and s['oskVisible']);assert state()['spectrumPanelRows']==base;key('Right');key('Enter');wait(lambda s:s['profileField']==-2);assert 'Hold:On' in screen().splitlines()[top]
 line=screen().splitlines()[top];cell(line.index('Hold:')+2,top);wait(lambda s:s['profileField']==10);key('Left');key('Enter');wait(lambda s:s['profileField']==-2);assert 'Hold:Off' in screen().splitlines()[top];assert state()['spectrumPanelRows']==base
 time.sleep(2);shot('bsdr-ui23-'+mode);checks.append(mode+': Filter/Sort/Hold in header order, Hold On/Off via touch, fixed panel dimensions')
assert (home/'core-selftest.txt').read_text().strip()=='result=0'
pathlib.Path('/root/Projects/bsdr-android/dist/ui-beta23.json').write_text(json.dumps({'pass':True,'checks':checks,'state':state()},indent=2));print(checks)
