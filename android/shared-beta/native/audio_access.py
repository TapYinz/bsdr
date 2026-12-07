#!/usr/bin/python3
"""Scoped Linux audio ACL repair. --probe is read-only; changes require sudo."""
import argparse, fcntl, hashlib, json, os, pathlib, pwd, re, shutil, signal, stat, subprocess, sys, time
SYS=pathlib.Path('/sys/class/sound')
RULES=pathlib.Path('/etc/udev/rules.d')
BACKUPS=pathlib.Path('/var/backups/bsdr-audio-access')
SAFE=re.compile(r'[A-Za-z0-9_-]{1,32}\Z')

def run(args):
    return subprocess.run(args,text=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=15,check=True).stdout

def cards():
    found=[]
    for path in sorted(SYS.glob('card[0-9]*')):
        if not re.fullmatch(r'card\d+',path.name):continue
        try:
            identity=(path/'id').read_text().strip()
            if SAFE.fullmatch(identity):found.append((identity,path.resolve()))
        except OSError:pass
    return found

def devices(path):
    return [pathlib.Path('/dev/snd')/p.parent.name for p in path.glob('*/dev')
            if re.fullmatch(r'(controlC\d+|pcmC\d+D\d+[pc])',p.parent.name)]

def tags(node):
    data=run(['udevadm','info','--query=property','--name='+str(node)])
    values=dict(line.split('=',1) for line in data.splitlines() if '=' in line)
    return values.get('CURRENT_TAGS',values.get('TAGS','')).split(':')

def rule_for(identity,user):
    return ('# BSDR persistent audio access v1\n'
            '# Playback and capture remain accessible without an active seat session.\n'
            f'SUBSYSTEM=="sound", ATTRS{{id}}=="{identity}", ENV{{DEVNAME}}=="/dev/snd/*", TAG-="uaccess", RUN+="/usr/bin/setfacl -m u:{user}:rw- $env{{DEVNAME}}"\n')

def rule_path(identity,uid):
    digest=hashlib.sha256(identity.encode()).hexdigest()[:12]
    return RULES/f'72-bsdr-audio-{uid}-{digest}.rules'

def owned_rule(identity,uid,user):
    path=rule_path(identity,uid)
    if path.is_file() and not path.is_symlink() and path.read_text()==rule_for(identity,user):return path
    # Recognize the verified predecessor without deleting arbitrary system rules.
    legacy=RULES/'72-oneplus6t-audio-access.rules'
    if identity=='O6T' and user=='tapyinz' and legacy.is_file() and not legacy.is_symlink():
        lines=[line for line in legacy.read_text().splitlines() if line and not line.startswith('#')]
        expected='SUBSYSTEM=="sound", ATTRS{id}=="O6T", ENV{DEVNAME}=="/dev/snd/*", TAG-="uaccess", RUN+="/usr/bin/setfacl -m u:tapyinz:rw- $env{DEVNAME}"'
        if lines==[expected]:return legacy
    return None

def inactive(uid):
    # Public logind interface, not private /run/systemd seat files.
    session=run(['loginctl','show-seat','seat0','--property=ActiveSession','--value']).strip()
    if not session:return True
    owner=run(['loginctl','show-session',session,'--property=User','--value']).strip()
    return owner!=str(uid)

def probe(uid,observed=()):
    user=pwd.getpwuid(uid).pw_name
    if not SAFE.fullmatch(user):return None
    available=cards()
    for identity,path in available:
        if sum(i==identity for i,_ in available)!=1:continue
        if owned_rule(identity,uid,user):return ('undo',identity,'Persistent access is already configured')
    for identity,path in available:
        if sum(i==identity for i,_ in available)!=1:continue
        nodes=devices(path)
        controls=[p for p in nodes if p.name.startswith('control')]
        if not controls:continue
        seat_denied=any(not os.access(p,os.R_OK|os.W_OK) and 'uaccess' in tags(p) for p in controls) and inactive(uid)
        recorded=identity in observed and any('uaccess' in tags(p) for p in controls)
        if seat_denied or recorded:
            return ('configure',identity,'Audio access was denied while your seat session was inactive')
    return None

def apply(action,identity,uid):
    if os.geteuid()!=0:raise RuntimeError('Administrator authentication required')
    if uid<=0 or int(os.environ.get('SUDO_UID','-1'))!=uid:raise RuntimeError('Target must be the authenticated invoking user')
    user=pwd.getpwuid(uid).pw_name
    if not SAFE.fullmatch(identity) or not SAFE.fullmatch(user):raise RuntimeError('Unsupported card ID or username')
    matches=[p for i,p in cards() if i==identity]
    if len(matches)!=1:raise RuntimeError('Audio card is absent or its ID is ambiguous')
    path=matches[0];nodes=devices(path)
    if not nodes:raise RuntimeError('No ALSA device nodes found')
    for node in nodes:
        if not stat.S_ISCHR(node.stat().st_mode):raise RuntimeError('Expected an ALSA character device')
    existing=owned_rule(identity,uid,user)
    target=rule_path(identity,uid)
    if action=='configure':
        if existing:return 'Persistent audio access is already configured'
        if target.exists() or target.is_symlink():raise RuntimeError('Refusing to replace an unrecognized rule')
        controls=[p for p in nodes if p.name.startswith('control')]
        if not controls or not all('uaccess' in tags(p) for p in controls):raise RuntimeError('Card does not use active-seat audio permissions')
    elif not existing:raise RuntimeError('No recognized BSDR audio-access rule to undo')
    for tool in ['udevadm','setfacl','getfacl']:
        if not shutil.which(tool):raise RuntimeError('Required tool is missing: '+tool)
    BACKUPS.mkdir(mode=0o700,parents=True,exist_ok=True)
    backup=BACKUPS/(time.strftime('%Y%m%dT%H%M%SZ',time.gmtime())+'-'+str(time.time_ns()))
    backup.mkdir(mode=0o700)
    (backup/'devices.acl').write_text(run(['getfacl','-p',*map(str,nodes)]))
    (backup/'operation.json').write_text(json.dumps({'action':action,'uid':uid,'card':identity}))
    if existing:shutil.copy2(existing,backup/'previous.rules')
    created=False
    try:
        if action=='configure':
            staged=backup/'candidate.rules';staged.write_text(rule_for(identity,user))
            run(['udevadm','verify',str(staged)])
            # Exclusive creation: never follow or replace a caller-created path.
            with target.open('x') as out:
                created=True
                out.write(staged.read_text())
            target.chmod(0o644)
        else:existing.unlink()
        run(['udevadm','control','--reload-rules'])
        run(['udevadm','trigger','--action=change','--subsystem-match=sound','--parent-match='+str(path),'--settle'])
        if action=='configure':
            for node in nodes:run(['setfacl','-m',f'u:{user}:rw-',str(node)])
            for node in nodes:
                acl=run(['getfacl','-cp',str(node)])
                if 'uaccess' in tags(node) or f'user:{user}:rw-' not in acl:raise RuntimeError('Persistent access verification failed')
        else:
            # Removing the rule alone leaves its ACL behind on an inactive VT.
            for node in nodes:run(['setfacl','-x',f'u:{user}',str(node)])
            run(['udevadm','trigger','--action=change','--subsystem-match=sound','--parent-match='+str(path),'--settle'])
    except Exception:
        if action=='configure' and created:target.unlink(missing_ok=True)
        elif existing:shutil.copy2(backup/'previous.rules',existing)
        # Restore policy and pre-operation ACLs after a failed transaction.
        subprocess.run(['udevadm','control','--reload-rules'],check=False)
        subprocess.run(['udevadm','trigger','--action=change','--subsystem-match=sound','--parent-match='+str(path),'--settle'],check=False)
        subprocess.run(['setfacl','--restore='+str(backup/'devices.acl')],check=False)
        raise
    return ('Persistent audio access configured' if action=='configure' else 'Active-session audio permissions restored')+'; backup '+str(backup)

def interrupted(signum,frame):
    raise RuntimeError("Audio-access operation interrupted")

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action',choices=['probe','configure','undo'])
    parser.add_argument('--card');parser.add_argument('--uid',type=int)
    parser.add_argument('--observed-denied',action='append',default=[])
    args=parser.parse_args()
    if args.action=='probe':
        # Regression/custom servers must never diagnose or change host access.
        if os.environ.get('PULSE_SERVER'):return
        result=probe(os.getuid(),args.observed_denied)
        if result:print('\t'.join(result))
    else:
        if not args.card or args.uid is None:parser.error('--card and --uid required')
        if os.geteuid()!=0:raise RuntimeError('Administrator authentication required')
        lockdir=pathlib.Path('/run/bsdr-audio-access')
        lockdir.mkdir(mode=0o700,exist_ok=True)
        if lockdir.is_symlink() or lockdir.stat().st_uid!=0:raise RuntimeError('Unsafe lock directory')
        fd=os.open(str(lockdir/'lock'),os.O_CREAT|os.O_RDWR|os.O_NOFOLLOW,0o600)
        signal.signal(signal.SIGTERM,interrupted)
        signal.signal(signal.SIGINT,interrupted)
        with os.fdopen(fd,'w') as lock:
            fcntl.flock(lock,fcntl.LOCK_EX)
            print(apply(args.action,args.card,args.uid))
if __name__=='__main__':
    try:main()
    except (OSError,RuntimeError,ValueError,subprocess.SubprocessError) as exc:
        print('Audio access: '+str(exc),file=sys.stderr);sys.exit(1)
