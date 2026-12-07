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
s=wait(lambda s:s['windowFocus'] and s['cols']==56 and s['spectrumPoints']==512);assert 'Input / DEMO' in screen().splitlines()[0]
measurements={}
def measure(mode):
 time.sleep(1);a=state();time.sleep(4);b=state();seconds=(b['elapsedRealtimeNanos']-a['elapsedRealtimeNanos'])/1e9
 result={'seconds':seconds,'spectrum_hz':(b['spectrumFrames']-a['spectrumFrames'])/seconds,'draw_hz':(b['drawFrames']-a['drawFrames'])/seconds};measurements[mode]=result
 assert result['spectrum_hz']>=50,result
 assert result['draw_hz']>=45,result
for mode in ['portrait','landscape']:
 if mode=='landscape':rotate(mode)
 lines=screen().splitlines();rr=next(i for i,l in enumerate(lines[:2]) if ' Rec . ' in l);ar=next(i for i,l in enumerate(lines[:2]) if ' Audio Test ' in l)
 assert rr==ar;assert lines[rr].index(' Rec . ')+7<lines[ar].index(' Audio Test ');assert not any('Recording' in l for l in lines[:2])
 vr=next(i for i,l in enumerate(lines[:2]) if ' Volume ' in l);vc=lines[vr].index(' Volume ')+4
 cell(vc,vr);wait(lambda s:'% M' in screen().splitlines()[vr]);cell(vc,vr);wait(lambda s:'% M' not in screen().splitlines()[vr])
 rc=screen().splitlines()[rr].index(' Rec . ')+3;s=state();xx=s['screenX']+s['originX']+(rc+.5)*s['cw'];yy=s['screenY']+(rr+.5)*s['ch'];starts=s['startRequests'];cell(rc,rr);assert state()['startRequests']==starts
 inp('swipe',xx,yy,xx,yy,700);wait(lambda s:s['startRequests']>starts);stops=state()['stopRequests'];cell(rc,rr);wait(lambda s:s['stopRequests']>stops)
 measure(mode);shot('bsdr-ui16-'+mode)
 checks.append(mode+': adjacent Rec/Audio Test, Volume mute, hold-start/tap-stop, larger grid and measured redraw cadence')
rotate('portrait');line=screen().splitlines()[0];cell(line.index(' Settings ')+4,0);wait(lambda s:s['spectrumPoints']==0);assert all(label in screen() for label in ['Calibration time','Talkgroup','Name','Panel order']);shot('bsdr-ui16-settings');inp('keyevent',111);wait(lambda s:s['spectrumPoints']==512)
checks.append('All settings remain visible in portrait single-column layout')
inp('text','e');wait(lambda s:s['profileField']==-3);lines=screen().splitlines();r=next(i for i,l in enumerate(lines) if '+ New profile' in l);cell(8,r);wait(lambda s:s['profileField']==0 and s['profileKeyboardBottom']);key('a');rotate('landscape');wait(lambda s:s['profileField']==0 and s['profileKeyboardBottom']);assert '> a' in screen();key('Esc');wait(lambda s:s['profileField']==-2);checks.append('Bottom profile keyboard and draft survive font-grid rotation')
assert (home/'core-selftest.txt').read_text().strip()=='result=0'
report={'pass':True,'checks':checks,'fps':measurements,'state':state()};pathlib.Path('/root/Projects/bsdr-android/dist/ui-beta16.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
