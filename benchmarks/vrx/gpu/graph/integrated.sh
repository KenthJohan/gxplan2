#!/usr/bin/env bash
# Pair the original recorders with their own VRX, device setup and shaders.
set -euo pipefail
out=$(realpath "${1:?Supply a fresh build directory}")
mkdir "$out"
graph=benchmarks/vrx/gpu/graph
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread)
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
cc "${flags[@]}" -fPIC -shared -DVRX_BENCH_PASSES benchmarks/support/gpu/vrx_gpu_time.c -o "$out/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$out"
mkdir "$out/effect"
cp "$out/vrx_timing.json" "$out/effect"
cc "${flags[@]}" -fPIC -shared -DVRX_BENCH_PASSES -DVRX_BENCH_EFFECT benchmarks/support/gpu/vrx_gpu_time.c -o "$out/effect/timing.so"

build() {
    local name=$1 dir="$out/src-$1" tree=. opts=()
    mkdir "$dir"
    local render=src/rendering constraints=constraints
    if [[ $2 != current ]]; then
        render=src
        constraints=graph
        tree="$dir"
        git archive "$2" vendor/vrx "$graph" support/rendering | tar -xf - -C "$dir"
        case $name in
            7f) opts=(-DVRX_7F -DVRX_LOGICAL) ;;
            7h) opts=(-DVRX_LOGICAL) ;;
        esac
    else
        opts=(-DVRX_CURRENT -DVRX_BENCH_PASSES)
        if [[ $name == separate ]]; then opts+=(-DVRX_SEPARATE_PASSES); fi
    fi
    local source="$tree/$graph" lib="$tree/vendor/vrx"
    glslc -mfmt=c "$source/scene.vert" -o "$dir/indexed_spv.h"
    glslc -mfmt=c -DARRAY "$source/scene.vert" -o "$dir/array_spv.h"
    glslc -mfmt=c -DPLAIN "$lib/tests/ids.frag" -o "$dir/fragment_spv.h"
    glslc -mfmt=c "$source/cull.comp" -o "$dir/buffer_spv.h"
    # Retain the original record, camera and complete readback. The 7F.2
    # fixture gated writing its pixels on AUDIT and included a probe header.
    sed -n '1,/^static void verify_output(/p' "$source/run.c" | sed '/^#include "probe.h"/d' > "$dir/fixture.h"
    sed -n '/^static void verify_output(/,/^}/p' "$source/run.c" | sed '1d; /^#ifdef AUDIT/d; /^#endif/d' >> "$dir/fixture.h"
    sed -n '/^static float camera(/,/^}/p' "$source/run.c" >> "$dir/fixture.h"
    sed -e 's/\.debug = true/.debug = false/' -e 's/SPIRV, true/SPIRV, false/' \
        -e 's/points, desc, true/points, desc, false/' "$source/device.h" > "$dir/device.h"
    cc "${flags[@]}" "${opts[@]}" -I"$dir" -I"$source" -I"$lib/include" -I"$lib/$render" -I"$lib/tests/support" \
        "$graph/integrated.c" "$lib/$render"/{*.c,recording/*.c,"$constraints"/*.c,resources/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c} \
        "${libs[@]}" -o "$out/$name"
}
build current current
build separate current
build 7f 74f110c
build 7h 92c15e2
build 7i 11be242
(cd "$out" && sha256sum src-*/*_spv.h > shaders.sha256)
