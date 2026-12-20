#!/usr/bin/env bash
# Linux x86-64, Bake debug installation, GNU ld and a visible X11 window.
set -euo pipefail
out=${1:?Supply a fresh output directory}
mkdir -- "$out"
src=benchmarks/vrx/gpu/asteroids
bake rebuild examples/flecs_render_graph
cc -std=gnu11 -Wall -Wextra -Werror -I"$HOME/bake3/include/vrx" "$src/controls.c" \
    examples/flecs_render_graph/.bake/x64-Linux-debug/obj/src/*.o \
    -L"$HOME/bake3/x64-Linux/debug/lib" -lvrx -lflecs -lSDL3 -lvulkan -lX11 -lm -pthread \
    -Wl,--wrap={SDL_PollEvent,SDL_SetWindowTitle,vrx_renderer_end,vrx_graph_build,SDL_WaitAndAcquireGPUSwapchainTexture,vkAcquireNextImageKHR} \
    -o "$out/check"
export SDL_VIDEO_DRIVER=x11 VK_LAYER_VALIDATE_SYNC=1 VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
CAPTURE="$out/sdl" "$out/check" --frames 126 2>&1 | tee "$out/sdl.log"
CAPTURE="$out/vulkan" "$out/check" --vulkan --frames 126 2>&1 | tee "$out/vulkan.log"
if grep -E 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' "$out"/{sdl,vulkan}.log; then
    exit 1
fi
python3 -B "$src/compare.py" "$out" | tee "$out/paused.csv"
