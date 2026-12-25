#!/usr/bin/env bash
# Use the frozen 7F.2 builds and replace only the measurement loop.
set -euo pipefail
out=$(realpath "$1")
bench=benchmarks/vrx/gpu/graph
if [[ ! -d $out ]]; then bash "$bench/build.sh" "$out" 7e live; fi
gpu="$out/fixtures/$bench"
sed '/^int main(/,$d' "$gpu/run.c" > "$out/view_fixture.h"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
for arm in 7e live; do
    tree="$out/$arm"
    cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -DPROFILE -I"$out" -I"$gpu" \
        -I"$out/fixtures/benchmarks/vrx/cpu/graph" -I"$tree/include" -I"$tree/src" -I"$tree/tests/support" \
        "$bench/views.c" "$tree/library.o" "${libs[@]}" \
        -Wl,--wrap={vrx_renderer_submit,SDL_SubmitGPUCommandBufferAndAcquireFence,vkQueueSubmit} -o "$tree/views"
done
