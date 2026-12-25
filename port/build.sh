#!/bin/bash
# Vita build from WSL: bash port/build.sh   (needs port/gen/: python recomp/x86rec.py)
set -euo pipefail
export VITASDK=${VITASDK:-$HOME/vitasdk}
export PATH=$VITASDK/bin:$HOME/tools/cmake/bin:$PATH
cd "$(dirname "$0")"
# ponytail: build outside /mnt/j, NTFS over 9p is slow for cmake
B=${B:-$HOME/build/sh4vita}
cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build "$B" -j"$(nproc)"
mkdir -p ../build && cp "$B/sh4.vpk" ../build/
ls -la ../build/sh4.vpk
