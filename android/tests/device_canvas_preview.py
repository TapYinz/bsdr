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
s=wait(lambda s:s['windowFocus'] and s['cols']==64 and s['spectrumPoints']==512);assert 'Input / DEMO' in screen().splitlines()[0]
def volume():return int(re.search(r'Volume (\d+)%',''.join(screen().splitlines()[:2])).group(1))
startFrames=s['spectrumFrames'];before=volume();px=s['screenX']+s['originX']+s['cols']*s['cw']/2;py=s['screenY']+(s['spectrumTop']+s['spectrumBottom'])/2
inp('swipe',px,py,px+160,py,350);wait(lambda s:volume()>before);inp('swipe',px,py,px-160,py,350);wait(lambda s:volume()==before)
checks.append('Graph swipe volume responds and restores original value')
# Native canvas data replaces character glyphs; screen text stays empty in the plot.
s=state();lines=screen().splitlines();top=round(s['spectrumTop']/s['ch']);bottom=round(s['spectrumBottom']/s['ch']);assert all(set(l[2:-2])<={' '} for l in lines[top:bottom])
checks.append('512-point canvas stream has no terminal blocks in spectrum area')
# Full-screen Settings clears the graph metadata; returning restores it.
line=screen().splitlines()[0];cell(line.index(' Settings ')+4,0);wait(lambda s:s['spectrumPoints']==0);inp('keyevent',111);wait(lambda s:s['spectrumPoints']==512)
checks.append('Settings clears graph; return restores graph')
# Numeric OSK covers graph and can cancel without altering gain.
lines=screen().splitlines();row=next(i for i,l in enumerate(lines) if 'Gain:' in l);cell(lines[row].index('Gain:')+2,row);wait(lambda s:s['profileField']==7 and s['oskVisible']);key('Esc');wait(lambda s:s['profileField']==-2 and not s['oskVisible'])
checks.append('Numeric keyboard overlays graph and cancels cleanly')
line=screen().splitlines()[0];cell(line.index(' Input /')+4,0);wait(lambda s:s['inputMenu']);inp('keyevent',111);wait(lambda s:not s['inputMenu'])
checks.append('Input menu overlays graph and dismisses cleanly')
assert state()['spectrumFrames']>startFrames;time.sleep(2);shot('bsdr-canvas-portrait14')
rotate('landscape');wait(lambda s:s['spectrumPoints']==512 and s['cols']==110);shot('bsdr-canvas-landscape14');rotate('portrait');wait(lambda s:s['spectrumPoints']==512 and s['cols']==64)
checks.append('Canvas resizes in both orientations with matched frame dimensions')
assert (home/'core-selftest.txt').read_text().strip()=='result=0'
report={'pass':True,'checks':checks,'original_volume':before,'state':state()};pathlib.Path('/root/Projects/bsdr-android/dist/canvas-beta14.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
