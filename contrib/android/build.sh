#!/usr/bin/env bash
# T112: build the node for Android phones, to run as a light client (`rupxd -light`) with
# rupx-cli beside it (e.g. from Termux, or packaged by an app).
#   ANDROID_NDK_HOME=/path/to/android-ndk-r27 contrib/android/build.sh [abi] [api]
# abi: arm64-v8a (default; nearly every phone since 2017), armeabi-v7a (older 32-bit phones),
# x86_64 (emulator). api: minimum Android API level, default 24 (Android 7.0).
# Output: build-android-<abi>/src/rupxd/rupxd and build-android-<abi>/src/rupx-cli/rupx-cli
set -euo pipefail
ABI="${1:-arm64-v8a}"
API="${2:-24}"
: "${ANDROID_NDK_HOME:?set ANDROID_NDK_HOME to an Android NDK (r26 or newer)}"
TC="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake"
[ -f "$TC" ] || { echo "no NDK CMake toolchain at $TC"; exit 1; }
SRC="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$SRC/build-android-$ABI"
# Release, static libc++ (no shared C++ runtime to ship), position-independent executables.
cmake -S "$SRC" -B "$OUT" -DCMAKE_TOOLCHAIN_FILE="$TC" -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="android-$API" \
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON
cmake --build "$OUT" -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)" --target rupxd rupx-cli
echo "built: $OUT/src/rupxd/rupxd and $OUT/src/rupx-cli/rupx-cli"
echo "run on the phone:  rupxd -light -connect=<a full node, .onion via -proxy, or a LAN peer via -lan>"
