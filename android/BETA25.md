# Android beta25 private test build

The production package name is unchanged. The local update uses the beta24 development certificate, version code 25, debugging disabled. The separate preview enables the recorded-IQ fixture and test intents. Do not use a development key for a public release.

## Changes and tests on the OnePlus 7T

- The Aliases status column and Play/Stop now share a hit area. Tapping Muted or Unmuted changes only the selected talkgroup. On-device Demo checks covered portrait and landscape, both toggle directions on two rows, neighboring rows, global mute, and the existing buttons. Preview core self-test returned zero.
- Manual RTL capture retains the selected USB rate. P25 now consumes 48 kHz complex samples after half-band decimation. The previous path fed the CQPSK timing loop at up to 90 kHz. The IQ test verifies output count, tone and block boundaries.
- A standalone Android harness linked the app's receiver objects and libraries. The real RTL2838/R820T was opened through a pre-opened USB descriptor at 854.4875 MHz. Auto and 1.024, 1.536, 2.048, 2.4, 2.56, 2.88 and 3.2 MS/s each decoded SYS 3AB site 027. These were short tests. At 3.2 the first attempt missed site identification and a repeat decoded it with irrecoverable header errors. Several higher rates reported audio errors. Prefer Auto. AAudio opened. Muted recorded-IQ replay produced three nonempty 8 kHz mono WAVs with nonzero samples and reported decoder audio errors. Speaker audibility, extended stability and the complete Android USB permission flow remain unverified.
- The two replacement implementations are in fec/. They are installed only in the staged Android decoder. Local comparison against the original pinned code passed 4096 EDACS frames, all 4160 supported Golay input words and 524288 decode cases. The build retains the edacs_bch ABI. Never infer its implementation from that symbol alone.

## Open release work

The APK still contains mbe_tetraDecodeFrame and tetra_acelp_decode. See ../legal/upstream/mbelib-neo/legal/status.md and ../LICENSING.md for unresolved ETSI table, mixed provenance, patent and source delivery questions. No permission or public release clearance is implied. Keep the old upstream sources and reference recordings out of public bundles until reviewed. Prepare corresponding source from the exact patched tree with build scripts, notices and dependency versions. The test harness and preview use local reference data only.

## Rebuild

Use the ARM64 toolchain described in BUILDING.md. The old beta24 commands are historical. Use a fresh, absolute BSDR_WORKSPACE with the existing sources, prefix and android-arm64.cmake. For example on the retained host, run from the repository root.

```sh
kit=/root/Projects/bsdr-android
export BSDR_WORKSPACE=$(mktemp -d /root/Projects/bsdr-build.XXXXXX)
ln -s "$kit/sources" "$kit/prefix" "$kit/android-arm64.cmake" "$BSDR_WORKSPACE/"
bash android/tests/fec_compare.sh "$kit/sources/dsd-neo"
python3 android/test_capture_plan.py --source "$kit/sources/dsd-neo"
c++ -std=c++17 -O2 android/tests/iq_rate.cpp -o "$BSDR_WORKSPACE/iq-test"
"$BSDR_WORKSPACE/iq-test"
bash android/build-native-7t.sh --unsigned
python3 android/package.py --preview
# For a private update only, use the retained beta keystore explicitly.
BSDR_DEV_KEY="$kit/signing/bsdr-debug.keystore" python3 android/package.py
```

stage_release.py copies and verifies pinned inputs before replacing the two FEC files and patching rate handling. Start a new workspace for new source revisions. Never package a stale beta24 native library. For release signing, use the aligned unsigned output, an owner-controlled, backed-up key and apksigner verify --verbose --print-certs. A different signing identity normally prevents updating the installed beta in place. Do not uninstall without a data migration plan.
