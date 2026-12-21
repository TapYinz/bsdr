"""Link the receiver test with the same Android objects and libraries as the APK."""
from pathlib import Path
import subprocess,sys,shlex
build=Path(sys.argv[1]).resolve()
commands=subprocess.check_output(['ninja','-t','commands','bsdr_android'],cwd=build,text=True).splitlines()
compiler=shlex.split(next(c for c in commands if c.endswith('/bridge.cpp')))
test=Path(__file__).resolve().with_name('live_receiver.cpp')
args=compiler[:compiler.index('-MD')]+['-I'+str(build.parent/'ported-beta'),'-c',str(test),'-o','live.o']
subprocess.run(args,cwd=build,check=True)
link=shlex.split(commands[-1].split(' && ')[1])
link=[s for s in link if s not in ('-shared','-Wl,-soname,libbsdr_android.so')]
link[link.index('-o')+1]='live'
link[link.index('CMakeFiles/bsdr_android.dir/bridge.cpp.o')]='live.o'
subprocess.run(link,cwd=build,check=True)
