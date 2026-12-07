"""Demo-only full profile save test; deletes only its validated temporary profile."""
import subprocess,time,json,pathlib,random,string,hashlib
home=pathlib.Path('/proc/1/root/data/user/0/org.tapyinz.bsdr.preview/files');name='Touchtest'+''.join(random.choice(string.ascii_lowercase) for _ in range(5));created=None;demoVerified=False
before={str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in home.rglob('*.ini')}
def state():
 for _ in range(30):
  try:return json.loads((home/'ui-state.json').read_text())
  except (ValueError,FileNotFoundError):time.sleep(.05)
 raise RuntimeError('state unavailable')
def wait(test):
 end=time.time()+5
 while time.time()<end:
  s=state()
  if test(s):return s
  time.sleep(.1)
 raise AssertionError(state())
def screen():return (home/'screen.txt').read_text()
def expect(text):
 end=time.time()+4
 while text not in screen() and time.time()<end:time.sleep(.1)
 assert text in screen(),(text,screen())
def inp(*args,pause=.08):
 a=subprocess.check_output(['chroot','/proc/1/root','/system/bin/dumpsys','activity','activities'],text=True);assert any('topResumedActivity=' in l and 'org.tapyinz.bsdr.preview/' in l for l in a.splitlines())
 subprocess.run(['chroot','/proc/1/root','/system/bin/cmd','input',*map(str,args)],check=True);time.sleep(pause)
def cell(col,row):
 s=state();inp('tap',s['screenX']+s['originX']+(col+.5)*s['cw'],s['screenY']+(row+.5)*s['ch'],pause=.7)
def key(label):
 s=wait(lambda s:s['oskVisible'] and any(k['label']==label for k in s['keys']));k=next(k for k in s['keys'] if k['label']==label);inp('tap',s['screenX']+(k['left']+k['right'])/2,s['screenY']+(k['top']+k['bottom'])/2)
def typeText(text):
 for c in text:
  if c.isupper():key('Shift')
  label=c.lower() if c.isalpha() else c
  labels=[k['label'] for k in state()['keys']]
  if label not in labels:key('ABC' if 'ABC' in labels else '123');wait(lambda s:any(k['label']==label for k in s['keys']))
  key(label)
try:
 subprocess.run(['chroot','/proc/1/root','/system/bin/am','start','-n','org.tapyinz.bsdr.preview/org.tapyinz.bsdr.MainActivity','--ez','test_capture','true'],check=True);time.sleep(2);expect('2 Now Playing')
 assert "Input / DEMO" in screen().splitlines()[0] and time.time()-(home/"screen.txt").stat().st_mtime<3,"Demo capture required"
 demoVerified=True
 inp('swipe',800,800,1800,800,300,pause=.7);expect('2 Profile Setup');split=(state()['rows']-1)//2;cell(12,split+1);wait(lambda s:s['profileField']==-3);expect('+ New profile')
 row=next(i for i,l in enumerate(screen().splitlines()) if '+ New profile' in l);cell(8,row);wait(lambda s:s['profileField']==0 and s['oskVisible'])
 for i,text in enumerate([name,'testnet','Tower','851.375',None,'https://test.invalid',None]):
  s=wait(lambda s:s['profileField']==i and s['oskVisible']);assert s['profileKeyboardBottom'] and all(k['top']>=s['keyboardTop'] for k in s['keys']) and s['keyboardTop']>s['rows']*s['ch']/2
  if text:typeText(text);expect('> '+text)
  key('Save' if i==6 else 'Next')
 wait(lambda s:s['profileField']==-2 and not s['oskVisible']);time.sleep(.7)
 new=[p for p in home.rglob('*.ini') if str(p) not in before];assert len(new)==1,new;created=new[0];body=created.read_text()
 assert 'name = '+name+'\n' in body and 'system = testnet\n' in body and '[site Tower]' in body and 'controls = 851.375' in body and 'source = https://test.invalid\n' in body,body
 report={'pass':True,'checks':['All seven fields navigated through bottom keyboard with form above','Shift and text/symbol layer work','Numeric frequency entry saves validated profile','Save hides keyboard and restores spectrum'],'temporary_profile':str(created.relative_to(home))}
 print('PASS complete profile save through embedded keyboard')
finally:
 if demoVerified:subprocess.run(['chroot','/proc/1/root','/system/bin/am','force-stop','org.tapyinz.bsdr.preview'],check=True)
 if created is not None and created.exists() and 'name = '+name+'\n' in created.read_text():created.unlink()
 after={str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in home.rglob('*.ini')};assert after==before,(before,after)
if 'report' in locals():
 report['test_profile_removed']=True;report['original_profile_files_unchanged']=True;pathlib.Path('/root/Projects/bsdr-android/dist/profile-save-beta12.json').write_text(json.dumps(report,indent=2)+'\n')
