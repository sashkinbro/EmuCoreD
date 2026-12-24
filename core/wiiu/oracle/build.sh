#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the development tools for the device's shell: bash core/wiiu/oracle/build.sh [folder]
set -e
here="$(cd "$(dirname "$0")/.." && pwd)"; root="$(cygpath -m "$here")"
work="${EMUCORED_WIIU_WORK_DIR:-$(echo "$root" | cut -d: -f1):/ecwiiu-build}"
out="${1:-$work/oracle}"
sdk="$(cygpath -m "${ANDROID_HOME:-$LOCALAPPDATA/Android/Sdk}")"
ndk="$sdk/ndk/29.0.14206865"; cmake="$sdk/cmake/3.30.5/bin"
# a folder configured for sources that have moved is of no use
grep -qsiF "CMAKE_HOME_DIRECTORY:INTERNAL=$root/ecd" "$out/CMakeCache.txt" || rm -rf "$out"
[ -f "$out/build.ninja" ] || "$cmake/cmake.exe" -S "$root/ecd" -B "$out" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Android -DCMAKE_SYSTEM_VERSION=26 -DANDROID_PLATFORM=android-26 -DANDROID_ABI=arm64-v8a \
    -DCMAKE_ANDROID_ARCH_ABI=arm64-v8a -DANDROID_NDK="$ndk" -DCMAKE_ANDROID_NDK="$ndk" \
    -DCMAKE_MAKE_PROGRAM="$cmake/ninja.exe" -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$root/bridge/Toolchain.cmake" -DEMUCORED_WIIU_WORK_DIR="$work" \
    -DECD_PGO="$root/ecd/pgo/wiiu.profdata" \
    -DENABLE_VCPKG=OFF -DENABLE_LIBUSB=OFF -DBUNDLE_SPEEX=ON -DEMUCORED_WIIU_ORACLE=ON -DEMUCORED_DIAGNOSTICS=ON \
    -DCMAKE_PROJECT_Ecd_INCLUDE="$root/bridge/InjectRuntime.cmake" \
    "-DCMAKE_JOB_POOLS=compile=${JOBS:-4};link=1" -DCMAKE_JOB_POOL_COMPILE=compile -DCMAKE_JOB_POOL_LINK=link
"$cmake/cmake.exe" --build "$out" --target wiiu_oracle
find "$out" -name wiiu_oracle -type f
