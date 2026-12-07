#!/usr/bin/env python3
"""Exercise F10 access confirmation with mock commands; no speaker/sudo/udev."""
import fcntl,os,pathlib,pty,re,select,shutil,struct,subprocess,sys,tempfile,termios,time
binary=pathlib.Path(sys.argv[1]).resolve()
CSI=re.compile(rb'\x1b\[[0-?]*[ -/]*[@-~]')
with tempfile.TemporaryDirectory(prefix='bsdr-access-ui-') as directory:
 root=pathlib.Path(directory);(root/'bin').mkdir();(root/'libexec').mkdir()
 shutil.copy2(binary,root/'bin/bsdr')
 state=root/'state';state.write_text('configure')
 commands=root/'commands';commands.mkdir()
 helper=root/'libexec/bsdr-audio-access.py'
 helper.write_text('''import pathlib,sys
root=pathlib.Path(__file__).resolve().parents[1]
if sys.argv[1]=='probe':print((root/'state').read_text()+'\\tTestCard\\taccess diagnosis')
else:
 with (root/'actions').open('a') as f:f.write(sys.argv[1]+'\\n')
 print('test change completed')
''')
 scripts={
 'wpctl':"print('node.name = auto_null')",
 'systemctl':"import sys\nif 'show' in sys.argv:print('not-found')\nelif 'is-failed' in sys.argv:sys.exit(1)",
 'sudo':"import os,sys,pathlib\nif (pathlib.Path(__file__).resolve().parents[1]/'sudo-fail').exists():sys.exit('authentication cancelled')\nos.execv(sys.argv[2],sys.argv[2:])"}
 for name,body in scripts.items():
  path=commands/name;path.write_text('#!/usr/bin/python3\n'+body+'\n');path.chmod(0o755)
 env=dict(os.environ,PATH=str(commands)+':'+os.environ['PATH'],XDG_CONFIG_HOME=directory,XDG_STATE_HOME=directory)
 # Test-only spawn interposition catches the absolute production sudo path.
 (root/'spawn.c').write_text(r'''#define _GNU_SOURCE
#include <spawn.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
int posix_spawnp(pid_t *p,const char *file,const posix_spawn_file_actions_t *fa,const posix_spawnattr_t *attr,char *const argv[],char *const env[]) {
 static int (*real)(pid_t*,const char*,const posix_spawn_file_actions_t*,const posix_spawnattr_t*,char *const[],char *const[]);
 if(!real)real=dlsym(RTLD_NEXT,"posix_spawnp");
 if(strcmp(file,"/usr/bin/sudo")==0)file=getenv("BSDR_TEST_SUDO");
 return real(p,file,fa,attr,argv,env);
}
''')
 subprocess.run(['cc','-shared','-fPIC',str(root/'spawn.c'),'-o',str(root/'spawn.so'),'-ldl'],check=True)
 env['LD_PRELOAD']=str(root/'spawn.so')
 env['BSDR_TEST_SUDO']=str(commands/'sudo')
 env.pop('PULSE_SERVER',None)
 master,slave=pty.openpty();fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',24,90,0,0))
 p=subprocess.Popen([str(root/'bin/bsdr'),'--demo'],stdin=slave,stdout=slave,stderr=slave,env=env)
 def read(seconds=.35):
  out=bytearray();end=time.monotonic()+seconds
  while time.monotonic()<end:
   if select.select([master],[],[],max(0,end-time.monotonic()))[0]:out.extend(os.read(master,65536))
  return CSI.sub(b'',out).decode(errors='replace')
 def send(data,seconds=.35):os.write(master,data);return read(seconds)
 try:
  read(1)
  out=send(b'\x1b[21~',2)
  assert 'AUDIO ACCESS / TestCard' in out,out[-3000:]
  assert 'microphone' in out and 'Administrator password' in out,out
  send(b'\r');assert not (root/'actions').exists(),'Cancel must be default'
  send(b'\x1b[21~',2);send(b'\x1b');assert not (root/'actions').exists()
  send(b'\x1b[21~',2);send(b'\x1b[C\r',2)
  assert (root/'actions').read_text()=='configure\n'
  state.write_text('undo');out=send(b'\x1b[21~',2)
  assert 'Undo persistent access' in out,out[-3000:]
  # In a 24-row terminal, lower-panel action row is 21 (22 in SGR coordinates).
  send(b'\x1b[<0;19;22M',2)
  assert (root/'actions').read_text()=='configure\nundo\n'
  state.write_text('configure');(root/'sudo-fail').touch()
  send(b'\x1b[21~',2);out=send(b'\x1b[C\r',2)
  assert 'Audio access failed:' in out,out[-3000:]
  assert (root/'actions').read_text()=='configure\nundo\n'
  os.write(master,b'q');read(.3);p.wait(timeout=5)
  assert p.returncode==0
  print('PASS F10 access UI: offer text, Cancel default, Escape, explicit keyboard configure, mouse Undo, failed authentication; no real authentication/audio/udev')
 finally:
  if p.poll() is None:p.kill();p.wait()
  os.close(master);os.close(slave)
