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
def fixed():
 s=state();assert s['spectrumPanelRows']==max(5,(s['rows']-1)//4);return s
wait(lambda s:s['windowFocus'] and s['spectrumPoints']==512)
for mode in ['portrait','landscape']:
 rotate(mode);s=fixed();line=screen().splitlines()[0];assert ' Rec ' not in line and 'Input / DEMO' in line;cell(line.index(' Input /')+4,0);wait(lambda s:s['inputMenu'] and s['recRight']>s['recLeft']);s=fixed();assert s['menuItems'][0]=='Rec' and not s['recording'];x=s['screenX']+(s['recLeft']+s['recRight'])/2;y=s['screenY']+(s['recTop']+s['recBottom'])/2
 starts=s['startRequests'];inp('tap',x,y);assert not state()['recording'] and state()['startRequests']==starts
 inp('swipe',x,y,x,y,700);wait(lambda s:s['recording'] and s['startRequests']>starts);assert state()['inputMenu'];fixed();shot('bsdr-ui24-recording-'+mode)
 # Closing/reopening and refreshing the source list do not stop recording.
 inp('keyevent',111);wait(lambda s:not s['inputMenu']);assert state()['recording'];line=screen().splitlines()[0];assert ' Rec ' not in line;cell(line.index(' Input /')+4,0);wait(lambda s:s['inputMenu'] and s['recRight']>0);before=state()['spectrumFrames'];inp('keyevent',123,19,66);wait(lambda s:s['inputMenu'] and s['menuSelected']==0);assert state()['recording'] and state()['spectrumFrames']>before
 s=state();stops=s['stopRequests'];x=s['screenX']+(s['recLeft']+s['recRight'])/2;y=s['screenY']+(s['recTop']+s['recBottom'])/2;inp('tap',x,y);wait(lambda s:not s['recording'] and s['stopRequests']>stops);assert state()['inputMenu'];fixed()
 # Keyboard activation follows the same hold requirement.
 starts=state()['startRequests'];inp('keyevent',66);assert not state()['recording'] and state()['startRequests']==starts
 inp('keyevent','--duration',700,66);wait(lambda s:s['recording'] and s['startRequests']>starts);stops=state()['stopRequests'];inp('keyevent',66);wait(lambda s:not s['recording'] and s['stopRequests']>stops);fixed();shot('bsdr-ui24-off-'+mode);inp('keyevent',111);wait(lambda s:not s['inputMenu']);assert ' Rec ' not in screen().splitlines()[0];shot('bsdr-ui24-'+mode)
 checks.append(mode+': no header Rec, menu short tap cannot start, hold starts/continues, close/reopen/Refresh preserves recording, tap stops, fixed geometry')
assert (home/'core-selftest.txt').read_text().strip()=='result=0'
pathlib.Path('/root/Projects/bsdr-android/dist/ui-beta24.json').write_text(json.dumps({'pass':True,'checks':checks,'state':state()},indent=2));print(json.dumps({'pass':True,'checks':checks},indent=2))
