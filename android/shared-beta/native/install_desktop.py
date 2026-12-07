#!/usr/bin/env python3
"""Install BSDR's user desktop launcher and original project icon."""
import datetime,hashlib,os,pathlib,shutil,subprocess,tempfile
root=pathlib.Path(__file__).resolve().parents[2]
home=pathlib.Path.home();data=pathlib.Path(os.environ.get('XDG_DATA_HOME',home/'.local/share'))
source=root/'Img/bsdr-logo.png';launcher=home/'.local/bin/bsdr'
if not source.is_file() or not os.access(launcher,os.X_OK):raise SystemExit('Install the native BSDR command and project logo first.')
icon=data/'icons/bsdr.png';desktop=data/'applications/bsdr.desktop'
backup=pathlib.Path(os.environ.get('XDG_STATE_HOME',home/'.local/state'))/'bsdr-icon-backups'/datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
for p in [icon,desktop]:
    if p.exists():backup.mkdir(parents=True,exist_ok=True);shutil.copy2(p,backup/p.name)
def atomic(path,payload):
    path.parent.mkdir(parents=True,exist_ok=True)
    fd,name=tempfile.mkstemp(prefix='.'+path.name+'-',dir=path.parent)
    try:
        with os.fdopen(fd,'wb') as f:f.write(payload)
        os.chmod(name,0o644);os.replace(name,path)
    finally:
        if os.path.exists(name):os.unlink(name)
command=str(launcher).replace('\\','\\\\').replace('"','\\"').replace('`','\\`').replace('$','\\$')
terminal=shutil.which('foot')
exec_line=f'"{terminal}" --app-id=bsdr --title=BSDR -- "{command}"' if terminal else f'"{command}"'
text=f'''[Desktop Entry]
Type=Application
Name=BSDR
GenericName=Software Defined Radio Receiver
Comment=Native terminal SDR receiver with spectrum and P25 decoding
Exec={exec_line}
Icon={icon}
Terminal={"false" if terminal else "true"}
StartupWMClass=bsdr
StartupNotify=false
Categories=Network;HamRadio;
Keywords=SDR;RTL-SDR;P25;radio;receiver;
'''
# Validate before publishing the desktop entry.
if shutil.which('desktop-file-validate'):
    with tempfile.TemporaryDirectory(prefix='bsdr-desktop-') as directory:
        candidate=pathlib.Path(directory)/'bsdr.desktop';candidate.write_text(text)
        subprocess.run(['desktop-file-validate',str(candidate)],check=True)
atomic(icon,source.read_bytes());atomic(desktop,text.encode())
assert hashlib.sha256(icon.read_bytes()).digest()==hashlib.sha256(source.read_bytes()).digest()
if shutil.which('update-desktop-database'):subprocess.run(['update-desktop-database',str(desktop.parent)],check=True)
print('Installed BSDR app launcher:',desktop)
print('Original project icon:',icon)
if backup.exists():print('Previous files:',backup)
