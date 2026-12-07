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
 wait(lambda s:s['windowFocus'] and s['cols']==(64 if mode=='portrait' else 110));time.sleep(1)
def shot(name):subprocess.run(['chroot','/proc/1/root','/system/bin/screencap','-p','/data/local/tmp/'+name+'.png'],check=True)
s=wait(lambda s:s['windowFocus'] and s['cols']==64 and s['spectrumPoints']==512);assert 'Input / DEMO' in screen().splitlines()[0];time.sleep(5)
first=state()['spectrumFrames'];shot('bsdr-realistic-portrait15');time.sleep(2.8);assert state()['spectrumFrames']>first;shot('bsdr-realistic-bursts15')
rotate('landscape');wait(lambda s:s['cols']==110 and s['spectrumPoints']==512);shot('bsdr-realistic-landscape15');assert (home/'core-selftest.txt').read_text().strip()=='result=0'
report={'pass':True,'checks':['Native core self-test0','512-point demo updates over time','Portrait and landscape captures at separate moments'],'state':state()};pathlib.Path('/root/Projects/bsdr-android/dist/realistic-demo-beta15.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
