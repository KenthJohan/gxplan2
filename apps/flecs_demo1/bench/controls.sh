#!/usr/bin/env bash
# Run from the repository root. Preserve the CPU oracle and frame loop.
set -euo pipefail
out=$1
mkdir "$out"
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
here=apps/flecs_demo1/bench
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -Itests)
sources=(vendor/vrx/src/*.c vendor/vrx/src/{recording,resources,compiler,backend/sdlgpu}/*.c)
cc "${flags[@]}" "$here/grid.c" "${sources[@]}" "${sdl[@]}" -o "$build/grid"
"$build/grid" > "$out/grid.csv"
# Select just the benchmark's existing persistent unique group. The include
# next to the temporary copy selects the pool definition for each build.
sed '/^\s*if (controls ||/i\	if (controls) { run(\&(scene_t){"unique", UNIQUE, LARGE, 1}, VRX_COMPILE_OPTIMIZED, CONTROL); return 0; }' tests/vrx_baseline.c > "$build/unique.c"
for pool in old padded current; do
    git show 09abae0:tests/vrx_pool.h > "$build/vrx_pool.h"
    if [[ $pool == padded ]]; then
        sed -i 's/previous_call, last_call;/previous_call, last_call, padding;/' "$build/vrx_pool.h"
    elif [[ $pool == current ]]; then
        cp tests/vrx_pool.h "$build"
    fi
    cc "${flags[@]}" "$build/unique.c" "$here/placement.c" -Wl,--wrap=pthread_create \
        tests/vrx_test_gpu.c "${sources[@]}" "${sdl[@]}" -o "$build/$pool"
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
            LANE_CPU=$lane taskset -c 2 "$build/$pool" --controls > "$out/$pool-$lane-$run.csv"
        done
    done
done
