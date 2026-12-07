#!/usr/bin/env python3
"""Summarize accepted offline pipeline data and its limitations."""
import json,pathlib,statistics
root=pathlib.Path(__file__).resolve().parents[2];base=pathlib.Path.home()/'.cache/bsdr/build/variants/pipeline'
ui=json.loads((base/'ui-comparison/results.json').read_text());multi=json.loads((base/'multi-comparison/results.json').read_text())
assert len(ui)==45 and len(multi)==9
labels={'p25p1_cqpsk_vc':'Phase 1 voice','p25p1_cqpsk_cc_simulcast':'Control channel','p25p1_cqpsk_cc_simulcast-navigation':'Control + navigation','idle':'Stopped / idle','spectrum15':'Changing 15Hz spectrum'}
summary={'ui':{},'multi':{}}
def stats(values):return {'median':statistics.median(values),'min':min(values),'max':max(values)}
lines=['BSDR pipeline experiment results - 2026-11-07','','Recommendation: use adaptive UI as an opt-in performance profile. Keep the',
 'new ring-buffer path experimental; no measurable CPU advantage was established.',
 'Installed BSDR and prior PGO/placement artifacts are unchanged. Shared-memory',
 'transport was not introduced: this study did not establish a transport bottleneck.', '',
 'Build: native ISA/A75+A55 tuning, -O3, LTO and freshly trained PGO for changed',
 'app/decoder code, reusing the unchanged private PGO mbelib. All four feature',
 'modes were trained with UI/decode/idle/input/FFT paths; baseline and buffered',
 'multi tests trained real voice/ring/control paths. Final ELF is not instrumented.',
 'The known non-LTO grant/Pulse boundaries are retained. Two existing GCC16.2',
 'Audio Test string-operation warnings remain; isolated Audio Test checks pass.', '',
 'Method: fixed split placement (UI0-3, workers4-7), SCHED_OTHER, schedutil and',
 'full frequency limits unchanged. Temporary config/state, hidden RTL, isolated',
 'Pulse or test-only PCM capture. No physical SDR or host audio. No concurrent',
 'builds/tests during timing. 45 UI runs: 3builds x5cases x3repeats, alternating',
 'order, 100x24PTY, target60FPS, 2s warm-up, 8s measured intervals.',
 'Now Playing is selected explicitly. Native startup otherwise uses Profile Setup.',
 'The 15Hz changing spectrum uses a synthetic --rtl pipe source; its generator',
 'CPU is excluded from BSDR process CPU. Recorded P25 fixtures do not themselves',
 'establish a fresh wideband spectrum; the synthetic probe and native multi UI',
 'smoke check exercise FFT-driven refresh separately.', '',
 'CPU100% means one core. Reference is the existing PGO+split snapshot. Baseline',
 'is the new binary with both features off. Combined enables adaptive UI and',
 'buffers. New buffers are inactive in these single-channel/UI probes, so this',
 'comparison isolates UI behavior within matched new compiler/profile settings.', '',
 'Median CPU use:', 'Case                       Existing PGO    New baseline    Adaptive candidate']
for case,label in labels.items():
 summary['ui'][case]={}
 for build in ['reference','baseline','combined']:
  selected=[r for r in ui if r['fixture']==case and r['build']==build];assert len(selected)==3
  item={k:stats([r[k] for r in selected]) for k in ['cpu_percent','ui_cpu_percent','ui_flushes_per_second','ui_gap_p95_ms']}
  item['max_gap_ms']=max(r['ui_gap_max_ms'] for r in selected)
  item['decode_markers']=[r['decode_markers'] for r in selected]
  if case.endswith('navigation'):
   assert all(r['navigation_keys']==80 and r['navigation_ack_count']==80 for r in selected)
   item['input_p95_ms']=stats([r['navigation_ack_p95_ms'] for r in selected]);item['input_max_ms']=max(r['navigation_ack_max_ms'] for r in selected)
  summary['ui'][case][build]=item
 v=[summary['ui'][case][b]['cpu_percent']['median'] for b in ['reference','baseline','combined']]
 summary['ui'][case]['reduction_vs_matched_baseline_percent']=100*(1-v[2]/v[1]);summary['ui'][case]['reduction_vs_reference_percent']=100*(1-v[2]/v[0])
 lines.append(f'{label:27} {v[0]:8.3f}%       {v[1]:8.3f}%        {v[2]:8.3f}%')
lines+=['','Relative CPU reduction within matched new binary:']
for case,label in labels.items():lines.append(f"  {label}: {summary['ui'][case]['reduction_vs_matched_baseline_percent']:.1f}%.")
lines+=['','Paint cadence is intentionally lower; this is not a claim of higher FPS:']
for case,label in labels.items():
 a=summary['ui'][case]['baseline'];b=summary['ui'][case]['combined'];lines.append(f"  {label}: fixed {a['ui_flushes_per_second']['median']:.2f}/s; adaptive {b['ui_flushes_per_second']['median']:.2f}/s.")
lines+=['  Stale/unchanged views receive about5Hz heartbeat; fresh FFT follows15Hz input.',
 '  Input/resize force redraw at the next original control-loop tick. Decoder/IPC',
 '  polling and audio are not slowed to the paint rate. All240 navigation inputs',
 '  per build were acknowledged by the expected actual page title, not merely',
 '  the next terminal flush. Median per-run95th-percentile acknowledgment:']
for build in ['reference','baseline','combined']:
 d=summary['ui']['p25p1_cqpsk_cc_simulcast-navigation'][build];lines.append(f"  {build}: {d['input_p95_ms']['median']:.2f}ms; worst observed {d['input_max_ms']:.2f}ms.")
lines+=['  These are PTY output acknowledgments, not physical display/input latency.',
 '  Three repetitions and background host activity limit precision; no battery',
 '  life or live-RF throughput guarantee. Do not multiply gains from earlier',
 '  compiler/placement studies with these results.', '', 'Multi-channel buffer comparison (no UI rendering):']
for mode in ['reference','baseline','buffers']:
 selected=[r for r in multi if r['mode']==mode];v=stats([r['cpu_percent'] for r in selected]);summary['multi'][mode]=v
 lines.append(f"  {mode}: median aggregate CPU {v['median']:.3f}%, range {v['min']:.3f}-{v['max']:.3f}%.")
lines+=['  Measured a2s window after four-process startup plus0.5s warm-up; excludes',
 '  fixture generation. Nine complete tests passed actual stereo PCM, grant',
 '  handling, mute, out-of-band checks, lone-call duplication and stop/restart.',
 '  All observed affinity masks and normal scheduling checks passed.', '',
 'Instrumented multi-parent queue counters (whole test lifetime, not2s window):']
for mode in ['baseline','buffers']:
 selected=[r for r in multi if r['mode']==mode];parent=[r['pipeline_stats'][str(r['parent_pid'])+'.json'] for r in selected]
 summary['multi'][mode]['parent_queue_stats']=parent
 for key in ['iq_capacity_growths','iq_compacted_bytes','iq_dropped_blocks','iq_peak_bytes','pcm_dropped_blocks','pcm_peak_blocks']:
  lines.append(f"  {mode} {key}: {[r[key] for r in parent]}.")
lines+=['  Growth events in the IQ processing path fell10to0; baseline compaction was',
 '  already0in this workload. No IQ queue overflows were observed.',
 '  PCM counters are OVERFLOW EVENTS, not comparable lost-sample counts: legacy',
 '  overflow clears a backlog; the SPSC ring rejects one incoming block. Both',
 '  hit their bounded capacity in the fixture. Exact discarded samples, audio',
 '  pacing and queue-age behavior need normalization before promoting rings.',
 '  No zero end-to-end sample-loss or equal audio-fidelity claim is made.',
 '  Preallocation can increase startup memory; whole-app allocation rates were',
 '  not profiled. Ring-only stress verified zero steady-state C++ allocations.', '',
 'Additional correctness checks passed:',
 '  FIFO/wrap/full/empty,500000 concurrent ring transfers, saturated-ring',
 '  mute/unmute and disable/re-enable, adaptive dirty/idle/pressure/input/resize;',
 '  native voice/settings/default mute/WAV, P2stop/restart, Audio Test, actual',
 '  Other-alias PCM, missing-USB multi startup/stop; default make-beta-check.',
 '  Combined native multi UI replay passed real control decoding, FFT-driven',
 '  refresh and IQ ring/core-mask checks:123renders/405skips,32768Bpeak IQ,',
 '  0IQ growth/overflows. Voice dispatch was deliberately muted in this UI smoke;',
 '  two-voice PCM was tested separately by the headless integration tests.', '',
 'Try the recommended UI-only profile (native mode is explicit):',
 str(base/'bsdr-adaptive-split')+' --decode --fps 60',
 'Combined and buffers-only variants remain available for review, not installed.',
 'Use --multi for multi-channel operation. No-argument raw experiment wrappers',
 'can select simulation; pass --decode for the native receiver.', '',
 'Procedure: docs/pipeline-experiment.txt',
 'Raw data: '+str(base/'ui-comparison/results.json'),str(base/'multi-comparison/results.json'),
 'Source/executable hashes: '+str(base/'manifest.json'),
 'Validation/build logs: '+str(base),
 'Installed default, user configuration, governor, audio service and hardware',
 'configuration were not changed. Socket transport remains unchanged pending',
 'separate IPC/pacing profiling rather than assuming a shared-memory win.']
(base/'summary.json').write_text(json.dumps(summary,indent=2)+'\n');(root/'docs/pipeline-results.txt').write_text('\n'.join(lines)+'\n')
print('\n'.join(lines[31:41]));print('Saved',root/'docs/pipeline-results.txt')
