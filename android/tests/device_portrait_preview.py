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
s=wait(lambda s:s['windowFocus'] and s['cols']==64);assert 'Input / DEMO' in screen().splitlines()[0]
lines=screen().splitlines();toolbar=next(i for i,l in enumerate(lines) if ' Volume ' in l);assert toolbar==1
vcol=lines[toolbar].index(' Volume ')+4;cell(vcol,toolbar);wait(lambda s:'% M' in screen().splitlines()[toolbar]);cell(vcol,toolbar);wait(lambda s:'% M' not in screen().splitlines()[toolbar])
rc=screen().splitlines()[toolbar].index(' Recording . ')+5;s=state();xx=s['screenX']+s['originX']+(rc+.5)*s['cw'];yy=s['screenY']+(toolbar+.5)*s['ch'];starts=s['startRequests'];inp('swipe',xx,yy,xx,yy,700);wait(lambda s:s['startRequests']>starts);stops=state()['stopRequests'];cell(rc,toolbar);wait(lambda s:s['stopRequests']>stops)
checks.append('Second-row Volume mute and recording hold-start/tap-stop work')
lines=screen().splitlines();split=(s['rows']-1)//2;aliasRow=next(i for i,l in enumerate(lines) if ' Aliases ' in l)
assert aliasRow>split and all(len(l)==64 for l in lines)
playRow=next(i for i,l in enumerate(lines) if '[Play]' in l);playCol=lines[playRow].index('[Play]');before=lines[playRow];cell(playCol+2,playRow);wait(lambda s:'[Stop]' in screen().splitlines()[playRow]);cell(playCol+2,playRow);wait(lambda s:'[Play]' in screen().splitlines()[playRow]);time.sleep(2);shot('bsdr-portrait13')
checks.append('Portrait spectrum above lower panel; Now Playing above full-width Aliases; Play/Stop hit target works')
rotate('landscape');s=state();lines=screen().splitlines();aliasRow=next(i for i,l in enumerate(lines) if ' Aliases ' in l);assert aliasRow==(s['rows']-1)//2;shot('bsdr-landscape13');checks.append('Landscape restores side-by-side listening sections')
rotate('portrait');s=state();split=(s['rows']-1)//2
# Profile picker is reachable using the existing mnemonic, then a direct row tap.
inp('text','e');wait(lambda s:s['profileField']==-3);lines=screen().splitlines();r=next(i for i,l in enumerate(lines) if '+ New profile' in l);cell(8,r);wait(lambda s:s['profileField']==0 and s['profileKeyboardBottom']);key('a');assert '> a' in screen();shot('bsdr-profile-portrait13')
rotate('landscape');wait(lambda s:s['profileField']==0 and s['profileKeyboardBottom']);assert '> a' in screen();rotate('portrait');wait(lambda s:s['profileField']==0 and s['profileKeyboardBottom']);assert '> a' in screen();key('Esc');wait(lambda s:s['profileField']==-2 and not s['oskVisible']);checks.append('Bottom profile OSK and draft survive both rotations; Escape cancels')
# Save a complete profile through bottom OSK, including range correction and blank optionals.
inp('text','e');wait(lambda s:s['profileField']==-3);lines=screen().splitlines();r=next(i for i,l in enumerate(lines) if '+ New profile' in l);cell(8,r);wait(lambda s:s['profileField']==0 and s['profileKeyboardBottom'])
for field,text in enumerate(['PortraitCheck','TestNetwork','Tower','854.5625',None,None,None]):
 wait(lambda s:s['profileField']==field and s['profileKeyboardBottom'])
 if field==3:
  inp('text','854562500');key('Next');wait(lambda s:s['profileField']==3 and '24-1766 MHz' in screen())
 if text:inp('text',text)
 key('Save' if field==6 else 'Next')
wait(lambda s:s['profileField']==-2 and not s['oskVisible']);created=home/'demo/config/bsdr/profiles'/('PortraitCheck'.encode().hex()+'.ini');assert created.exists();body=created.read_text();assert 'controls = 854.5625' in body and 'identity =' not in body
checks.append('Full bottom-keyboard profile save succeeds with corrected MHz and blank URL/identity')
assert (home/'core-selftest.txt').read_text().strip()=='result=0'
report={'pass':True,'checks':checks,'state':state()};pathlib.Path('/root/Projects/bsdr-android/dist/portrait-beta13.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
