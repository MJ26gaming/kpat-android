#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
cd "$(dirname "$0")/../.."
out=${OUT:-build-solver}
mkdir -p "$out"
target=${1:-bench}
source=src/patsolve/spidersearch.cpp
if [[ $target == baseline || $target == exact ]]; then
    source="$out/$target.cpp"
    python3 tools/spider/baseline.py "--$target" > "$source"
    set -- -DBASELINE
else
    set --
fi
${CXX:-g++} -std=c++17 -O3 -g -fno-omit-frame-pointer -fPIC -pthread ${CXXFLAGS:-} "$@" \
    -Isrc -Isrc/mobile -Isrc/patsolve tools/spider/bench.cpp src/mobile/spidergame.cpp "$source" \
    $(pkg-config --cflags --libs Qt6Core) -o "$out/$target"
