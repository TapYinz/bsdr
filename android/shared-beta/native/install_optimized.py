#!/usr/bin/env python3
"""Stage, verify and atomically activate the complete optimized BSDR runtime."""
import datetime,hashlib,json,os,pathlib,shutil,subprocess,sys,shlex
root=pathlib.Path(__file__).resolve().parents[2];home=pathlib.Path.home()
cache=pathlib.Path(os.environ.get('XDG_CACHE_HOME',home/'.cache'))/'bsdr'
prefix=pathlib.Path(os.environ.get('XDG_DATA_HOME',home/'.local/share'))/'bsdr'
state=pathlib.Path(os.environ.get('XDG_STATE_HOME',home/'.local/state'))
source=cache/'build/variants/pipeline';stamp=datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
release=prefix/'optimized/releases'/stamp
backup=state/'bsdr-build-backups'/('integrated-'+stamp)
manifest=json.loads((source/'manifest.json').read_text())
for name,digest in manifest['sha256'].items():
    path=pathlib.Path(name)
    if path.suffix in ['.cpp','.hpp','.c','.h','.py'] or path.parent==source/'native/bin':
        if hashlib.sha256(path.read_bytes()).hexdigest()!=digest:raise SystemExit('Candidate/source changed; rebuild and retrain before installation: '+name)
for proc in pathlib.Path('/proc').glob('[0-9]*'):
    try:
        command=(proc/'cmdline').read_bytes().split(b'\0')
        if command and pathlib.Path(os.fsdecode(command[0])).name in ['bsdr','bsdr_multi_test','bsdr_other_alias_test']:
            raise SystemExit('BSDR process is running; preserve it and retry installation after it exits: '+proc.name)
    except (FileNotFoundError,ProcessLookupError,PermissionError):pass
release.mkdir(parents=True);backup.mkdir(parents=True)
codec=prefix/'optimized/current'
if not (codec/'lib/cmake/mbe-neo').exists():codec=cache/'build/variants/pgo/prefix'
for name in ['lib','include','share']:
    if (codec/name).exists():shutil.copytree(codec/name,release/name,symlinks=True)
(release/'bin').mkdir();(release/'tests').mkdir()
(release/'libexec').mkdir()
shutil.copy2(root/'beta/native/audio_access.py',release/'libexec/bsdr-audio-access.py')
shutil.copy2(source/'native/bin/bsdr',release/'bin/bsdr')
for name in ['bsdr_multi_test','bsdr_other_alias_test']:shutil.copy2(source/'native/bin'/name,release/'tests'/name)
subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-fPIC','-shared',str(root/'beta/native/core_placement.c'),'-o',str(release/'lib/bsdr-core-placement.so'),'-ldl','-pthread'],check=True)
header='''#!/bin/sh
set -eu
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
prefix=$(CDPATH= cd -- "$base/../../.." && pwd -P)
export BSDR_ADAPTIVE_UI="${BSDR_ADAPTIVE_UI:-1}"
export BSDR_PREALLOC_BUFFERS="${BSDR_PREALLOC_BUFFERS:-1}"
export BSDR_CORE_PLACEMENT="${BSDR_CORE_PLACEMENT:-split}"
unset BSDR_PLACEMENT_ALLOWED
export LD_LIBRARY_PATH="$base/lib:$prefix/lib:$prefix/rtl-runtime/usr/lib/aarch64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export LD_PRELOAD="$base/lib/bsdr-core-placement.so${LD_PRELOAD:+:$LD_PRELOAD}"
export BSDR_RTL_SDR="${BSDR_RTL_SDR:-$prefix/rtl-runtime/usr/bin/rtl_sdr}"
mkdir -p "${XDG_STATE_HOME:-$HOME/.local/state}/bsdr"
export BSDR_RTL_LOG="${BSDR_RTL_LOG:-${XDG_STATE_HOME:-$HOME/.local/state}/bsdr/rtl.log}"
'''
for name,target,args in [('launch','bin/bsdr','--decode --fps 60 '),('test-multi','tests/bsdr_multi_test',''),('test-other','tests/bsdr_other_alias_test','')]:
    path=release/name;path.write_text(header+'exec "$base/'+target+'" '+args+'"$@"\n');path.chmod(0o755)
records=[]
targets=[home/'.local/bin/bsdr',prefix/'bin/bsdr',prefix/'optimized/current']
for index,target in enumerate(targets):
    entry={'path':str(target),'kind':'absent'}
    if target.is_symlink():entry.update(kind='symlink',link=os.readlink(target))
    elif target.is_file():
        name='original-'+str(index);shutil.copy2(target,backup/name);entry.update(kind='file',saved=name)
    elif target.exists():raise SystemExit('Unexpected directory at runtime file path: '+str(target))
    records.append(entry)
(backup/'rollback.json').write_text(json.dumps({'paths':records,'release':str(release)},indent=2)+'\n')
shutil.copy2(root/'beta/native/restore_optimized.py',backup/'restore.py')
config=pathlib.Path(os.environ.get('XDG_CONFIG_HOME',home/'.config'))/'bsdr'
if config.exists():shutil.copytree(config,backup/'configuration-snapshot',symlinks=True)
env=dict(os.environ)
for key in ['BSDR_ADAPTIVE_UI','BSDR_PREALLOC_BUFFERS','BSDR_CORE_PLACEMENT','BSDR_PLACEMENT_ALLOWED','LD_PRELOAD','LD_LIBRARY_PATH']:env.pop(key,None)
env['PULSE_SERVER']='unix:/tmp/bsdr-install-no-host-speaker'
env['LD_LIBRARY_PATH']=':'.join(map(str,[release/'lib',prefix/'lib']))
libraries=':'.join(map(str,[release/'lib',prefix/'lib',prefix/'rtl-runtime/usr/lib/aarch64-linux-gnu']))
dependency_env=dict(env,LD_LIBRARY_PATH=libraries)
dependencies=subprocess.check_output(['ldd',str(release/'bin/bsdr')],env=dependency_env,text=True)
if 'not found' in dependencies or str(cache) in dependencies:raise SystemExit('Staged dependency resolution failed:\n'+dependencies)
(release/'dependencies.txt').write_text(dependencies)
fixtures=cache/'sources/dsd-neo/tests/fixtures/iq'
commands=[[str(release/'launch'),'--self-test'],['python3',str(root/'beta/native/test_audio_access.py')],['python3',str(root/'beta/native/test_audio_access_ui.py'),str(release/'bin/bsdr')],['python3',str(root/'beta/test_workflow.py'),str(release/'launch')],['python3',str(root/'beta/test_system_edit.py'),str(release/'launch')],['python3',str(root/'beta/test_channel_config.py'),str(release/'launch')],['python3',str(root/'beta/test_profile_info.py'),str(release/'launch')],['python3',str(root/'beta/native/test_native.py'),str(release/'launch'),str(fixtures),'--voice-only'],['python3',str(root/'beta/native/test_phase2.py'),str(release/'launch'),str(fixtures/'p25p2_cc.iq.json')],['python3',str(root/'beta/native/test_audio.py'),str(release/'launch')],['python3',str(root/'beta/native/test_multi.py'),str(release/'launch')],[str(release/'test-other'),str(fixtures/'p25p1_cqpsk_vc.iq.json')],[str(release/'test-multi'),str(fixtures),str(backup/'multi-validation')]]
# Measure the staged UI against the current release before activation.
commands.append(['python3',str(root/'beta/native/benchmark_builds.py'),'--build','previous='+str(home/'.local/bin/bsdr'),'--build','candidate='+str(release/'launch'),'--navigation-only','--fps','60','--seconds','2','--repeats','3','--output',str(backup/'performance')])
with (backup/'verification.log').open('w') as log:
    for command in commands:
        print('RUN',command,file=log,flush=True);subprocess.run(command,env=env,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=180)
activation=home/'.local/bin/bsdr';activation.parent.mkdir(parents=True,exist_ok=True);(prefix/'bin').mkdir(exist_ok=True)
current=prefix/'optimized/current';temporary=current.with_name('current.new');temporary.symlink_to('releases/'+stamp);os.replace(temporary,current)
text='#!/bin/sh\nexec '+shlex.quote(str(prefix/'optimized/current/launch'))+' "$@"\n'
temporary=activation.with_name('bsdr.new');temporary.write_text(text);temporary.chmod(0o755);os.replace(temporary,activation)
temporary=prefix/'bin/bsdr.new';temporary.symlink_to('../optimized/current/bin/bsdr');os.replace(temporary,prefix/'bin/bsdr')
shutil.copy2(source/'manifest.json',release/'build-manifest.json')
data={'release':str(release),'backup':str(backup),'binary_sha256':hashlib.sha256((release/'bin/bsdr').read_bytes()).hexdigest(),'defaults':{'adaptive_ui':True,'preallocated_buffers':True,'core_placement':'split','fps_cap':60,'native_mode':True},'dependency_resolution':dependencies}
(release/'installation.json').write_text(json.dumps(data,indent=2)+'\n')
(prefix/'optimized/latest-install.json').write_text(json.dumps(data,indent=2)+'\n')
print(json.dumps(data,indent=2));print('Rollback: python3 '+str(backup/'restore.py'))

subprocess.run(['python3',str(root/'beta/native/install_desktop.py')],check=True)
