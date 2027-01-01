#!/usr/bin/env bash
# Keep each historical workload with its own library. In the reuse sweep
# also run the same 7I compact workload with today's recording API.
set -euo pipefail
out=$(realpath "${1:?Supply a fresh build directory}")
mkdir "$out"
versions=(before after)
if [[ ${2:-} == reuse ]]; then versions=(7h 7i current); fi
if [[ ${2:-} == binding ]]; then versions=(7i old pairs slots reads current); fi
if [[ ${2:-} == transforms ]]; then versions=(control current); fi
layer=()
if [[ ${2:-} == passes ]]; then
    versions=(previous separate merged)
    layer=(-DVRX_BENCH_PASSES)
fi
probe=$PWD/benchmarks/vrx/gpu
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
cc -O2 -Wall -Wextra -Werror -fPIC -shared "${layer[@]}" benchmarks/support/gpu/vrx_gpu_time.c -o "$out/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$out"

build_version() (
    local version=$1 revision= app=examples/flecs_render_graph/src graph=benchmarks/vrx/gpu/graph
    flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -Ivendor/vrx/tests/support)
    lib=vendor/vrx/src/rendering
    constraints=constraints
    expand=vrx_expand_recording
    schedule=vrx_build_compact_schedule
    plan_hooks=(-Wl,--wrap={vrx_expand_plan,vrx_build_render_projections,vrx_build_region_lifetimes})
    case $version in
        before|7h) revision=92c15e2; flags+=(-DVRX_CONTROL); expand=vrx_logical_build ;;
        after|7i) revision=11be242; flags+=(-DVRX_7I) ;;
        control) revision=5c2454f; flags+=(-DVRX_REUSE) ;;
        current|old|pairs|slots|reads) flags+=(-DVRX_REUSE) ;;
        previous) revision=a65949f; flags+=(-DVRX_821) ;;
        separate) flags+=(-DVRX_SEPARATE_PASSES) ;;
    esac
    if [[ -n $revision ]]; then
        mkdir "$out/$version"
        git archive "$revision" vendor/vrx "$graph" benchmarks/support examples/flecs_render_graph support/rendering | tar -xf - -C "$out/$version"
        # The paired probes include the private headers of the selected renderer.
        lib=vendor/vrx/src
        constraints=graph
        schedule=vrx_execution_build
        plan_hooks=(-Wl,--wrap={vrx_logical_build,vrx_graph_project,vrx_graph_lifetimes})
        mkdir "$out/$version/probes"
        git archive 7d3d8c2 "$graph"/{timing.c,intervals.h,space.h,setup.h} benchmarks/vrx/gpu/asteroids/timing.c |
            tar -xf - -C "$out/$version/probes"
        probe=$out/$version/probes/benchmarks/vrx/gpu
        if [[ $version == previous ]]; then
            git archive 7d3d8c2 "$graph"/{run.c,definition.h} | tar -xf - -C "$out/$version"
        fi
        cd "$out/$version"
    fi
    # Link probes require separate caller and callee objects.
    flags+=(-I"$lib")
    common=(-Wl,--wrap={vrx_frame_compile,vrx_backend_begin,vrx_validate_commands,"$schedule","$expand"})
    if [[ ${2:-} == passes ]]; then flags+=(-DVRX_REUSE -DVRX_BENCH_PASSES); fi
    if [[ $version != 7i && ${2:-} == binding || $version == current || $version == control || ${2:-} == passes ]]; then
        common+=(-Wl,--wrap={vrx_plan_compile,vrx_instantiate} "${plan_hooks[@]}")
    fi
    sources=("$lib"/{*.c,recording/*.c,"$constraints"/*.c,resources/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c})
    if [[ ${2:-} == binding && $version != 7i ]]; then
        dir="$out/$version"
        mkdir "$dir"
        python3 -B "$graph/variants.py" "$dir" "$version"
        flags+=(-I"$lib/compiler")
        # Replace just these two translation units, leaving the renderer intact.
        units=()
        for file in "${sources[@]}"; do
            if [[ $file != "$lib/compiler/execution.c" && $file != "$lib/compiler/instantiate.c" ]]; then units+=("$file"); fi
        done
        cc "${flags[@]}" -r "${common[@]}" "${units[@]}" "$dir/execution.c" -o "$dir/common.o"
        cc "${flags[@]}" -r "${common[@]}" "$dir/common.o" "$dir/instantiate.c" -o "$out/$version.o"
        cc "${flags[@]}" -r "${common[@]}" "$dir/common.o" "$dir/diagnostic.c" -o "$dir/diagnostic.o"
        diagnostic=("${common[@]}" "$dir/diagnostic.o" "${libs[@]}" -lm)
    else
        cc "${flags[@]}" -r "${common[@]}" "${sources[@]}" -o "$out/$version.o"
    fi
    common+=("$out/$version.o" "${libs[@]}" -lm)
    build="$out/graph-$version"
    mkdir "$build"
    glslc -mfmt=c "$graph/scene.vert" -o "$build/indexed_spv.h"
    glslc -mfmt=c -DARRAY "$graph/scene.vert" -o "$build/array_spv.h"
    glslc -mfmt=c -DPLAIN vendor/vrx/tests/ids.frag -o "$build/fragment_spv.h"
    glslc -mfmt=c "$graph/cull.comp" -o "$build/buffer_spv.h"
    # Disable validation on timing devices. Time the identical matrix fill
    # separately from reservations, graph declarations and packet recording.
    sed -e 's/\.debug = true/.debug = false/' -e 's/SPIRV, true/SPIRV, false/' \
        -e 's/points, desc, true/points, desc, false/' "$graph/device.h" > "$build/device.h"
    sed -e '/^#include "audit.h"/,$d' -e '/memset(m, 0, s.draws \* 64);/i uint64_t start = SDL_GetTicksNS();' \
        -e '/m\[i \* 16 + 12\]/,+1 { /^\s*}/a prepare_ns = SDL_GetTicksNS() - start;
        }' "$graph/run.c" > "$build/run.c"
    sed -n '/^static float camera(/,/^}/p' "$graph/run.c" >> "$build/run.c"
    grep -q '^prepare_ns =' "$build/run.c"
    cp "$probe/graph/timing.c" "$build"
    if [[ ${2:-} == transforms || ${2:-} == passes ]]; then
        # Use each revision's retained-capacity calculation with the same clocks.
        cc "${flags[@]}" -I"$build" -I"$graph" "$build/timing.c" "${common[@]}" -o "$out/resident-$version"
        exit 0
    fi
    if [[ ${2:-} == binding && $version != 7i ]]; then
        cc "${flags[@]}" -I"$build" -I"$probe/graph" "$build/timing.c" "${diagnostic[@]}" -o "$out/probe-$version"
    fi
    build_compact() {
        local source=$1 name=$2
        cc "${flags[@]}" -DVRX_PAIRED -DSTRIDE=16 -I"$source" -I"$HOME/bake3/include/flecs" "$probe/asteroids/timing.c" "$source"/*.c \
            -L"$HOME/bake3/x64-Linux/debug/lib" -lflecs "${common[@]}" \
            -Wl,--wrap={vrx_sdlgpu_create,vrx_vulkan_create,SDL_PollEvent,vrx_renderer_destroy,render_frame,field_extract} -o "$out/asteroids-$name"
    }
    if [[ $version == current ]]; then
        # The 7I library still builds its own original application. Port just
        # the frame boundary in a separate copy for today's fresh-graph arm.
        mkdir -p "$out/fresh"
        cp -R "$out/7i"/{examples,support} "$out/fresh/"
        patch -s -F0 -d "$out/fresh" -p1 < "$graph/fresh.patch"
    fi
    for suffix in '' -space; do
        if [[ $suffix ]]; then
            flags+=(-DVRX_SPACE)
            common+=(-Wl,--wrap={malloc,calloc,realloc,free})
        fi
        cc "${flags[@]}" -I"$build" -I"$probe/graph" "$build/timing.c" "${common[@]}" -o "$out/resident-$version$suffix"
        build_compact "$app" "$version$suffix"
        if [[ $version == current ]]; then build_compact "$out/fresh/$app" "fresh$suffix"; fi
        if [[ ${2:-} != reuse && ${2:-} != binding ]]; then break; fi
    done
)
for version in "${versions[@]}"; do build_version "$version" "${2:-}"; done
