#!/bin/bash
set -euo pipefail
base=/root/Projects/bsdr-android
kit=/root/Projects/SDR/touch-ui
sysroot=$kit/android-ndk-r25b/toolchains/llvm/prebuilt/linux-x86_64/sysroot
mkdir -p "$base/prefix" "$base/sources"
cp "$kit/android-arm64.cmake" "$base/android-arm64.cmake"
cat >> "$base/android-arm64.cmake" <<EOF
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_FLAGS_INIT "-DANDROID -D__ANDROID__ -O2 -march=armv8-a -mtune=cortex-a76")
set(CMAKE_CXX_FLAGS_INIT "-DANDROID -D__ANDROID__ -O2 -march=armv8-a -mtune=cortex-a76")
set(CMAKE_FIND_ROOT_PATH "$base/prefix" "$sysroot")
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
EOF
cd "$base/sources"
if [ ! -d openssl-3.5.4 ]; then
 curl -fL --retry 2 --connect-timeout 20 --max-time 240 https://github.com/openssl/openssl/releases/download/openssl-3.5.4/openssl-3.5.4.tar.gz -o openssl.tar.gz
 tar xf openssl.tar.gz
fi
if [ ! -f "$base/prefix/lib/libcrypto.a" ]; then
 cd openssl-3.5.4
 if [ ! -f Makefile ]; then ./Configure linux-aarch64 no-shared no-tests no-apps no-asm --prefix="$base/prefix" --libdir=lib "CC=$kit/android-compiler/c" AR=/usr/bin/ar RANLIB=/usr/bin/ranlib; fi
 make -j4 build_libs AR=/usr/bin/ar RANLIB=/usr/bin/ranlib
 make install_dev AR=/usr/bin/ar RANLIB=/usr/bin/ranlib
 cd ..
fi
if [ ! -d libsndfile-1.2.2 ]; then
 curl -fL --retry 2 --connect-timeout 20 --max-time 180 https://github.com/libsndfile/libsndfile/releases/download/1.2.2/libsndfile-1.2.2.tar.xz -o sndfile.tar.xz
 tar xf sndfile.tar.xz
fi
cmake -S libsndfile-1.2.2 -B "$base/sndfile-build" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$base/android-arm64.cmake" -DCMAKE_INSTALL_PREFIX="$base/prefix" -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_SHARED_LIBS=OFF -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DENABLE_EXTERNAL_LIBS=OFF -DENABLE_MPEG=OFF
cmake --build "$base/sndfile-build" -j2
cmake --install "$base/sndfile-build"
cmake -S mbelib-neo -B "$base/mbe-build" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$base/android-arm64.cmake" -DCMAKE_INSTALL_PREFIX="$base/prefix" -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DMBELIB_BUILD_TESTS=OFF -DMBELIB_BUILD_EXAMPLES=OFF -DMBELIB_ENABLE_NATIVE=OFF -DMBELIB_ENABLE_LTO=OFF -DMBELIB_WARNINGS_AS_ERRORS=OFF
cmake --build "$base/mbe-build" -j2
cmake --install "$base/mbe-build"
