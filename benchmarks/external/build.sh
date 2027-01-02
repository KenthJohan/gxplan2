#!/usr/bin/env bash
set -euo pipefail
out=$1
mkdir -p "$out"
flecs=${FLECS_DIR:-../flecs}/distr
src=benchmarks/external
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror)
cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL -fPIC -shared \
    benchmarks/support/gpu/vrx_gpu_time.c -o "$out/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$out"
paths=("$src"/{main,sdl}.c)
external=()
if [[ ${2:-} == --vulkan && ( ${3:-} == --addressing || ${3:-} == --recording ) ]]; then
    if [[ $3 == --recording ]]; then
        flags+=(-DVRX_BENCH_RECORDING)
        cc "${flags[@]}" -DVRX_DIRECT_VULKAN -Ivendor/vrx/include -I"$flecs" \
            "$src"/{addressing,test_recording}.c "${sdl[@]}" -o "$out/test_recording"
        for test in explicit graph; do
            "$out/test_recording" "$out/test" "$test" >/dev/null
        done
        for fault in input buffer copy opcode target clear work draw; do
            if "$out/test_recording" "$out/test" "$fault" >"$out/$fault.log" 2>&1; then
                echo "Stream comparison accepted changed $fault" >&2
                exit 1
            fi
            grep -q 'addressing.c:' "$out/$fault.log"
        done
    else
        flags+=(-DVRX_BENCH_ADDRESSING)
    fi
    paths+=("$src/addressing.c")
else
    bgfx=${BGFX_DIR:?Set BGFX_DIR to the pinned bgfx checkout}
    for stage in vertex fragment; do
        "$bgfx/tools/bin/linux/shaderc" -f "$src/$stage.sc" --type "$stage" \
            --varyingdef "$src/varying.def.sc" --platform linux -p spirv -i "$bgfx/src" \
            -o "$out/bgfx_$stage.h" --bin2c "$stage"
    done
    paths+=(-I"$bgfx/include" -I"$bgfx/../bx/include" "$src/bgfx.c")
    external=("$bgfx"/.build/linux64_gcc/bin/lib{bgfx,bimg,bx}Release.a)
fi
if [[ ${2:-} == --vulkan ]]; then
    mkdir -p "$out/audit"
    cp "$out/vrx_timing.json" "$out/audit"
    cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL -DVRX_BENCH_AUDIT -fPIC -shared \
        benchmarks/support/gpu/vrx_gpu_time.c -o "$out/audit/timing.so"
    shader=support/rendering/shaders/triangle.vert
    sed 's/triangle_vert/native_vert/' support/rendering/triangle_vert.h > "$out/native_vert.h"
    glslangValidator -V -DPUSH_BASE --vn push_vert -o "$out/push_vert.h" "$shader"
    glslangValidator -V -DAFFINE_XY --vn affine_vert -o "$out/affine_vert.h" "$shader"
    flags+=(-DVRX_DIRECT_VULKAN)
    paths+=("$src/vulkan.c" -lvulkan)
    probes=("$src/probes.c" -Wl,--wrap={vrx_validate_commands,vkx_replay,vrx_t2_sdlgpu_replay,SDL_WaitForGPUFences,vkWaitForFences})
    if [[ ${3:-} != --recording ]]; then paths+=("${probes[@]}"); fi
    mkdir -p "$out/split"
    cp "$out/vrx_timing.json" "$out/split"
    cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL -DVRX_BENCH_SPLIT -fPIC -shared \
        benchmarks/support/gpu/vrx_gpu_time.c -o "$out/split/timing.so"
    mkdir -p "$out/light"
    cp "$out/vrx_timing.json" "$out/light"
    cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL -DVRX_BENCH_NO_DRAW_COUNTER -fPIC -shared \
        benchmarks/support/gpu/vrx_gpu_time.c -o "$out/light/timing.so"
    cc "${flags[@]}" "$src/test_placement.c" -o "$out/test_placement"
    "$out/test_placement"
fi
cc -std=gnu11 -O3 -pthread -DFLECS_NDEBUG -c "$flecs/flecs.c" -o "$out/flecs.o"
build_renderer() {
    local lib=$1/rendering name=$2
    local native=()
    if [[ $vulkan == --vulkan ]]; then native=("$lib"/backend/vulkan/*.c); fi
    cc "${flags[@]}" -DNDEBUG -DFLECS_NDEBUG -pthread -Ivendor/vrx/include -I"$flecs" -I"$out" \
        "${paths[@]}" benchmarks/flecs/src/{Vrx,pool}.c \
        "$lib"/*.c "$lib"/{recording,resources,constraints,compiler,backend,backend/sdlgpu}/*.c "${native[@]}" \
        "$out/flecs.o" "${external[@]}" \
        -L"$out" -Wl,-rpath,'$ORIGIN' -l:timing.so "${sdl[@]}" -lstdc++ -lX11 -ldl -lm -o "$out/$name"
}
vulkan=${2:-}
if [[ $vulkan == --vulkan && ${3:-} == --recording ]]; then
    # One harness, identical private layouts. Keep submission validation in
    # both links. The bare binaries have no --wrap or compiler stage clocks.
    mkdir "$out/control"
    git archive 6733fa9 vendor/vrx/src | tar -xf - -C "$out/control"
    control=$out/control/vendor/vrx/src
    flags+=(-DVRX_BENCH_NO_COMPILER_TIMERS)
    build_renderer "$control" base-bare
    build_renderer vendor/vrx/src bare
    unset 'flags[-1]'
    paths+=("${probes[@]}" "$src/recording.c" -Wl,--wrap={vrx_expand_recording,vrx_build_compact_schedule,vrx_instantiate,vrx_declare_render_dependencies,vrx_resolve_storage_hazards})
    build_renderer "$control" base-stages
    build_renderer vendor/vrx/src stages
    exit 0
fi
if [[ $vulkan == --vulkan && ${3:-} == --addressing ]]; then
    # Match the headless command targets. Only the two extra replay objects
    # see VRX_TEST_FIRST_INDEX. Both paths use the same measured executable.
    backend=vendor/vrx/src/rendering/backend
    trial=("${flags[@]}" -DNDEBUG -DVRX_TEST_FIRST_INDEX -Ivendor/vrx/include "${sdl[@]}")
    cc "${trial[@]}" -Dvrx_t2_sdlgpu_replay=vrx_first_index_sdlgpu_replay \
        -c "$backend/sdlgpu/replay.c" -o "$out/first-sdl.o"
    cc "${trial[@]}" -Dvkx_replay=vkx_first_index_replay -Dvkx_transfer_barrier=vkx_first_index_transfer_barrier \
        -c "$backend/vulkan/replay.c" -o "$out/first-vulkan.o"
    paths+=("$out/first-sdl.o" "$out/first-vulkan.o")
    build_renderer vendor/vrx/src compare
    exit 0
fi
build_renderer vendor/vrx/src compare
if [[ $vulkan == --vulkan ]]; then
    cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -DFLECS_NDEBUG -I"$flecs" benchmarks/support/simulation/vrx_simulation.c "$out/flecs.o" -lm -o "$out/simulation"
    # Core, threads and scale use the current renderer without historical patches.
    if [[ ${3:-} == --controls ]]; then exit 0; fi
    flags+=(-DVRX_BENCH_CHECK_GENERATION)
    build_renderer vendor/vrx/src generation
    unset 'flags[-1]'
    for variant in original first fused range; do
        tree="$out/src-$variant"
        mkdir "$tree"
        cp -R vendor/vrx/src/. "$tree/"
        patch -s --fuzz=0 -d "$tree/rendering" -p1 < "$src/$variant.patch"
        build_renderer "$tree" "$variant"
    done
fi
