#!/usr/bin/env bash
set -euo pipefail
out=$1
src=benchmarks/vrx/gpu/driven
lib=vendor/vrx
mkdir -p "$out"
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror -pthread)
cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_SPLIT -DVRX_BENCH_EXTERNAL -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$out/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$out"
glslc -mfmt=c "$src/scatter.comp" -o "$out/scatter.h"
glslc -mfmt=c "$src/scene.vert" -o "$out/scene.h"
glslc -mfmt=c "$lib/tests/ids.frag" -o "$out/fragment_spv.h"
cc "${flags[@]}" -DVRX_BENCH_DEPENDENCIES -I"$out" -I"$lib/include" -Ivendor/work/include -I"$lib/tests/support" "$src/main.c" \
    "$lib"/src/{*,{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*}.c \
    -Wl,--wrap={SDL_WaitForGPUFences,vkWaitForFences} -L"$out" -Wl,-rpath,'$ORIGIN' -l:timing.so \
    $(pkg-config --cflags --libs sdl3 vulkan) -o "$out/driven"
