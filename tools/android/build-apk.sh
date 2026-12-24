#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
mode=${1:-smoke}
case "$mode" in
    smoke)
        source_dir="$repo/tools/android/qt-widgets-smoke"
        expected_package=org.kde.kpat.widgetssmoke
        ;;
    app)
        source_dir="$repo"
        expected_package=org.kde.kpat.mobile
        ;;
    *) printf 'Usage: %s [smoke|app]\n' "$0" >&2; exit 2 ;;
esac

if [[ $(uname -sm) != "Linux aarch64" ]]; then
    printf 'This build script expects a native Linux aarch64 host.\n' >&2
    exit 1
fi

sdk=${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}
ndk=${ANDROID_NDK_ROOT:-}
jdk=${JAVA_HOME:-}
qt=${KPAT_QT_ANDROID:-}
build_tools="$sdk/build-tools/36.0.0"
host_bin="$ndk/toolchains/llvm/prebuilt/linux-arm64/bin"
missing=0

require_file() {
    if [[ -z $2 || ! -f $3 ]]; then
        printf 'Missing %s. Expected %s\n' "$1" "$3" >&2
        missing=1
    fi
}
require_file 'SDK API 36 (ANDROID_SDK_ROOT)' "$sdk" "$sdk/platforms/android-36/android.jar"
require_file 'NDK r31 or newer (ANDROID_NDK_ROOT)' "$ndk" "$host_bin/clang++"
require_file 'JDK 21 (JAVA_HOME)' "$jdk" "$jdk/bin/java"
require_file 'Qt Android 6.11.2 (KPAT_QT_ANDROID)' "$qt" "$qt/bin/qt-cmake"
for tool in aapt2 aidl zipalign split-select apksigner; do
    require_file "SDK build-tools 36.0.0 $tool" "$sdk" "$build_tools/$tool"
done
if (( missing )); then
    printf 'See BUILDING.md for the pinned toolchain setup.\n' >&2
    exit 1
fi

export ANDROID_HOME="$sdk" ANDROID_SDK_ROOT="$sdk" ANDROID_NDK_ROOT="$ndk" JAVA_HOME="$jdk"
export PATH="$JAVA_HOME/bin:$PATH"
export GRADLE_USER_HOME="$repo/build-android-gradle"
export ANDROID_USER_HOME="$GRADLE_USER_HOME/android-user"

require_arm64() {
    local elf
    elf=$(LC_ALL=C readelf -h "$1")
    if [[ $elf != *AArch64* ]]; then
        printf 'Expected a native AArch64 ELF: %s\n' "$1" >&2
        exit 1
    fi
}
for binary in "$jdk/bin/java" "$host_bin/clang++" "$host_bin/ld.lld" "$host_bin/llvm-readobj"               "$build_tools/aapt2" "$build_tools/aidl" "$build_tools/zipalign" "$build_tools/split-select"; do
    require_arm64 "$binary"
done
"$jdk/bin/java" -version
"$host_bin/clang++" --version
"$build_tools/aapt2" version

scratch=$(mktemp -d)
trap 'rm -r -- "$scratch"' EXIT
cat > "$scratch/probe.cpp" <<'CPP'
#include <string>
std::string toolchain_probe() { return "aarch64 Android"; }
CPP
"$host_bin/clang++" --target=aarch64-linux-android28 -fPIC -shared \
    "$scratch/probe.cpp" -o "$scratch/libprobe.so"
require_arm64 "$scratch/libprobe.so"

mkdir -p "$GRADLE_USER_HOME" "$ANDROID_USER_HOME"
# Escape Java Properties metacharacters in the absolute path.
aapt2_path=$(printf '%s' "$build_tools/aapt2" | sed 's/[\\ :=#!]/\\&/g')
cat > "$GRADLE_USER_HOME/gradle.properties" <<PROPERTIES
android.aapt2FromMavenOverride=$aapt2_path
org.gradle.workers.max=2
org.gradle.jvmargs=-Xmx1536m -Dfile.encoding=UTF-8
PROPERTIES

build_dir=${KPAT_ANDROID_BUILD_DIR:-"$repo/build-android-$mode"}
args=()
if [[ $mode == app ]]; then
    # Qt packages other build types as unsigned release APKs. Keep the debug
    # package, but optimize the C++ code for the solver's time limit.
    args+=(-DKPAT_BUILD_MOBILE=ON "-DCMAKE_CXX_FLAGS_DEBUG=${KPAT_CXX_FLAGS_DEBUG--O3}")
fi
if [[ -n ${KPAT_QT_HOST:-} ]]; then
    args+=("-DQT_HOST_PATH=$KPAT_QT_HOST")
fi
if [[ -n ${KPAT_QT_HOST_CMAKE_DIR:-} ]]; then
    args+=("-DQT_HOST_PATH_CMAKE_DIR=$KPAT_QT_HOST_CMAKE_DIR")
fi
free -h
df -h "$repo"
"$qt/bin/qt-cmake" -S "$source_dir" -B "$build_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug -DANDROID_ABI=arm64-v8a \
    -DANDROID_SDK_ROOT="$sdk" -DANDROID_NDK_ROOT="$ndk" \
    -DQT_ANDROID_BUILD_ALL_ABIS=OFF "${args[@]}"
cmake --build "$build_dir" --parallel "${KPAT_JOBS:-2}" --target apk

mapfile -d '' -t apks < <(find "$build_dir" -type f -path '*/outputs/apk/debug/*.apk' -print0)
if (( ${#apks[@]} != 1 )); then
    printf 'Expected one Gradle debug APK under %s, found %s.\n' "$build_dir" "${#apks[@]}" >&2
    exit 1
fi
apk=${apks[0]}
permissions=$("$build_tools/aapt2" dump permissions "$apk")
if ! grep -Fxq "package: $expected_package" <<< "$permissions"; then
    printf 'Unexpected APK package, expected %s.\n' "$expected_package" >&2
    exit 1
fi
if [[ $mode == app ]] && grep -Eq 'android\.permission\.(INTERNET|READ_EXTERNAL_STORAGE|WRITE_EXTERNAL_STORAGE)' <<< "$permissions"; then
    printf 'Unexpected Internet or external storage permission in KPat Mobile.\n' >&2
    exit 1
fi
"$build_tools/apksigner" verify --verbose "$apk"
"$build_tools/zipalign" -c -P 16 4 "$apk"

unzip -q "$apk" 'lib/*/*.so' -d "$scratch/apk"
shopt -s nullglob
libraries=("$scratch"/apk/lib/*/*.so)
if (( ${#libraries[@]} == 0 )); then
    printf 'No native libraries in %s.\n' "$apk" >&2
    exit 1
fi
for library in "${libraries[@]}"; do
    if [[ $(basename "$(dirname "$library")") != arm64-v8a ]]; then
        printf 'Unexpected ABI directory: %s\n' "$library" >&2
        exit 1
    fi
    require_arm64 "$library"
    segments=$(LC_ALL=C readelf -lW "$library" | awk '/^[[:space:]]*LOAD[[:space:]]/ {print $NF}')
    if [[ -z $segments ]]; then
        printf 'No loadable segments in %s.\n' "$library" >&2
        exit 1
    fi
    for alignment in $segments; do
        if (( alignment < 0x4000 )); then
            printf 'Insufficient ELF load alignment %s in %s.\n' "$alignment" "$library" >&2
            exit 1
        fi
    done
done
printf 'Verified signed arm64-v8a APK: %s\n' "$apk"
