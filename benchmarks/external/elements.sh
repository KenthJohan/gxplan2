#!/usr/bin/env bash
# Reuse the pinned external build's shaders, timing layer and Flecs object.
set -euo pipefail
out=$(realpath "${1:?new output directory}")
build=$(realpath "${2:?external controls build}")
src=benchmarks/external
lib=vendor/vrx/src
mkdir "$out"
cp "$build"/{timing.so,vrx_timing.json} "$out"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror -pthread -DVRX_DIRECT_VULKAN -DFLECS_NDEBUG -DVRX_BENCH_ELEMENTS
    -Ivendor/vrx/include -Ivendor/work/include -I"$lib/compiler" -I"${FLECS_DIR:-../flecs}/distr" -I"$build")
wrap=(-Wl,--wrap={vrx_validate_commands,vkx_replay,vrx_t2_sdlgpu_replay,SDL_WaitForGPUFences,vkWaitForFences})
units=()
for file in "$lib"/{*.c,recording/*.c,graph/*.c,resources/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c}; do
    if [[ $file != "$lib/compiler/execution.c" && $file != "$lib/compiler/instantiate.c" ]]; then units+=("$file"); fi
done
cc "${flags[@]}" -DNDEBUG -r "${wrap[@]}" "${units[@]}" "$src"/{sdl,vulkan,probes}.c benchmarks/flecs/src/{Vrx,pool}.c -o "$out/common.o"
link=("$out/common.o" "$build/flecs.o" -L"$out" -Wl,-rpath,'$ORIGIN/..' -l:timing.so "${libs[@]}" -lm)
for variant in current old pairs slots reads; do
    dir="$out/$variant"
    mkdir "$dir"
    python3 -B benchmarks/vrx/gpu/graph/variants.py "$dir" "$variant"
    cc "${flags[@]}" -DNDEBUG "$src/elements.c" "$dir"/{execution,instantiate}.c "${link[@]}" -o "$dir/time"
    cc "${flags[@]}" -DVRX_BIND_DIAGNOSTIC "$src/elements.c" "$dir"/{execution,diagnostic}.c "${link[@]}" \
        -Wl,--wrap={malloc,calloc,realloc,free,vrx_plan_compile,vrx_instantiate} -o "$dir/probe"
done
