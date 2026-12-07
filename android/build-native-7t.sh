#!/bin/bash
set -euo pipefail
base=/root/Projects/bsdr-android
python3 "$base/project/android/prepare_sources.py"
python3 "$base/project/android/patch_decoder.py"
cmake -S "$base/project/android/native" -B "$base/native-build" -G Ninja \
 -DCMAKE_TOOLCHAIN_FILE="$base/android-arm64.cmake" -DCMAKE_HAVE_LIBC_PTHREAD=1 -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
 -DBSDR_PORTED_BETA="$base/ported-beta" -DCMAKE_PREFIX_PATH="$base/prefix" -DBSDR_DSD_SOURCE="$base/sources/dsd-neo" \
 -DFETCHCONTENT_SOURCE_DIR_DSD_PFFFT="$base/sources/dsd_pffft-src" \
 -DFETCHCONTENT_SOURCE_DIR_DSD_TETRA_CRYPTO="$base/sources/dsd_tetra_crypto-src" \
 -DOPENSSL_ROOT_DIR="$base/prefix" -DOPENSSL_USE_STATIC_LIBS=TRUE \
 -DOPENSSL_CRYPTO_LIBRARY="$base/prefix/lib/libcrypto.a" \
 -DOPENSSL_SSL_LIBRARY="$base/prefix/lib/libssl.a" \
 -DOPENSSL_INCLUDE_DIR="$base/prefix/include" \
 -DLIBSNDFILE_LIBRARY="$base/prefix/lib/libsndfile.a" \
 -DLIBSNDFILE_INCLUDE_DIR="$base/prefix/include"
cmake --build "$base/native-build" --target bsdr_android -j2
python3 "$base/project/android/package.py"
