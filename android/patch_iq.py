"""Patch only staged Android sources. Require the matching DSD-neo layout."""
from pathlib import Path
import sys,shutil
source=Path(sys.argv[1])
def edit(path,old,new):
    p=source/path
    s=p.read_text()
    if s.count(old)!=1: raise ValueError((path,old))
    p.write_text(s.replace(old,new))
state='include/dsd-neo/dsp/demod_state.h'
radio='src/io/radio/rtl_sdr_fm.cpp'
pipeline='src/dsp/demod_pipeline.cpp'
edit(state,'int capture_rate_device_forced;', '''int capture_rate_device_forced;
    int bsdr_input_hz, bsdr_clock, bsdr_pos;
    float bsdr_iq[32][2];''')
edit(radio,'    return out_rate;\n}\n\n/* Move the capture', '''    demod.bsdr_input_hz = 0;
    if (getenv("BSDR_RTL_CAPTURE_RATE_HZ") && demod.rate_in == 48000 &&
        demod.post_downsample <= 1 && out_rate > 48000 && out_rate <= 96000) {
        demod.bsdr_input_hz = out_rate;
        return 48000;
    }
    return out_rate;
}

/* Move the capture''')
edit(radio,'    int capture_rate_device_forced;', '    int capture_rate_device_forced;\n    int bsdr_input_hz;')
for stmt,extra in [('snapshot.rate_out = demod.rate_out;', 'snapshot.bsdr_input_hz = demod.bsdr_input_hz;'),
                   ('demod.rate_out = snapshot->rate_out;', 'demod.bsdr_input_hz = snapshot->bsdr_input_hz;')]:
    edit(radio,stmt,stmt+'\n    '+extra)
shutil.copyfile(Path(__file__).with_name('iq_rate.hpp'),source/'src/dsp/iq_rate.hpp')
edit(pipeline,'static void\nhalfband_reset_state(struct demod_state* d) {','''#include "iq_rate.hpp"
static void
halfband_reset_state(struct demod_state* d) {
    d->bsdr_clock = d->bsdr_pos = 0;
    DSD_MEMSET(d->bsdr_iq, 0, sizeof(d->bsdr_iq));''')
edit(pipeline,'    full_demod_apply_halfband_decimation(d);','    full_demod_apply_halfband_decimation(d);\n    bsdr_iq::process(d);')
