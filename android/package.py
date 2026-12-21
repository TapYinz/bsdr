#!/usr/bin/env python3
"""Build the Java/resources shell and sign a local arm64 Android APK."""
import pathlib,subprocess,zipfile,hashlib,json,shutil,os
import argparse
parser=argparse.ArgumentParser();parser.add_argument("--check-shell",action="store_true");mode=parser.add_mutually_exclusive_group()
mode.add_argument("--preview",action="store_true")
mode.add_argument("--unsigned",action="store_true",help="Build a non-debuggable APK for offline signing")
args=parser.parse_args()
root=pathlib.Path(__file__).resolve().parent;project=root.parent;base=pathlib.Path(os.getenv('BSDR_WORKSPACE',root.parents[1]))
tools=pathlib.Path(os.environ.get('BSDR_ANDROID_TOOLS','/root/Projects/android-tools'))
import tempfile
work=tempfile.TemporaryDirectory(prefix='java-build-',dir=base)
build=pathlib.Path(work.name)
(build/'classes').mkdir(exist_ok=True);(build/'dex').mkdir(exist_ok=True)
jar=tools/'android34.jar';sources=sorted((root/'java').rglob('*.java'))
import re
vendor=(base/'sources/dsd-neo/android/third_party/librtlsdr/src/librtlsdr.c').read_text().split('known_devices[] = {',1)[1].split('};',1)[0]
pairs=re.findall(r'\{\s*(0x[0-9a-fA-F]+),\s*(0x[0-9a-fA-F]+)',vendor);assert len(pairs)>10
ids=build/'RtlIds.java';ids.write_text('package org.tapyinz.bsdr; final class RtlIds {static final int[][] PAIRS={'+','.join('{'+a+','+b+'}' for a,b in pairs)+'};}')
sources.append(ids)
subprocess.run(['javac','--release','8','-classpath',str(jar),'-d',str(build/'classes'),*map(str,sources)],check=True)
with zipfile.ZipFile(build/'classes.jar','w') as archive:
 for p in (build/'classes').rglob('*.class'):archive.write(p,str(p.relative_to(build/'classes')))
subprocess.run(['java','-cp',str(tools/'r8.jar'),'com.android.tools.r8.D8','--min-api','28','--lib',str(jar),'--output',str(build/'dex'),str(build/'classes.jar')],check=True)
resources=build/'res';shutil.rmtree(resources,ignore_errors=True);shutil.copytree(root/'res',resources)
res=resources/'drawable-nodpi';res.mkdir(parents=True,exist_ok=True);shutil.copy2(project/'Img/bsdr-logo.png',res/'bsdr_logo.png')
assets=build/'assets';shutil.copytree(root/'assets',assets,dirs_exist_ok=True);(assets/'profiles').mkdir(parents=True,exist_ok=True);(assets/'licenses').mkdir(exist_ok=True)
for p in (root/'shared-beta/config/profiles').iterdir():
 if p.suffix in ('.ini','.tsv'):shutil.copy2(p,assets/'profiles'/p.name)
license_roots=[(project,'BSDR'),(base/'sources/dsd-neo','DSD-neo'),(base/'sources/mbelib-neo','mbelib-neo'),(base/'sources/openssl-3.5.4','OpenSSL'),(base/'sources/libsndfile-1.2.2','libsndfile'),(base/'sources/dsd_pffft-src','PFFFT'),(base/'sources/dsd-neo/android/third_party/libusb','libusb'),(base/'sources/dsd-neo/android/third_party/librtlsdr','librtlsdr')]
for directory,label in license_roots:
 if directory.exists():
  for p in directory.iterdir():
   if p.is_file() and p.name.upper().startswith(('LICENSE','COPYING','NOTICE','AUTHORS')):shutil.copy2(p,assets/'licenses'/(label+'-'+p.name))
for p in (project/'LICENSES').glob('*'):shutil.copy2(p,assets/'licenses'/('BSDR-'+p.name))
shutil.copy2(project/'LICENSING.md',assets/'licenses/LICENSING.md')
for dep in ('dsd-neo','mbelib-neo'):
 directory=base/'sources'/dep
 for notice in ['THIRD_PARTY.md','COPYRIGHT','legal/status.md']:
  if (directory/notice).is_file():shutil.copy2(directory/notice,assets/'licenses'/(dep+'-'+pathlib.Path(notice).name))
 for notice in (directory/'LICENSES').glob('*'):
  if notice.is_file():shutil.copy2(notice,assets/'licenses'/(dep+'-'+notice.name))
if args.preview:
 (assets/'fixtures').mkdir(exist_ok=True)
 for name in ['p25p1_cqpsk_vc.iq','p25p1_cqpsk_vc.iq.json']:shutil.copy2(base/'sources/dsd-neo/tests/fixtures/iq'/name,assets/'fixtures'/name)
manifest=root/'AndroidManifest.xml'
if args.preview:
 manifest=build/'preview/AndroidManifest.xml';manifest.parent.mkdir(exist_ok=True);manifest.write_text((root/'AndroidManifest.xml').read_text().replace('android:debuggable="false"','android:debuggable="true"').replace('package="org.tapyinz.bsdr"','package="org.tapyinz.bsdr.preview"').replace('android:name=".MainActivity"','android:name="org.tapyinz.bsdr.MainActivity"').replace('android:label="BSDR"','android:label="BSDR Preview"'))
subprocess.run(['aapt','package' ,'-f','-M',str(manifest),'-S',str(build/'res'),'-A',str(assets),'-I',str(jar),'-F',str(build/'resources.apk')],check=True)
if args.check_shell:print('PASS Android Java/D8/manifest/resources shell');raise SystemExit(0)
lib=base/'native-build/libbsdr_android.so';assert lib.exists(),lib
# Fail closed on a stale decoder from an earlier workspace.
symbols=subprocess.check_output(['nm','-C',str(lib)],text=True)
if 'dsd_engine_run_with_lifecycle' not in symbols or 'tetra' in symbols.lower() or b'tetra' in lib.read_bytes().lower():
 raise SystemExit('Expected an unstripped BSDR receiver without TETRA. Rebuild the Android native library.')
elf=subprocess.check_output(['readelf','-d',str(lib)],text=True)
import re
needed=re.findall(r'NEEDED.*\[([^]]+)\]',elf)
allowed={'libc.so','libm.so','libdl.so','liblog.so','libandroid.so','libaaudio.so','libz.so'}
if set(needed)-allowed:raise SystemExit('Unexpected native runtime dependencies: '+str(needed))
unsigned=build/'unsigned.apk'
with zipfile.ZipFile(build/'resources.apk') as source,zipfile.ZipFile(unsigned,'w',compression=zipfile.ZIP_DEFLATED) as out:
 for item in source.infolist():out.writestr(item,source.read(item.filename))
 out.write(build/'dex/classes.dex','classes.dex');out.write(lib,'lib/arm64-v8a/libbsdr_android.so')
subprocess.run(['zipalign','-f','4',str(unsigned),str(build/'aligned.apk')],check=True)
dist=base/'dist';dist.mkdir(exist_ok=True)
suffix='-preview' if args.preview else '-unsigned' if args.unsigned else ''
apk=dist/('BSDR-Android-arm64-beta57'+suffix+'.apk')
if args.unsigned:
 shutil.copyfile(build/'aligned.apk',apk)
else:
 key=pathlib.Path(os.getenv('BSDR_DEV_KEY',base/'signing/bsdr-debug.keystore'))
 if 'BSDR_DEV_KEY' in os.environ and not key.is_file():raise SystemExit('Specified development keystore is missing')
 key.parent.mkdir(exist_ok=True)
 if not key.exists():subprocess.run(['keytool','-genkeypair','-keystore',str(key),'-storepass','android','-keypass','android','-alias','androiddebugkey','-dname','CN=BSDR Development,O=BSDR,C=US','-keyalg','RSA','-keysize','2048','-validity','10000'],check=True)
 subprocess.run(['apksigner','sign','--ks',str(key),'--ks-pass','pass:android','--key-pass','pass:android','--out',str(apk),str(build/'aligned.apk')],check=True)
 subprocess.run(['apksigner','verify','--verbose',str(apk)],check=True)
badging=subprocess.check_output(['aapt','dump','badging',str(apk)],text=True)
if ('application-debuggable' in badging)!=args.preview:raise SystemExit('Unexpected debug setting')
print(badging.splitlines()[0])
(dist/('build'+suffix+'.json')).write_text(json.dumps({'package':'org.tapyinz.bsdr.preview' if args.preview else 'org.tapyinz.bsdr','abi':'arm64-v8a','min_api':28,'target_api':34,'apk':apk.name,'sha256':hashlib.sha256(apk.read_bytes()).hexdigest(),'native_sha256':hashlib.sha256(lib.read_bytes()).hexdigest(),'native_dependencies':needed,'mode':'Native BSDR terminal + touch keys, in-process DSD P25 decoder, Android USB FD and AAudio','signing':'unsigned' if args.unsigned else 'Development certificate; not a production release key'},indent=2)+'\n')
print(apk)
