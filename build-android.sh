#!/usr/bin/env sh
set -eu

cd "$(dirname "$0")"
NDK=${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}
if [ -z "$NDK" ] || [ ! -f "$NDK/build/cmake/android.toolchain.cmake" ]; then
    echo "Set ANDROID_NDK_HOME to an installed Android NDK." >&2
    exit 1
fi

cmake -S . -B build/android-arm64 \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a \
    -DANDROID_PLATFORM=android-21 \
    -DANDROID_STL=c++_static
cmake --build build/android-arm64 --target rce --parallel
