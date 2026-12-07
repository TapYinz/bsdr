#!/usr/bin/env python3
"""Apply the bounded Android capture-rate override to the staged DSD source."""
import argparse,pathlib
parser=argparse.ArgumentParser();parser.add_argument('--source',type=pathlib.Path,default=pathlib.Path('/root/Projects/bsdr-android/sources/dsd-neo'));args=parser.parse_args()
p=args.source/'src/io/radio/rtl_sdr_fm.cpp';s=p.read_text();marker='BSDR Android manual capture rate'
if marker not in s:
 start=s.index('optimal_settings(uint32_t freq, int rate) {');point=s.index('    dm->capture_rate_device_forced = 0;',start)+len('    dm->capture_rate_device_forced = 0;')
 patch='''
#ifdef __ANDROID__
    // BSDR Android manual capture rate: reuse the fixed-rate-device decimation and
    // resampling path; preserve the protocol DSP target and actual-rate readback.
    if (const char* text = getenv("BSDR_RTL_CAPTURE_RATE_HZ")) {
        char* end = nullptr;
        unsigned long requested = strtoul(text, &end, 10);
        bool valid = false;
        for (uint32_t allowed : {1024000U, 1536000U, 2048000U, 2400000U, 2560000U, 2880000U, 3200000U})
            if (requested == allowed) valid = true;
        if (!valid || !end || *end != '\\0') {
            LOG_ERROR("BSDR: invalid manual capture rate '%s'.\\n", text);
            return -1;
        }
        capture_rate_hz = static_cast<uint32_t>(requested);
        dm->downsample_passes = rtl_choose_passes_for_actual_rate(capture_rate_hz, dm->rate_in);
        dm->capture_rate_device_forced = 1;
        deliverable_hz = capture_rate_hz;
    }
#endif
'''
 s=s[:point]+patch+s[point:];p.write_text(s)
print('PASS staged Android capture-rate patch')
