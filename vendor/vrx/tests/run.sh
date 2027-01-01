#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
# All private variants use the same public headers.
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$PWD/include" -Itests/support)
sources=(src/*.c src/{recording,resources,graph,compiler,backend}/*.c)
if [[ ${1:-} == --models ]]; then
    cc "${flags[@]}" -Itests/work tests/models/adjacency.c tests/work/blocks.c "${sources[@]}" -o "$build/adjacency"
    "$build/adjacency"
    cc "${flags[@]}" tests/models/{views,rebuild}.c "${sources[@]}" -o "$build/views"
    "$build/views"
    exit 0
fi
if [[ ${1:-} == --equivalence || ${1:-} == --prefix || ${1:-} == --vulkan-commands ]]; then
    reference=(-I"$PWD/tests/work" "$PWD/tests/work/reference.c")
    read -ra includes <<<"$(pkg-config --cflags sdl3)"
    read -ra sdl <<<"$(pkg-config --libs sdl3)"
    flags+=("${includes[@]}")
    if [[ $1 == --vulkan-commands ]]; then
        read -ra headers <<<"$(pkg-config --cflags vulkan)"
        flags+=(-DVRX_TEST_VULKAN "${headers[@]}")
        sources+=(tests/vulkan_commands/*.c src/backend/vulkan/{replay,descriptors,compute}.c)
    else
        sources+=(tests/support/test_gpu.c src/backend/sdlgpu/*.c)
    fi
    # Compile the oracle, fixtures and all other renderer sources once.
    # Prefix tests replace the batcher. Unordered trials link the
    # production object and supply only a private pre-emission search.
    compiler=${CC:-cc}
    common=()
    for src in "${sources[@]}"; do
        if [[ $src != src/compiler/batch.c ]]; then common+=("$src"); fi
    done
    "$compiler" "${flags[@]}" tests/equivalence/*.c "${reference[@]}" \
        "${common[@]}" -r -o "$build/common.o"
    patch --batch --fuzz=0 -s -o "$build/batch.c" src/compiler/batch.c < tests/prefix/batch.patch
    for kind in production widths divisible; do
        case $kind in
            production) batch=(src/compiler/batch.c) ;;
            widths) batch=(-DVRX_TEST_PREFIX_WIDTHS "$build/batch.c") ;;
            divisible) batch=("$build/batch.c") ;;
        esac
        "$compiler" "${flags[@]}" -Isrc/compiler -fstack-usage -c "${batch[@]}" -o "$build/$kind.o"
        "$compiler" "${flags[@]}" tests/prefix/packets.c "$build/$kind.o" \
            -Wl,--wrap=realloc -o "$build/packets"
        "$build/packets" > "$build/$kind.spans"
        "$compiler" -pthread "$build/common.o" "$build/$kind.o" "${sdl[@]}" -o "$build/equivalence"
        "$build/equivalence" > "$build/$kind.log"
        if [[ $kind == production ]]; then
            cat "$build/$kind.log" "$build/$kind.spans"
            size -A "$build/equivalence" | awk '$1 == ".text" {print "production linked .text", $2}'
        else
            # Each run has already checked legality and command bounds.
            # The decoded reports include every order and exact cut mask.
            diff -u "$build/production.log" "$build/$kind.log"
            diff -u "$build/production.spans" "$build/$kind.spans"
            echo "Work prefix ($kind) matched production orders, cuts, counts and packet spans"
        fi
    done
    if [[ $1 == --prefix ]]; then
        for kind in production widths divisible; do
            echo "$kind object (bytes)"
            size -A "$build/$kind.o" | awk '$1 ~ /^\.text/ { print $1, $2 }'
            awk -F '[:\t]' '{ print "stack", $(NF-2), $(NF-1), $NF }' "$build/$kind.su"
            objdump -d --no-show-raw-insn "$build/$kind.o" | awk '$2 ~ /^div[lq]?$/ { print "divide", $1, $2 }'
        done
        exit 0
    fi
    vulkan=0
    if [[ $1 == --vulkan-commands ]]; then vulkan=1; fi
    for kind in production exchange select; do
        batch=("$build/production.o")
        if [[ $kind != production ]]; then
            policy=()
            if [[ $kind == select ]]; then policy=(-DVRX_TEST_SELECT); fi
            "$compiler" "${flags[@]}" "${policy[@]}" -fstack-usage \
                -c tests/exchange/trials.c -o "$build/$kind.o"
            batch+=("$build/$kind.o" -Wl,--wrap=vrx_batch_phase)
            "$compiler" -pthread "$build/common.o" "${batch[@]}" "${sdl[@]}" -o "$build/equivalence"
            "$build/equivalence" > "$build/$kind.log"
            size -A "$build/equivalence" | awk -v kind="$kind" '$1 == ".text" {print kind, "linked .text", $2}'
            awk -v kind="$kind" -v vulkan="$vulkan" -f tests/exchange/compare.awk \
                "$build/production.log" "$build/$kind.log"
        fi
        "$compiler" "${flags[@]}" tests/exchange/packets.c src/compiler/sort.c "${batch[@]}" \
            -Wl,--wrap={realloc,malloc,free} -o "$build/intervals"
        "$build/intervals" "$kind"
        awk -F '[:\t]' '{ print "stack", $(NF-2), $(NF-1), $NF }' "$build/$kind.su"
    done
    if [[ -n ${VRX_TEST_REPORTS:-} ]]; then
        mkdir "$VRX_TEST_REPORTS"
        cp "$build"/{production,exchange,select}.log "$VRX_TEST_REPORTS/"
    fi
    echo "Early grouping experiment"
    bash tests/grouping/variant.sh "$build/group"
    cp -R tests "$build/group"
    (
        cd "$build/group"
        "$compiler" "${flags[@]}" -DVRX_TEST_GROUPING -Isrc tests/equivalence/*.c "${reference[@]}" \
            "${sources[@]}" "${sdl[@]}" -o ../grouping
        ../grouping
    )
    echo "Whole-frame recording choice"
    bash tests/compact/build.sh "$build/choice"
    cp -R tests "$build/choice"
    (
        cd "$build/choice"
        "$compiler" "${flags[@]}" -DVRX_TEST_COMPACT -Isrc tests/equivalence/*.c "${reference[@]}" \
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
