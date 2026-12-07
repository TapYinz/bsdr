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
for mode in ['portrait','landscape']:
 if mode=='landscape':rotate(mode)
 s=state();compact=max(5,(s['rows']-1)//4);half=(s['rows']-1)//2;assert s['spectrumPanelRows']==compact
 lines=screen().splitlines();assert ' Rec . ' in lines[0] and ' Audio Test ' in lines[0];assert lines[0].index(' Rec . ')+7<lines[0].index(' Audio Test ')
 assert 'Volume' in lines[2 if mode=='portrait' else 1] and lines[2 if mode=='portrait' else 1].index('Volume')==lines[0].index('1');assert ' Volume ' not in lines[0]
 def vol():return int(re.search(r'Volume (\d+)%',''.join(screen().splitlines()[:3])).group(1))
 before=vol();px=s['screenX']+s['originX']+s['cols']*s['cw']/2;py=s['screenY']+(s['spectrumTop']+s['spectrumBottom'])/2
 inp('swipe',px,py,px+160,py,350);wait(lambda s:vol()>before);inp('swipe',px,py,px-160,py,350);wait(lambda s:vol()==before)
 volumeRow=2 if mode=='portrait' else 1;vr=screen().splitlines()[volumeRow].index(' Volume ')+4;cell(vr,volumeRow);wait(lambda s:'% M' in screen().splitlines()[volumeRow]);cell(vr,volumeRow);wait(lambda s:'% M' not in screen().splitlines()[volumeRow])
 rc=screen().splitlines()[0].index(' Rec . ')+3;s=state();rx=s['screenX']+s['originX']+(rc+.5)*s['cw'];ry=s['screenY']+.5*s['ch'];starts=s['startRequests'];inp('swipe',rx,ry,rx,ry,700);wait(lambda s:s['startRequests']>starts);stops=state()['stopRequests'];cell(rc,0);wait(lambda s:s['stopRequests']>stops)
 line=screen().splitlines()[0];cell(line.index(' Input /')+4,0);wait(lambda s:s['inputMenu'] and s['spectrumPanelRows']==half);inp('keyevent',111);wait(lambda s:not s['inputMenu'] and s['spectrumPanelRows']==compact)
 lines=screen().splitlines();r=next(i for i,l in enumerate(lines) if 'Gain:' in l);cell(lines[r].index('Gain:')+2,r);wait(lambda s:s['profileField']==7 and s['oskVisible'] and s['spectrumPanelRows']==half);key('Esc');wait(lambda s:s['profileField']==-2 and s['spectrumPanelRows']==compact)
 time.sleep(1);shot('bsdr-ui18-'+mode);checks.append(mode+': half-height spectrum, aligned Volume, top Rec/Audio, graph swipe/mute/record and expanded Input/numeric OSK return')
rotate('portrait');s=state();row=s['spectrumPanelRows']+3;y=s['screenY']+(row+.5)*s['ch'];left=s['screenX']+s['originX']+s['cols']*s['cw']*.25;right=s['screenX']+s['originX']+s['cols']*s['cw']*.75
inp('swipe',right,y,left,y,300);wait(lambda s:'2 Events' in screen());inp('swipe',left,y,right,y,300);wait(lambda s:'2 Now Playing' in screen());checks.append('Page swipe uses new lower-panel boundary')
inp('text','e');wait(lambda s:s['profileField']==-3);lines=screen().splitlines();r=next(i for i,l in enumerate(lines) if '+ New profile' in l);cell(8,r);wait(lambda s:s['profileField']==0 and s['profileKeyboardBottom'] and s['spectrumPanelRows']==(s['rows']-1)//2);key('a');cell(state()['cols']-6,1);wait(lambda s:s['profileField']==-2 and s['spectrumPanelRows']==max(5,(s['rows']-1)//4));checks.append('Profile keyboard stays bottom; translated Cancel restores compact panel')
assert (home/'core-selftest.txt').read_text().strip()=='result=0'
report={'pass':True,'checks':checks,'state':state()};pathlib.Path('/root/Projects/bsdr-android/dist/ui-beta18.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
