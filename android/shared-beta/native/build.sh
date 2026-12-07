#!/bin/sh
# Rebuild the native decoder and install a user-local BSDR runtime.
set -eu
project=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cache=${XDG_CACHE_HOME:-$HOME/.cache}/bsdr
prefix=${XDG_DATA_HOME:-$HOME/.local/share}/bsdr
if [ "${1:-}" != "--legacy" ]; then
    exec python3 "$project/beta/native/build_integrated.py" "$@"
fi
shift
sources=$cache/sources
build=$cache/build/native
if [ ! -d "$sources/dsd-neo" ] || [ ! -d "$sources/mbelib-neo" ]; then
    echo 'Native sources are missing. See docs/bsdr-native.txt for the pinned source versions.' >&2
    exit 1
fi
cmake -S "$sources/mbelib-neo" -B "$cache/build/mbelib-neo" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix/native-deps" \
    -DMBELIB_BUILD_EXAMPLES=OFF -DMBELIB_WARNINGS_AS_ERRORS=OFF -DMBELIB_ENABLE_NATIVE=OFF
cmake --build "$cache/build/mbelib-neo" -j 4
cmake --install "$cache/build/mbelib-neo"
cmake -S "$project/beta/native" -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DBSDR_DECODER_SOURCE="$sources/dsd-neo" \
    -DCMAKE_PREFIX_PATH="$prefix/native-deps;$prefix/native-deps/usr;$prefix/rtl-runtime/usr" \
    -DLIBSNDFILE_LIBRARY=/usr/lib/aarch64-linux-gnu/libsndfile.so.1 \
    -DLIBSNDFILE_INCLUDE_DIR="$prefix/native-deps/usr/include"
cmake --build "$build" --target bsdr -j 4
"$project/beta/native/install.sh" --legacy
