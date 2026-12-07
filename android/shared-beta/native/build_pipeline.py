#!/usr/bin/env python3
"""Build an isolated, retrained PGO/LTO pipeline experiment; never installs."""
import argparse,pathlib,subprocess,shlex,hashlib,json
p=argparse.ArgumentParser(description=__doc__);p.add_argument('stage',choices=['generate','use']);a=p.parse_args()
root=pathlib.Path(__file__).resolve().parents[2];home=pathlib.Path.home()
variants=home/'.cache/bsdr/build/variants';base=variants/'pipeline';base.mkdir(exist_ok=True)
runtime=home/'.local/share/bsdr';profile=base/'profiles';profile.mkdir(exist_ok=True)
module=base/'lib/core-placement.so';module.parent.mkdir(exist_ok=True)
temporary=module.with_suffix('.so.tmp')
subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-fPIC','-shared',str(root/'beta/native/core_placement.c'),'-o',str(temporary),'-ldl','-pthread'],check=True)
temporary.replace(module)
if a.stage=='generate':
    for path in profile.rglob('*.gcda'):path.unlink()
elif not any(profile.rglob('*.gcda')):raise SystemExit('Train the generate build before using profiles.')
flags='-march=native -mtune=cortex-a75.cortex-a55 '+(f'-fprofile-generate={profile} -fprofile-update=atomic' if a.stage=='generate' else f'-fprofile-use={profile} -fprofile-correction -fprofile-partial-training')
codec=runtime/'optimized/current'
if not (codec/'lib/cmake/mbe-neo').exists():codec=variants/'pgo/prefix'
prefixes=[codec,runtime/'native-deps',runtime/'native-deps/usr',runtime/'rtl-runtime/usr']
subprocess.run(['cmake','-S',str(root/'beta/native'),'-B',str(base/'native'),'-G','Ninja',
    '-DCMAKE_BUILD_TYPE=Release','-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON',
    '-DCMAKE_JOB_POOLS=pipeline_link=1','-DCMAKE_JOB_POOL_LINK=pipeline_link',
    '-DCMAKE_C_FLAGS='+flags,'-DCMAKE_CXX_FLAGS='+flags,'-DCMAKE_EXE_LINKER_FLAGS=-flto=2',
    '-DBSDR_DECODER_SOURCE='+str(home/'.cache/bsdr/sources/dsd-neo'),
    '-DCMAKE_PREFIX_PATH='+';'.join(map(str,prefixes)),
    '-Dmbe-neo_DIR='+str(codec/'lib/cmake/mbe-neo'),
    '-DLIBSNDFILE_LIBRARY=/usr/lib/aarch64-linux-gnu/libsndfile.so.1',
    '-DLIBSNDFILE_INCLUDE_DIR='+str(runtime/'native-deps/usr/include')],check=True)
subprocess.run(['cmake','--build',str(base/'native'),'--target','bsdr','bsdr_multi_test','bsdr_other_alias_test','-j2'],check=True)
for target in ['bsdr','bsdr_multi_test','bsdr_other_alias_test']:
 for mode,ui,buffers in [('baseline',0,0),('adaptive',1,0),('buffers',0,1),('combined',1,1)]:
  for placement in ['auto','split']:
   path=base/(target+'-'+mode+'-'+placement)
   path.write_text('#!/bin/sh\nexport BSDR_ADAPTIVE_UI='+str(ui)+' BSDR_PREALLOC_BUFFERS='+str(buffers)+' BSDR_CORE_PLACEMENT='+placement+'\nunset BSDR_PLACEMENT_ALLOWED\n'+
    'export LD_LIBRARY_PATH='+shlex.quote(str(codec/'lib')+':'+str(runtime/'lib'))+'${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\n'+
    'export LD_PRELOAD='+shlex.quote(str(module))+'${LD_PRELOAD:+:$LD_PRELOAD}\n'+
    'exec '+shlex.quote(str(base/'native/bin'/target))+' "$@"\n')
   path.chmod(0o755)
if a.stage=='use':
    files=[p for p in (root/'beta').rglob('*') if p.suffix in ['.cpp','.hpp','.c','.h']]
    files+=[root/'beta/native/audio_access.py']
    files+=[base/'native/bin'/n for n in ['bsdr','bsdr_multi_test','bsdr_other_alias_test']]
    manifest={'sha256':{str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in files},'codec_prefix':str(codec.resolve()),'stage':'use','flags':flags}
    (base/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
print('Prepared pipeline',a.stage,'build in',base)
