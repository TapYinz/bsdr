# Android beta61 build notes

The tag contains the Android app, native receiver snapshot, tests, and packaging scripts. The release asset `bsdr-beta61-decoder-sources.tar.xz` contains the **already patched** decoder sources, the linked dependency source trees apart from OpenSSL, and the ARM64 CMake toolchain file. See `build-deps-7t.sh` for OpenSSL 3.5.4 and static dependency setup. The compiler kit and signing key are external.

Use a new absolute workspace on the ARM64 development host with the kit described below. Extract the decoder archive there and supply the prepared static libraries under `prefix/` and OpenSSL sources under `sources/openssl-3.5.4/`. From the repository root run the following commands.

```sh
export BSDR_WORKSPACE=/absolute/path/to/workspace
bash android/build-native-7t.sh --prepared-decoder --unsigned
```

The prepared option skips patching a second time. The default path still expects the original pinned inputs described in [the beta25 notes](BETA25.md). Sign the aligned unsigned APK with your own key for a separate installation. A different signing certificate cannot update an existing installation in place.

`stage_release.py` applies `without-tetra.patch` to the Android copy after the FEC and IQ patches. This drops the protocol target, dispatch, synchronization, receiver startup and reset calls, dedicated modulation and crypto paths, and mode selection. `native/mbe_android.cmake` removes the TETRA codec and codebook objects from a private copy of the static archive. The shared toolchain stays untouched. Section garbage collection discards unreferenced helpers. Packaging checks the unstripped library for TETRA references. Licensing notices remain in the APK.

The retained native library and the signed APK match [the beta61 record](releases/beta61.json). Repackaging with that library reproduced all 44 APK payload files outside the signing metadata. A clean build on another machine has not been verified. The beta24 record below documents the original kit.

# Android beta24 build record

## Existing environment

Deployment target: Android/Bionic `arm64-v8a`, min API 28, target/compile API 34. Validation device: OnePlus 7T HD1901, Android 16/API 36.

The existing build host is Linux ARM64 inside the 7T's Kali chroot. Its build workspace is `/root/Projects/bsdr-android`; the retained kit is `/root/Projects/SDR/touch-ui`. The retained compiler wrapper scripts are in [toolchain/](toolchain/); their absolute paths describe the verified host and must be adapted for another setup. The kit uses native Clang 21 with the NDK r25b Android sysroot/libc++ headers and compiler wrappers. Java packaging needs JDK tools, the Android 34 platform jar, D8, aapt, zipalign, apksigner and keytool. The Google x86_64 NDK compiler executables are not run on that ARM64 host.

The verified development build uses `-O2 -march=armv8-a -mtune=cortex-a76`, static dependencies and C++17 staging for the kit's libc++ headers. LTO/PGO tuning was not introduced for this publication: it distributes the existing verified artifact unchanged. No Linux receiver binary was rebuilt or replaced.

## Workspace and commands

The build scripts contain the development paths above. Review and adapt those paths for another host; the retained cross kit is required. This is documentation of the working environment, not a claim of a verified portable bootstrap.

1. Stage this repository under `$base/project`, where `base=/root/Projects/bsdr-android` in the current scripts.
2. Supply the retained compiler wrappers and Android sysroot under the kit path. The release's decoder-source archive includes the workspace's `android-arm64.cmake`; its absolute paths must match or be adjusted.
3. Extract the decoder-source archive under `$base`, producing `sources/dsd-neo`, `sources/mbelib-neo`, `sources/libsndfile-1.2.2`, `sources/dsd_pffft-src` and `sources/dsd_tetra_crypto-src`. The decoder includes the staged Android patch. Test-recording fixtures and build products are excluded.
4. `build-deps-7t.sh` obtains OpenSSL **3.5.4** and libsndfile **1.2.2** from their named upstream release URLs and builds the static dependencies. Review its prerequisites before running it.
5. With the cross kit in place, run:

   ```sh
   bash /root/Projects/bsdr-android/project/android/build-deps-7t.sh
   bash /root/Projects/bsdr-android/project/android/build-native-7t.sh
   ```

`prepare_sources.py` stages `android/shared-beta` when present, otherwise the terminal `beta` tree. The original release source archive retains the unmodified build-workspace layout. The repository copy adds snapshot selection so that a newer terminal tree cannot silently change this Android version.

`package.py` compiles Java/resources, embeds `libbsdr_android.so`, checks runtime dependencies, zip-aligns and signs the APK. A local development keystore is created if absent. The original private signing key is deliberately **not distributed**: a newly signed build will not necessarily update an existing installation. Preserve your own signing key if you want future updates under the same certificate.

## Artifact verification

The published APK was retrieved from the device's retained beta24 download and matched the saved build/install SHA-256. `apksigner verify --verbose --print-certs` succeeded; the APK uses signature scheme v3. `aapt dump badging` reported `org.tapyinz.bsdr`, version code 24, version name `0.3.0-android-beta24`, min API 28 and target API 34. ZIP integrity passed.

The embedded native library hash matches the saved build record:

```text
10d7ee50f39054b7135441225a9f206787f5c424434395174652e6d6c6ef2387
```

The original dependency build pins and licensing findings are documented in the retained build scripts and root `LICENSING.md`. The source archives preserve the retained application/build-workspace and decoder/dependency sources. OpenSSL's upstream 3.5.4 source is obtained by `build-deps-7t.sh`; Android SDK/NDK and compiler toolchains are prerequisites rather than bundled release assets. This publication is not a new from-scratch reproduction or a new live-radio validation.
