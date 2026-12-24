#!/usr/bin/env bash
# Build the same probes against each revision's unmodified library and app.
set -euo pipefail
out=$(realpath "${1:?Supply a fresh build directory}")
mkdir "$out" "$out/before"
git archive 92c15e2 vendor/vrx benchmarks/vrx/gpu/graph benchmarks/support examples/flecs_render_graph support/rendering | tar -xf - -C "$out/before"
probe=$PWD/benchmarks/vrx/gpu
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
cc -O2 -Wall -Wextra -Werror -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$out/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$out"
for version in before after; do
    (
    flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -Ivendor/vrx/src -Ivendor/vrx/tests/support)
    expand=vrx_expand_recording
    if [[ $version == before ]]; then
        cd "$out/before"
        flags+=(-DVRX_CONTROL)
        expand=vrx_logical_build
    fi
    # Keep compiler, submission and access expansion in separate objects for wrapping.
    lib=vendor/vrx/src
    cc "${flags[@]}" -r "$lib"/{*.c,recording/*.c,graph/*.c,resources/*.c,backend/compute.c,backend/sdlgpu/*.c,backend/vulkan/*.c} -o "$out/$version.o"
    common=("$out/$version.o" "$lib"/compiler/*.c "$lib"/backend/{submit,validate}.c "${libs[@]}" -lm
        -Wl,--wrap={vrx_frame_compile,vrx_backend_begin,vrx_validate_commands,vrx_execution_build,"$expand"})
    app=examples/flecs_render_graph/src
    cc "${flags[@]}" -DVRX_PAIRED -DSTRIDE=16 -I"$app" -I"$HOME/bake3/include/flecs" "$probe/asteroids/timing.c" "$app"/*.c \
        -L"$HOME/bake3/x64-Linux/debug/lib" -lflecs "${common[@]}" \
        -Wl,--wrap={vrx_sdlgpu_create,vrx_vulkan_create,SDL_PollEvent,vrx_renderer_destroy,render_frame,field_extract} -o "$out/asteroids-$version"
    graph=benchmarks/vrx/gpu/graph
    build="$out/graph-$version"
    mkdir "$build"
    glslc -mfmt=c "$graph/scene.vert" -o "$build/indexed_spv.h"
    glslc -mfmt=c -DARRAY "$graph/scene.vert" -o "$build/array_spv.h"
    glslc -mfmt=c -DPLAIN vendor/vrx/tests/ids.frag -o "$build/fragment_spv.h"
    glslc -mfmt=c "$graph/cull.comp" -o "$build/buffer_spv.h"
    # Disable validation on the timing devices only. Exclude the audit driver.
    sed -e 's/\.debug = true/.debug = false/' -e 's/SPIRV, true/SPIRV, false/' "$graph/device.h" > "$build/device.h"
    sed '/^#include "audit.h"/,$d' "$graph/run.c" > "$build/run.c"
    sed -n '/^static float camera(/,/^}/p' "$graph/run.c" >> "$build/run.c"
    cp "$probe/graph/timing.c" "$build"
    cc "${flags[@]}" -I"$build" -I"$probe/graph" "$build/timing.c" "${common[@]}" -o "$out/resident-$version"
    )
done
