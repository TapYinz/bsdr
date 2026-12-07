"""Hide physical RTL hardware in tests; out-of-range device indexes can fall back to 0."""
import pathlib,subprocess

def hide_rtl(env,directory):
    shim=pathlib.Path(directory)/'no-rtl.so'
    code='''#include <stdint.h>
#include <unistd.h>
uint32_t rtlsdr_get_device_count(void) { usleep(250000); return 0; }
int rtlsdr_open(void **device, uint32_t index) { (void)index; *device = 0; return -1; }
'''
    subprocess.run(['cc','-shared','-fPIC','-x','c','-','-o',str(shim)],input=code,text=True,check=True)
    env['LD_PRELOAD']=str(shim)+(':'+env['LD_PRELOAD'] if env.get('LD_PRELOAD') else '')
