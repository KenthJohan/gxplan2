#!/usr/bin/env bash
# Build the same group-count sweep against 8D.2 and the working library.
set -euo pipefail
out=$(realpath "${1:?Supply a fresh build directory}")
mkdir "$out" "$out/base"
git archive ed0a0e5 vendor/vrx | tar -xf - -C "$out/base"
graph=benchmarks/vrx/gpu/graph
# Keep the 8D.2 probe's private includes with the exported renderer.
git archive 7d3d8c2 "$graph"/{payloads.c,device.h} | tar -xf - -C "$out/base"
glslc -mfmt=c "$graph/scene.vert" -o "$out/indexed_spv.h"
glslc -mfmt=c -DARRAY "$graph/scene.vert" -o "$out/array_spv.h"
glslc -mfmt=c -DPLAIN vendor/vrx/tests/ids.frag -o "$out/fragment_spv.h"
glslc -mfmt=c "$graph/cull.comp" -o "$out/buffer_spv.h"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
build() {
    local lib=$1 binary=$2
    shift 2
    local render=$lib/src/rendering analysis=constraints probe=$graph/payloads.c
    if [[ $binary == before ]]; then
        render=$lib/src
        analysis=graph
        probe=$out/base/$graph/payloads.c
    fi
    cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$lib/include" -I"$render" -I"$lib/tests/support" -I"$out" \
        "$@" "$probe" "$render"/{*.c,recording/*.c,"$analysis"/*.c,compiler/*.c,resources/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c} \
        "${libs[@]}" -o "$out/$binary"
}
build "$out/base/vendor/vrx" before -DVRX_8D2
build vendor/vrx after
