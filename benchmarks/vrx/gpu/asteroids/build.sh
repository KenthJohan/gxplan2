#!/usr/bin/env bash
# Build the original matrix example and the compact example with one VRX library.
set -euo pipefail
out=$(realpath "$1")
mkdir "$out"
src=benchmarks/vrx/gpu/asteroids
app=examples/flecs_render_graph/src
base=79c87b000f93197a2efb7c2c790239ac25ea7458
git archive "$base" "$app" support/rendering | tar -xf - -C "$out"
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -Ivendor/vrx/src -I"$HOME/bake3/include/flecs")
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
lib=vendor/vrx/src
cc "${flags[@]}" -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$out/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$out"
cc "${flags[@]}" -r "$lib"/{*.c,recording/*.c,resources/*.c,graph/*.c,compiler/*.c,backend/compute.c,backend/submit.c,backend/sdlgpu/*.c,backend/vulkan/*.c} -o "$out/library.o"
# Keep the validator separate so only the timed executable wraps its call.
cc "${flags[@]}" -c "$lib/backend/validate.c" -o "$out/validate.o"
for layout in matrix compact; do
    project=$app
    stride=16
    if [[ $layout == matrix ]]; then
        project="$out/$app"
        stride=64
    fi
    common=("${flags[@]}" -DSTRIDE="$stride" -I"$project" "$project"/*.c "$out/library.o" "$out/validate.o" -L"$HOME/bake3/x64-Linux/debug/lib" -lflecs "${libs[@]}" -lm
        -Wl,--wrap={vrx_sdlgpu_create,vrx_vulkan_create})
    cc "$src/controls.c" "${common[@]}" -lX11 \
        -Wl,--wrap={vkCmdCopyBuffer,SDL_UploadToGPUBuffer,SDL_PollEvent,SDL_SetWindowTitle,vrx_renderer_end,vrx_graph_build,SDL_WaitAndAcquireGPUSwapchainTexture,vkAcquireNextImageKHR} \
        -o "$out/$layout"
    cc "$src/timing.c" -Ivendor/vrx/tests/support "${common[@]}" \
        -Wl,--wrap={SDL_PollEvent,vrx_renderer_destroy,render_frame,field_extract,vrx_validate_commands} \
        -o "$out/time-$layout"
done
