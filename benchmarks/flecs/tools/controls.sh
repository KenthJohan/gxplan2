#!/usr/bin/env bash
# Run from the repository root. Preserve the CPU oracle and frame loop.
set -euo pipefail
out=$1
mkdir "$out"
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
here=benchmarks/flecs/tools
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -I"$build" -Ivendor/vrx/tests/support)
sources=(vendor/vrx/src/rendering/*.c vendor/vrx/src/rendering/{recording,resources,constraints,compiler,backend,backend/sdlgpu}/*.c)
cc "${flags[@]}" "$here/grid.c" "${sources[@]}" "${sdl[@]}" -o "$build/grid"
"$build/grid" > "$out/grid.csv"
# The first include directory selects the historical or current pool.
for pool in old padded current; do
    git show 09abae0:tests/vrx_pool.h | sed 's/vrx_test_gpu.h/test_gpu.h/' > "$build/pool.h"
    if [[ $pool == padded ]]; then
        sed -i 's/previous_call, last_call;/previous_call, last_call, padding;/' "$build/pool.h"
    elif [[ $pool == current ]]; then
        cp vendor/vrx/tests/support/pool.h "$build"
    fi
    cc "${flags[@]}" benchmarks/vrx/cpu/vrx_baseline.c "$here/placement.c" -Wl,--wrap=pthread_create \
        vendor/vrx/tests/support/test_gpu.c "${sources[@]}" "${sdl[@]}" -o "$build/$pool"
done
for run in 1 2; do
    order=(old padded current)
    lanes=(2 3 10)
    if [[ $run == 2 ]]; then
        order=(current padded old)
        lanes=(10 3 2)
    fi
    for lane in "${lanes[@]}"; do
        for pool in "${order[@]}"; do
            LANE_CPU=$lane taskset -c 2 "$build/$pool" --unique-control > "$out/$pool-$lane-$run.csv"
        done
    done
done
