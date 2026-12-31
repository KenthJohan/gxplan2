#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Iinclude -I../work/include -Itests/support)
sources=(src/*.c src/{recording,resources,graph,compiler,backend}/*.c)
if [[ ${1:-} == --models ]]; then
    cc "${flags[@]}" -I../work/tests tests/models/adjacency.c ../work/tests/blocks.c "${sources[@]}" -o "$build/adjacency"
    "$build/adjacency"
    cc "${flags[@]}" tests/models/{views,rebuild}.c "${sources[@]}" -o "$build/views"
    "$build/views"
    exit 0
fi
if [[ ${1:-} == --equivalence || ${1:-} == --vulkan-commands ]]; then
    read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
    if [[ $1 == --vulkan-commands ]]; then
        read -ra headers <<<"$(pkg-config --cflags vulkan)"
        flags+=(-DVRX_TEST_VULKAN "${headers[@]}")
        sources+=(tests/vulkan_commands/*.c src/backend/vulkan/{replay,descriptors,compute}.c)
    else
        sources+=(tests/support/test_gpu.c src/backend/sdlgpu/*.c)
    fi
    cc "${flags[@]}" -I../work/tests tests/equivalence/*.c ../work/tests/reference.c \
        "${sources[@]}" "${sdl[@]}" -o "$build/equivalence"
    "$build/equivalence"
    echo "Early grouping experiment"
    bash tests/grouping/variant.sh "$build/group"
    cp -R tests "$build/group"
    (
        cd "$build/group"
        cc "${flags[@]}" -I"$OLDPWD/include" -I"$OLDPWD/../work/include" -I"$OLDPWD/../work/tests" \
            -DVRX_TEST_GROUPING -Isrc tests/equivalence/*.c "$OLDPWD/../work/tests/reference.c" \
            "${sources[@]}" "${sdl[@]}" -o ../grouping
        ../grouping
    )
    echo "Whole-frame recording choice"
    bash tests/compact/build.sh "$build/choice"
    cp -R tests "$build/choice"
    (
        cd "$build/choice"
        cc "${flags[@]}" -I"$OLDPWD/include" -I"$OLDPWD/../work/include" -I"$OLDPWD/../work/tests" \
            -DVRX_TEST_COMPACT -Isrc tests/equivalence/*.c "$OLDPWD/../work/tests/reference.c" \
            "${sources[@]}" src/compiler/{runs,run_plan}.c "${sdl[@]}" -o ../compact
    )
    env -u VRX_TEST_RUNS "$build/compact" > "$build/packets.log"
    VRX_TEST_RUNS=1 "$build/compact" | tee "$build/runs.log"
    # Both sides passed the independent oracle and bounds. Compare the
    # actual order, cuts, counts, bytes and fault outcomes at fixed work.
    cmp "$build/packets.log" "$build/runs.log"
    exit 0
fi
sources+=(tests/support/schedule.c -Wl,--wrap=vrx_schedule_graph)
run_validated() {
    VK_LAYER_VALIDATE_SYNC=1 "$@" 2>&1 | tee "$build/validation.log"
    if grep -Eq 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' "$build/validation.log"; then
        exit 1
    fi
}
if [[ ${1:-} == --windows ]]; then
    read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan x11)"
    glslc -mfmt=c -fshader-stage=vert -DVERTEX tests/windows.glsl -o "$build/windows_vert.h"
    glslc -mfmt=c -fshader-stage=frag tests/windows.glsl -o "$build/windows_frag.h"
    cc "${flags[@]}" -I"$build" tests/windows.c "${sources[@]}" src/backend/{sdlgpu,vulkan}/*.c "${libs[@]}" \
        -Wl,--wrap={SDL_WaitAndAcquireGPUSwapchainTexture,SDL_WaitForGPUIdle,vkAcquireNextImageKHR,vkQueueWaitIdle} -o "$build/windows"
    SDL_VIDEO_DRIVER=x11 run_validated "$build/windows"
    exit 0
fi
cc "${flags[@]}" tests/portable.c tests/arrays.c "${sources[@]}" -Wl,--wrap=realloc -o "$build/portable"
"$build/portable"
echo "portable backend, checked array growth, graph join layouts and sealed retry passed"
cc "${flags[@]}" tests/logical.c "${sources[@]}" -o "$build/logical"
"$build/logical"
echo "logical declarations passed"
cc "${flags[@]}" tests/graph.c "${sources[@]}" -o "$build/graph"
"$build/graph"
echo "graph dependencies and liveness passed"
cc "${flags[@]}" tests/plans.c "${sources[@]}" -o "$build/plans"
"$build/plans"
echo "reusable plans, lifetime intervals and revision ownership passed"
cc "${flags[@]}" tests/refcount.c "${sources[@]}" -Wl,--wrap=free -o "$build/refcount"
"$build/refcount"
echo "reference limits, partial construction, cancellation and concurrent destruction passed"
cc "${flags[@]}" tests/temporal.c -o "$build/temporal"
"$build/temporal"
echo "Temporal selection, request order, deadlines and retirement passed"
if [[ ${1:-} == --portable ]]; then exit 0; fi
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
sources+=(src/backend/sdlgpu/*.c)
if [[ ${1:-} != --placement && ${1:-} != --offscreen ]]; then
    cc "${flags[@]}" tests/reuse.c tests/support/test_gpu.c "${sources[@]}" "${sdl[@]}" \
        -Wl,--wrap={vrx_plan_compile,vrx_graph_dependencies,vrx_graph_select,vrx_instantiate} -o "$build/reuse"
    "$build/reuse"
    echo "Plan build counts, draw list reuse and dependency replacement passed"
    for suite in elements stream compiler planning dynamic backend_dispatch renderer resources uploads coalesce replay integration copies compute transients; do
        cc "${flags[@]}" "tests/$suite.c" tests/support/test_gpu.c "${sources[@]}" "${sdl[@]}" -o "$build/$suite"
        "$build/$suite"
        echo "$suite passed"
    done
fi
if [[ ${1:-} == --gpu || ${1:-} == --offscreen || ${1:-} == --placement ]]; then
    glslc -mfmt=c tests/buffer.comp -o "$build/buffer_spv.h"
    glslc -mfmt=c -DINCREMENT tests/buffer.comp -o "$build/increment_spv.h"
    glslc -mfmt=c tests/visibility.comp -o "$build/visibility_spv.h"
    glslc -mfmt=c -DCOMPACT tests/visibility.comp -o "$build/compact_spv.h"
    glslc -mfmt=c tests/runs.comp -o "$build/runs_spv.h"
    glslc -mfmt=c -DCOMPACT tests/runs.comp -o "$build/scatter_runs_spv.h"
    glslc -mfmt=c -DHIERARCHICAL -DCOMPACT tests/runs.comp -o "$build/scatter_prefix_spv.h"
    glslc -mfmt=c -DHIERARCHICAL -DCOMPACT tests/visibility.comp -o "$build/compact_prefix_spv.h"
    glslc -mfmt=c tests/scan.comp -o "$build/scan_spv.h"
    glslc -mfmt=c -DRUNS tests/scan.comp -o "$build/scan_runs_spv.h"
    glslc -mfmt=c tests/visibility.vert -o "$build/visibility_vert.h"
    glslc -mfmt=c tests/instances.vert -o "$build/instances_spv.h"
    glslc -mfmt=c tests/minimap.vert -o "$build/minimap_spv.h"
    glslc -mfmt=c tests/ids.vert -o "$build/indexed_spv.h"
    glslc -mfmt=c -DARRAY tests/ids.vert -o "$build/array_spv.h"
    glslc -mfmt=c -DARRAY -DTINT tests/ids.vert -o "$build/tint_spv.h"
    glslc -mfmt=c tests/ids.frag -o "$build/fragment_spv.h"
    read -ra vk <<<"$(pkg-config --cflags --libs vulkan)"
    sources+=(src/backend/vulkan/*.c)
    if [[ ${1:-} == --placement ]]; then
        cc "${flags[@]}" -DVRX_TEST_PLACEMENT -DVRX_BENCH_CHECK_GENERATION -I"$build" tests/ids.c "${sources[@]}" \
            "${sdl[@]}" "${vk[@]}" -Wl,--wrap={vkWaitForFences,vrx_gather_instances} -o "$build/placement"
        run_validated "$build/placement"
        echo "Eight Vulkan placements passed in both modes with shader IDs, images, scheduled copies, compute dispatches, slot readbacks, corruption and wait failures"
        exit 0
    fi
    windows=(-DVRX_TEST_WINDOWS -Wl,--wrap={SDL_WaitAndAcquireGPUSwapchainTexture,vkAcquireNextImageKHR})
    if [[ ${1:-} == --offscreen ]]; then windows=(); fi
    for policy in merged separate; do
        opts=()
        if [[ $policy == separate ]]; then opts=(-DVRX_SEPARATE_PASSES); fi
        cc "${flags[@]}" "${opts[@]}" "${windows[@]}" -I"$build" tests/ids.c "${sources[@]}" "${sdl[@]}" "${vk[@]}" \
            -Wl,--wrap={malloc,calloc,realloc} -o "$build/ids"
        run_validated "$build/ids"
        echo "$policy passes on SDL and Vulkan passed group corruption, shader IDs, sampler deltas, scheduled copies, compute and full images"
    done
    if [[ ${1:-} == --offscreen ]]; then exit 0; fi
    glslc -mfmt=c -DPLAIN tests/ids.frag -o "$build/plain_spv.h"
    wrappers=(-Wl,--wrap=vk{AllocateMemory,AcquireNextImageKHR,CreateSwapchainKHR,QueuePresentKHR,QueueSubmit,WaitForFences,QueueWaitIdle,CreateFence,DestroyPipeline})
    cc "${flags[@]}" -I"$build" tests/vulkan.c "${sources[@]}" "${sdl[@]}" "${vk[@]}" "${wrappers[@]}" -o "$build/vulkan"
    run_validated "$build/vulkan"
fi
