#!/usr/bin/env bash
# Build the app with a test-only replay oracle and the 6G Vulkan probe.
set -euo pipefail
build=$1
mkdir -p "$build"
app=benchmarks/flecs
flecs=${FLECS_DIR:-../flecs}/distr
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror)
cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_STAGING -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$build/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$build"
cc -std=gnu11 -O2 -pthread -DFLECS_NDEBUG -c "$flecs/flecs.c" -o "$build/flecs.o"
# Reconstruct the initial per-entity counter publication control in
# the temporary tree only. Both builds use the same Flecs object.
mkdir "$build/control"
cp -R --parents "$app/src" "$app/tools/vrx_flecs_audit.c" support/rendering/*.h \
    benchmarks/support/{gpu,simulation}/*.h "$build/control"
ln -s "$PWD/vendor" "$build/control/vendor"
patch -s -d "$build/control" -p0 < "$app/tools/counters.diff"
for root in "$build/control" .; do
    binary=$build/vrx_flecs_benchmark
    if [[ $root != . ]]; then binary=$build/control/vrx_flecs_benchmark; fi
    cc "${flags[@]}" -pthread -Ivendor/vrx/include -DVRX_FLECS_AUDIT -DFLECS_NDEBUG -I"$flecs" \
        "$root/$app"/src/*.c "$root/benchmarks/flecs/tools/vrx_flecs_audit.c" "$build/flecs.o" vendor/vrx/src/rendering/*.c \
        vendor/vrx/src/rendering/{recording,resources,constraints,compiler,backend,backend/sdlgpu}/*.c "${sdl[@]}" -lm -o "$binary"
done
