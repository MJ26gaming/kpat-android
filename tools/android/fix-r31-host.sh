#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
ulimit -c 0

if (( $# != 1 )) || [[ $(uname -sm) != "Linux aarch64" || $(getconf PAGESIZE) != 16384 ]]; then
    printf 'Usage on Linux aarch64 with 16 KiB pages: %s /path/to/ndk-r31-beta1\n' "$0" >&2
    exit 2
fi

ndk=$(realpath -- "$1")
grep -Fxq 'Pkg.Revision = 31.0.16996043-beta1' "$ndk/source.properties"
host="$ndk/toolchains/llvm/prebuilt/linux-arm64"
allocator="$host/lib/libjemalloc5.so"
if "$host/bin/clang++" --version >/dev/null 2>&1; then
    printf 'NDK Clang already starts on this host.\n'
    exit 0
fi

# Match the allocator in the verified official ARM64 archive.
printf '%s  %s\n' 6e988fa3e6c3c510dce1acbf5f734af80bd9987c11ed1db83ab58d129c8d7bb6 \
    "$allocator" | sha256sum -c -
work=$(mktemp -d "$(dirname "$ndk")/kpat-r31-allocator.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export CCACHE_DISABLE=1

cd "$work"
curl -fsSLO --retry 2 --max-time 120 https://musl.libc.org/releases/musl-1.2.5.tar.gz
curl -fsSLO --retry 2 --max-time 120 https://github.com/jemalloc/jemalloc/releases/download/5.1.0/jemalloc-5.1.0.tar.bz2
cat <<'CHECKSUMS' | sha256sum -c -
a9a118bbe84d8764da0ea0d28b3ab3fae8477fc7e4085d90102b8596fc7c75e4  musl-1.2.5.tar.gz
5396e61cc6103ac393136c309fae09e44d74743c86f90e266948c50f3dbb7268  jemalloc-5.1.0.tar.bz2
CHECKSUMS
tar -xf musl-1.2.5.tar.gz
tar -xf jemalloc-5.1.0.tar.bz2
mkdir build-musl build-jemalloc

cd "$work/build-musl"
"$work/musl-1.2.5/configure" --prefix="$work/musl" --syslibdir="$work/musl/lib" > configure.log
if ! make -j2 > build.log 2>&1; then
    tail -50 build.log >&2
    exit 1
fi
make install > install.log

cd "$work/build-jemalloc"
# Fedora's outline atomics use glibc's private __getauxval in libgcc.
CC="$work/musl/bin/musl-gcc" CFLAGS="-O2 -mno-outline-atomics" \
    "$work/jemalloc-5.1.0/configure" --with-lg-page=14 --disable-cxx --disable-prof --disable-stats > configure.log
if ! make -j2 lib/libjemalloc_pic.a > build.log 2>&1; then
    tail -50 build.log >&2
    exit 1
fi

# Use the NDK's own host libc. The locally built musl is only a build sysroot.
"$work/musl/bin/musl-gcc" -nostdlib -shared -o "$work/libjemalloc5.so" \
    -Wl,-soname,libjemalloc5.so,-z,defs,-z,max-page-size=16384 \
    -Wl,--whole-archive lib/libjemalloc_pic.a -Wl,--no-whole-archive \
    -L"$host/lib" -l:libc_musl.so -lgcc
readelf -d "$work/libjemalloc5.so" | grep -F 'Shared library: [libc_musl.so]'

original="$allocator.r31-beta1-original"
cp -np "$allocator" "$original"
staged="$allocator.kpat-new"
install -m 0755 "$work/libjemalloc5.so" "$staged"
mv -f "$staged" "$allocator"
if ! "$host/bin/clang++" --version || ! "$host/bin/ld.lld" --version; then
    mv -f "$original" "$allocator"
    exit 1
fi
printf 'Replaced host allocator only. Original retained at %s\n' "$original"
