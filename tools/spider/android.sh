#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Build only. No APK, installation or changes to the app's saved game.
set -eu
cd "$(dirname "$0")/../.."
kit=${KPAT_QT_ANDROID:?Set the Android Qt prefix}
llvm=${ANDROID_NDK_ROOT:?Set the NDK root}/toolchains/llvm/prebuilt/${NDK_HOST:-linux-arm64}
out=${OUT:-build-solver/android}
mkdir -p "$out"
cp "$kit/lib/libQt6Core_arm64-v8a.so" "$llvm/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" "$out/"
for target in bench baseline; do
    source=src/patsolve/spidersearch.cpp
    flags=()
    if [[ $target == baseline ]]; then
        source="$out/baseline.cpp"
        python3 tools/spider/baseline.py > "$source"
        flags=(-DBASELINE)
    fi
    "$llvm/bin/aarch64-linux-android28-clang++" -std=c++17 -O3 -fPIC -ffunction-sections -Wl,--gc-sections \
        -Isrc -Isrc/mobile -Isrc/patsolve -I"$kit/include" -I"$kit/include/QtCore" \
        "${flags[@]}" tools/spider/bench.cpp src/mobile/spidergame.cpp "$source" \
        -L"$out" -lQt6Core_arm64-v8a -o "$out/$target"
done
