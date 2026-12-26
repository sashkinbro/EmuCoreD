#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the checks for the device's shell: bash core/vb/oracle/build.sh [folder]
set -e
here="$(cd "$(dirname "$0")/.." && pwd)"
root="$(cygpath -m "$here" 2>/dev/null || echo "$here")"
out="${1:-$root/build/oracle}"
sdk="${ANDROID_HOME:-$LOCALAPPDATA/Android/Sdk}"
sdk="$(cygpath -m "$sdk" 2>/dev/null || echo "$sdk")"
cmake="$sdk/cmake/3.30.5/bin"
flags="-O3 -DNDEBUG -flto=thin" # as the release library
[ -f "$out/build.ninja" ] || "$cmake/cmake" -S "$root" -B "$out" -G Ninja -DCMAKE_MAKE_PROGRAM="$cmake/ninja" \
    -DCMAKE_TOOLCHAIN_FILE="$sdk/ndk/29.0.14206865/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release \
    "-DCMAKE_C_FLAGS_RELEASE=$flags" "-DCMAKE_CXX_FLAGS_RELEASE=$flags" "-DCMAKE_EXE_LINKER_FLAGS=-flto=thin -O3" \
    -DEMUCORED_BUILD_CORE_TESTS=ON
"$cmake/cmake" --build "$out"
ls "$out"/ecd_vb_oracle "$out"/emucored_vb_*_contract
