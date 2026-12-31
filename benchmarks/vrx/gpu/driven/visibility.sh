#!/usr/bin/env bash
set -euo pipefail
out=$1
src=benchmarks/vrx/gpu/driven
lib=vendor/vrx
mkdir -p "$out"
extras=()
case ${2:-} in
    --light) extras=(-DVRX_BENCH_NO_DRAW_COUNTER) ;;
    --limit) extras=(-DVRX_TEST_LIMIT) ;;
    --runs) extras=(-DVRX_BENCH_RUNS) ;;
    --runs-light) extras=(-DVRX_BENCH_RUNS -DVRX_BENCH_NO_DRAW_COUNTER) ;;
    --sweep) extras=(-DVRX_BENCH_RUNS -DVRX_BENCH_SWEEP) ;;
    --sweep-light) extras=(-DVRX_BENCH_RUNS -DVRX_BENCH_SWEEP -DVRX_BENCH_NO_DRAW_COUNTER) ;;
    "") ;;
    *) exit 2 ;;
esac
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror -pthread)
cc "${flags[@]}" "${extras[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL -DVRX_BENCH_SPLIT -DVRX_BENCH_VISIBILITY \
    -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$out/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$out"
glslc -mfmt=c "$lib/tests/visibility.comp" -o "$out/visibility_spv.h"
glslc -mfmt=c -DCOMPACT "$lib/tests/visibility.comp" -o "$out/compact_spv.h"
glslc -mfmt=c "$lib/tests/runs.comp" -o "$out/runs_spv.h"
glslc -mfmt=c -DCOMPACT "$lib/tests/runs.comp" -o "$out/scatter_runs_spv.h"
glslc -mfmt=c -DHIERARCHICAL -DCOMPACT "$lib/tests/runs.comp" -o "$out/scatter_prefix_spv.h"
glslc -mfmt=c -DHIERARCHICAL -DCOMPACT "$lib/tests/visibility.comp" -o "$out/compact_prefix_spv.h"
glslc -mfmt=c "$lib/tests/scan.comp" -o "$out/scan_spv.h"
glslc -mfmt=c -DRUNS "$lib/tests/scan.comp" -o "$out/scan_runs_spv.h"
glslc -mfmt=c -DRUNS "$lib/tests/visibility.vert" -o "$out/runs_vert.h"
glslc -mfmt=c -DOCCLUSION "$lib/tests/visibility.vert" -o "$out/occlusion_vert.h"
glslc -mfmt=c -DOCCLUSION "$lib/tests/visibility.comp" -o "$out/occlusion_spv.h"
glslc -mfmt=c "$lib/tests/visibility.vert" -o "$out/visibility_vert.h"
glslc -mfmt=c "$lib/tests/ids.frag" -o "$out/fragment_spv.h"
cc "${flags[@]}" "${extras[@]}" -I"$out" -I"$lib/include" -Ivendor/work/include -I"$lib/tests/support" "$src/visibility.c" \
    "$lib"/src/{*,{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*}.c \
    -Wl,--wrap={vrx_instantiate,vrx_validate_commands,vkx_replay,vrx_t2_sdlgpu_replay,SDL_WaitForGPUFences,vkWaitForFences} -L"$out" -Wl,-rpath,'$ORIGIN' -l:timing.so \
    $(pkg-config --cflags --libs sdl3 vulkan) -o "$out/visibility"
