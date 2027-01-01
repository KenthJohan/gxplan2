#!/usr/bin/env bash
# Pin the matrix example and its original VRX and probes separately.
set -euo pipefail
out=$(realpath "$1")
mkdir "$out"
src=benchmarks/vrx/gpu/asteroids
app=examples/flecs_render_graph/src
base=79c87b000f93197a2efb7c2c790239ac25ea7458
git archive "$base" "$app" support/rendering | tar -xf - -C "$out"
git archive 92c15e2 vendor/vrx benchmarks/vrx/gpu/asteroids benchmarks/support/gpu | tar -xf - -C "$out"
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -I"$HOME/bake3/include/flecs")
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
cc "${flags[@]}" -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$out/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$out"
for layout in matrix compact; do
    (
    lib=vendor/vrx/src/rendering
    constraints=constraints
    stride=16
    schedule=vrx_build_compact_schedule
    end=vrx_renderer_end
    if [[ $layout == matrix ]]; then
        cd "$out"
        lib=vendor/vrx/src
        constraints=graph
        stride=64
        schedule=vrx_renderer_end
        end=vrx_graph_build
    fi
    flags+=(-I"$lib")
    cc "${flags[@]}" -r "$lib"/{*.c,recording/*.c,resources/*.c,compiler/*.c,backend/compute.c,backend/sdlgpu/*.c,backend/vulkan/*.c} -o "$out/$layout-library.o"
    # Separate objects keep graph publication visible to the linker probe.
    cc "${flags[@]}" -r "$lib/$constraints"/*.c -o "$out/$layout-graph.o"
    # Keep the validator separate so only the timed executable wraps its call.
    cc "${flags[@]}" -c "$lib/backend/validate.c" -o "$out/$layout-validate.o"
    common=("${flags[@]}" "$lib/backend/submit.c" -DSTRIDE="$stride" -I"$app" "$app"/*.c "$out/$layout-library.o" "$out/$layout-graph.o" "$out/$layout-validate.o" -L"$HOME/bake3/x64-Linux/debug/lib" -lflecs "${libs[@]}" -lm
        -Wl,--wrap={vrx_sdlgpu_create,vrx_vulkan_create})
    probe=()
    if [[ $layout == compact ]]; then probe+=(-Wl,--wrap={vrx_plan_compile,vrx_renderer_cancel,vrx_graph_build,vrx_backend_submit}); fi
    cc "$src/controls.c" "${common[@]}" "${probe[@]}" -lX11 \
        -Wl,--wrap={vkCmdCopyBuffer,SDL_UploadToGPUBuffer,SDL_PollEvent,SDL_SetWindowTitle,"$end","$schedule",SDL_WaitAndAcquireGPUSwapchainTexture,vkAcquireNextImageKHR} \
        -o "$out/$layout"
    cc "$src/timing.c" -Ivendor/vrx/tests/support "${common[@]}" \
        -Wl,--wrap={SDL_PollEvent,vrx_renderer_destroy,render_frame,field_extract,vrx_validate_commands} \
        -o "$out/time-$layout"
    )
done
