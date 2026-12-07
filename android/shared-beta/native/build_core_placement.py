#!/usr/bin/env python3
"""Snapshot the existing PGO build with auto/split placement launchers."""
import hashlib, json, pathlib, shlex, shutil, subprocess
root=pathlib.Path(__file__).resolve().parents[2]
home=pathlib.Path.home()
variants=home/'.cache/bsdr/build/variants'
base=variants/'placement'
(base/'bin').mkdir(parents=True,exist_ok=True)
(base/'lib').mkdir(exist_ok=True)
names=['bsdr','bsdr_multi_test','bsdr_other_alias_test']
for name in names:
    shutil.copy2(variants/'pgo/native/bin'/name,base/'bin'/name)
source=variants/'pgo/native/bin/bsdr'
codec=variants/'pgo/prefix/lib/libmbe-neo.so.2.6.5'
shutil.copy2(codec,base/'lib'/codec.name)
for name in ['libmbe-neo.so','libmbe-neo.so.2']:
    path=base/'lib'/name
    if path.is_symlink():path.unlink()
    path.symlink_to(codec.name)
module=base/'lib/core-placement.so'
temporary=module.with_suffix('.so.tmp')
subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-fPIC','-shared',
                str(root/'beta/native/core_placement.c'),'-o',str(temporary),'-ldl','-pthread'],check=True)
temporary.replace(module)
libraries=str(base/'lib')+':'+str(home/'.local/share/bsdr/lib')
for name in names:
    for mode in ['auto','split']:
        wrapper=base/(name+'-'+mode)
        wrapper.write_text('#!/bin/sh\nexport BSDR_CORE_PLACEMENT='+mode+'\nunset BSDR_PLACEMENT_ALLOWED\n'+
            'export LD_LIBRARY_PATH='+shlex.quote(libraries)+'${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\n'+
            'export LD_PRELOAD='+shlex.quote(str(module))+'${LD_PRELOAD:+:$LD_PRELOAD}\n'+
            'exec '+shlex.quote(str(base/'bin'/name))+' "$@"\n')
        wrapper.chmod(0o755)
manifest={'base':'PGO snapshot; exact same executable/libraries for both placement modes',
          'sha256':{str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in [source,base/'bin/bsdr',base/'lib'/codec.name,base/'lib/core-placement.so']}}
(base/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
print('Prepared',base/'bsdr-auto','and',base/'bsdr-split')
