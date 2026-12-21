#!/bin/bash
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
base=${BSDR_WORKSPACE:?Set BSDR_WORKSPACE to a new ARM64 build workspace}
export BSDR_WORKSPACE="$base"
python3 "$here/prepare_sources.py"
if [[ ${1:-} == --prepared-decoder ]]; then
    shift
    decoder="$base/sources/dsd-neo"
    cmp "$here/fec/edacs.c" "$decoder/src/protocol/edacs/edacs-bch3.c"
    cmp "$here/fec/Golay24.hpp" "$decoder/include/dsd-neo/fec/Golay24.hpp"
else
    python3 "$here/stage_release.py" "$base"
    decoder="$base/release-dsd"
fi
cmake -S "$here/native" -B "$base/native-build" -G Ninja \
 -DCMAKE_TOOLCHAIN_FILE="$base/android-arm64.cmake" -DCMAKE_HAVE_LIBC_PTHREAD=1 -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
 -DBSDR_PORTED_BETA="$base/ported-beta" -DCMAKE_PREFIX_PATH="$base/prefix" -DBSDR_DSD_SOURCE="$decoder" \
 -DFETCHCONTENT_SOURCE_DIR_DSD_PFFFT="$base/sources/dsd_pffft-src" \
 -DFETCHCONTENT_SOURCE_DIR_DSD_TETRA_CRYPTO="$base/sources/dsd_tetra_crypto-src" \
 -DOPENSSL_ROOT_DIR="$base/prefix" -DOPENSSL_USE_STATIC_LIBS=TRUE \
 -DOPENSSL_CRYPTO_LIBRARY="$base/prefix/lib/libcrypto.a" \
 -DOPENSSL_SSL_LIBRARY="$base/prefix/lib/libssl.a" \
 -DOPENSSL_INCLUDE_DIR="$base/prefix/include" \
 -DLIBSNDFILE_LIBRARY="$base/prefix/lib/libsndfile.a" \
 -DLIBSNDFILE_INCLUDE_DIR="$base/prefix/include"
cmake --build "$base/native-build" --target bsdr_android -j2
python3 "$here/package.py" "$@"
