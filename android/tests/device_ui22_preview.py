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
layouts=[]
def fixed(label):
 s=state();base=max(5,(s['rows']-1)//4);assert s['spectrumPanelRows']==base,(label,s);assert s['lowerPanelRow']==base+(1 if s['cols']==56 else 0),(label,s)
 layouts.append((label,s['cols'],s['rows'],base,s['lowerPanelRow']));return s
def click_label(text,part=2):
 lines=screen().splitlines();r=next(i for i,l in enumerate(lines) if text in l);cell(lines[r].index(text)+part,r)
def close_native():
 lines=screen().splitlines();r=next(i for i,l in enumerate(lines[:state()['spectrumPanelRows']]) if ' Close ' in l);cell(lines[r].index(' Close ')+3,r)
wait(lambda s:s['windowFocus'] and s['spectrumPoints']==512)
for mode in ['portrait','landscape']:
 rotate(mode);s=fixed(mode+' dashboard');lines=screen().splitlines();top=s['lowerPanelRow'];assert 'Now Playing' in lines[top] and 'Filter:' in lines[top] and 'Sort:' in lines[top];assert lines[top].index('Filter:')>20;assert any(' Events ' in l for l in lines);assert 'Audio Test' not in lines[0];assert 'Input / DEMO' in lines[0] and ' Rec . ' in lines[0];assert s['aliasFontBottom']>s['aliasFontTop']
 time.sleep(3);shot('bsdr-ui22-'+mode)
 click_label(' Settings ');wait(lambda s:'1 Settings' in screen());fixed(mode+' settings');assert 'Audio Test' in screen() and 'Now Playing' in screen()
 if mode=='landscape':
  for _ in range(3):
   s=state();px=s['screenX']+s['originX']+s['cols']*s['cw']*.5;py=s['screenY']+(s['spectrumPanelRows']-1.5)*s['ch'];inp('swipe',px,py,px,py-160,400)
  wait(lambda s:'Limit:' in screen());fixed('landscape settings scroll');inp('keyevent',19,19,19,19,19,19);wait(lambda s:'Calibration time:' in screen())
 click_label('Calibration time:');wait(lambda s:s['profileField']==9 and s['oskVisible']);s=fixed(mode+' settings numeric OSK');assert s['keyboardTop']>s['lowerPanelRow']*s['ch'];key('Esc');wait(lambda s:s['profileField']==-2);shot('bsdr-ui22-settings-'+mode);close_native();wait(lambda s:s['spectrumPoints']==512)
 click_label(' Input /');wait(lambda s:s['inputMenu']);s=fixed(mode+' source menu');assert s['menuTitle']=='Input sources';assert any('Demo' in name for name in s['menuItems']);assert 'Refresh devices' in s['menuItems'];before=s['spectrumFrames'];inp('keyevent',123,19,66);wait(lambda s:s['inputMenu'] and s['menuSelected']==0);s=fixed(mode+' refresh');assert s['spectrumFrames']>before;assert 'Input / DEMO' in screen().splitlines()[0];shot('bsdr-ui22-input-'+mode);inp('keyevent',111);wait(lambda s:not s['inputMenu'])
 # There are no separate Events or Config pages to cycle through.
 inp('keyevent',22,21);assert 'Now Playing' in screen().splitlines()[state()['lowerPanelRow']]
 checks.append(mode+': fixed dashboard/menu sizes, Audio Test in upper Settings, scrolling/OSK, source inventory and non-restarting Refresh')
rotate('portrait');click_label('Sort:');wait(lambda s:s['profileField']==10 and s['oskVisible']);fixed('sort choice menu');assert '1 Sort' in screen().splitlines()[0];key('Right');key('Esc');wait(lambda s:s['profileField']==-2)
click_label('Filter:');wait(lambda s:s['profileField']==0 and s['oskVisible']);fixed('filter editor');key('a');assert '> a' in screen() or 'Filter: a' in screen();key('Esc');wait(lambda s:s['profileField']==-2)
# Preserve existing recording hold-start/tap-stop behavior inside the Input group.
lines=screen().splitlines();rc=lines[0].index(' Rec . ')+3;s=state();rx=s['screenX']+s['originX']+(rc+.5)*s['cw'];ry=s['screenY']+.5*s['ch'];starts=s['startRequests'];cell(rc,0);assert state()['startRequests']==starts;inp('swipe',rx,ry,rx,ry,700);wait(lambda s:s['startRequests']>starts);stops=state()['stopRequests'];cell(rc,0);wait(lambda s:s['stopRequests']>stops);fixed('recording group')
# Profiles are a bottom shortcut; menus and the wizard stay inside the same panel 1.
click_label(' Profiles ');wait(lambda s:s['profileField']==-3);fixed('upper profile selector');assert '1 Profiles' in screen().splitlines()[0];shot('bsdr-ui22-profiles');click_label('+ New profile');wait(lambda s:s['profileField']==0 and s['oskVisible']);fixed('portrait profile wizard');key('a');shot('bsdr-ui22-wizard-portrait');rotate('landscape');wait(lambda s:s['profileField']==0 and s['oskVisible']);fixed('landscape profile wizard');assert '> a' in screen() and state()['profileInPanel1'];shot('bsdr-ui22-wizard-landscape');cell(state()['cols']-6,0);wait(lambda s:s['profileField']==-2);close_native();wait(lambda s:s['spectrumPoints']==512)
checks.append('Filter/Sort edits, grouped Rec hold/tap, bottom Profiles shortcut, upper wizard and preserved draft on rotation; no menu resized either panel')
rotate('portrait');click_label(' Settings ');wait(lambda s:'1 Settings' in screen());inp('text','u');wait(lambda s:s['profileField']==10);key('Right');assert 'Pause: On' in screen();key('Enter');wait(lambda s:s['profileField']==-2);close_native();wait(lambda s:s['spectrumPoints']==512)
# Freeze event collection so a scroll can be distinguished from new events.
lines=screen().splitlines();er=next(i for i,l in enumerate(lines) if ' Events ' in l);before=lines[er+1];s=state();px=s['screenX']+s['originX']+s['cols']*s['cw']*.6;py=s['screenY']+(er+1.5)*s['ch'];inp('swipe',px,py,px,py-160,400);wait(lambda s:screen().splitlines()[er+1]!=before);fixed('events scroll');checks.append('Events scroll independently under Aliases with collection paused')
assert (home/'core-selftest.txt').read_text().strip()=='result=0'
pathlib.Path('/root/Projects/bsdr-android/dist/ui-beta22.json').write_text(json.dumps({'pass':True,'checks':checks,'layouts':layouts,'state':state()},indent=2));print(json.dumps({'pass':True,'checks':checks,'layouts':layouts},indent=2))
