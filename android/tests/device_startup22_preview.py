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
 for name in ['ui-state.json','screen.txt']:(home/name).unlink(missing_ok=True)
 subprocess.run(['chroot','/proc/1/root','/system/bin/am','start','-n','org.tapyinz.bsdr.preview/org.tapyinz.bsdr.MainActivity','--es','test_orientation',mode],check=True)
 wait(lambda s:s['windowFocus'] and s['cols']==(56 if mode=='portrait' else 96));time.sleep(1)
def shot(name):subprocess.run(['chroot','/proc/1/root','/system/bin/screencap','-p','/data/local/tmp/'+name+'.png'],check=True)
checks=[]
for run in range(3):
 subprocess.run(['chroot','/proc/1/root','/system/bin/am','force-stop','org.tapyinz.bsdr.preview'],check=True)
 subprocess.run(['chroot','/proc/1/root','/system/bin/am','start','-n','org.tapyinz.bsdr.preview/org.tapyinz.bsdr.MainActivity','--ez','test_capture','true'],check=True)
 wait(lambda s:s['windowFocus'] and s['spectrumFrames']>80);time.sleep(1)
 s=state();header=screen().splitlines()[0];assert 'Input / DEMO' in header and ' Rec . ' in header;assert s['inputForeground']&0xffffff==0x6cd4cb,s;assert s['inputBackground']&0xffffff==0x0c1015,s;assert s['spectrumPanelRows']==max(5,(s['rows']-1)//4);assert len(header)==s['cols'],(len(header),s)
 shot('bsdr-ui22-cold-'+str(run));checks.append({'run':run,'cols':s['cols'],'rows':s['rows'],'inputForeground':s['inputForeground'],'header':header})
pathlib.Path('/root/Projects/bsdr-android/dist/startup-beta22.json').write_text(json.dumps({'pass':True,'checks':checks},indent=2));print(json.dumps({'pass':True,'checks':checks},indent=2))
