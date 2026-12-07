#!/usr/bin/env python3
"""Build isolated benchmark variants; never installs the production launcher."""
import argparse, os, pathlib, subprocess

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('variant', choices=['generic', 'tuned', 'pgo'])
p.add_argument('--stage', choices=['generate', 'use'], default='generate')
p.add_argument('--jobs', type=int, default=2)
a = p.parse_args()
home = pathlib.Path.home()
root = pathlib.Path(__file__).resolve().parents[2]
cache = home / '.cache/bsdr'
runtime = home / '.local/share/bsdr'
base = cache / 'build/variants' / a.variant
prefix = base / 'prefix'
base.mkdir(parents=True, exist_ok=True)
flags = '-march=armv8-a -mtune=generic' if a.variant == 'generic' else '-march=native -mtune=cortex-a75.cortex-a55'
if a.variant == 'pgo':
    profile = base / 'profiles'
    profile.mkdir(exist_ok=True)
    if a.stage == 'generate':
        # A new instrumented build starts a new training cycle. Individual
        # replay processes then merge their counters without rebuilding.
        for stale in profile.rglob('*.gcda'):
            stale.unlink()
    elif not any(profile.rglob('*.gcda')):
        raise SystemExit('No training profiles: build --stage generate and run the replay training first.')
    flags += (f' -fprofile-generate={profile} -fprofile-update=atomic' if a.stage == 'generate'
              else f' -fprofile-use={profile} -fprofile-correction -fprofile-partial-training')
common = ['-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON',
          '-DCMAKE_JOB_POOLS=variant_link=1', '-DCMAKE_JOB_POOL_LINK=variant_link',
          '-DCMAKE_EXE_LINKER_FLAGS=-flto='+str(a.jobs),
          '-DCMAKE_SHARED_LINKER_FLAGS=-flto='+str(a.jobs),
          '-DCMAKE_C_FLAGS=' + flags, '-DCMAKE_CXX_FLAGS=' + flags]
def run(args):
    subprocess.run(args, check=True)
run(['cmake', '-S', str(cache/'sources/mbelib-neo'), '-B', str(base/'mbe'), *common,
     '-DCMAKE_INSTALL_PREFIX='+str(prefix), '-DMBELIB_BUILD_EXAMPLES=OFF',
     '-DMBELIB_WARNINGS_AS_ERRORS=OFF', '-DMBELIB_ENABLE_NATIVE=OFF'])
run(['cmake', '--build', str(base/'mbe'), '--target', 'mbe-shared', 'mbe-static', '-j', str(a.jobs)])
run(['cmake', '--install', str(base/'mbe')])
run(['cmake', '-S', str(root/'beta/native'), '-B', str(base/'native'), *common,
     '-DBSDR_DECODER_SOURCE='+str(cache/'sources/dsd-neo'),
     '-DCMAKE_PREFIX_PATH='+ ';'.join(map(str,[prefix,runtime/'native-deps',runtime/'native-deps/usr',runtime/'rtl-runtime/usr'])),
     '-DLIBSNDFILE_LIBRARY=/usr/lib/aarch64-linux-gnu/libsndfile.so.1',
     '-DLIBSNDFILE_INCLUDE_DIR='+str(runtime/'native-deps/usr/include')])
run(['cmake', '--build', str(base/'native'), '--target', 'bsdr', '-j', str(a.jobs)])
launcher = base/'bsdr'
import shlex
libs = ':'.join(map(str,[prefix/'lib',runtime/'lib']))
launcher.write_text('#!/bin/sh\nexport LD_LIBRARY_PATH='+shlex.quote(libs)+'${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\nexec '+shlex.quote(str(base/'native/bin/bsdr'))+' "$@"\n')
launcher.chmod(0o755)
print('Prepared:',launcher)
