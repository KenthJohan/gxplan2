#!/usr/bin/env bash
# Build the same group-count sweep against 8D.2 and the working library.
set -euo pipefail
out=$(realpath "${1:?Supply a fresh build directory}")
mkdir "$out" "$out/base"
git archive ed0a0e5 vendor/vrx | tar -xf - -C "$out/base"
graph=benchmarks/vrx/gpu/graph
glslc -mfmt=c "$graph/scene.vert" -o "$out/indexed_spv.h"
glslc -mfmt=c -DARRAY "$graph/scene.vert" -o "$out/array_spv.h"
glslc -mfmt=c -DPLAIN vendor/vrx/tests/ids.frag -o "$out/fragment_spv.h"
glslc -mfmt=c "$graph/cull.comp" -o "$out/buffer_spv.h"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
build() {
    local lib=$1 binary=$2
    shift 2
    cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$lib/include" -Ivendor/work/include -I"$lib/src" -I"$lib/tests/support" -I"$out" \
        "$@" "$graph/payloads.c" "$lib"/src/{*.c,recording/*.c,graph/*.c,compiler/*.c,resources/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c} \
        "${libs[@]}" -o "$out/$binary"
}
build "$out/base/vendor/vrx" before -DVRX_8D2
build vendor/vrx after
