#!/usr/bin/env bash
set -euo pipefail
out=$1
mkdir "$out"
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
lib=vendor/vrx
src=benchmarks/vrx/gpu/temporal
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror)
cc "${flags[@]}" -DVRX_BENCH_PASSES -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$build/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$build/"
glslc -mfmt=c "$lib/tests/minimap.vert" -o "$build/minimap_spv.h"
glslc -mfmt=c "$lib/tests/ids.frag" -o "$build/fragment_spv.h"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
cc "${flags[@]}" -pthread -I"$lib/include" -I"$lib/tests/support" -I"$lib/src/rendering" -I"$build" \
    "$src/replay.c" "$lib"/src/rendering/{*.c,recording/*.c,constraints/*.c,compiler/*.c,resources/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c} \
    -Wl,--wrap=vrx_declare_render_dependencies "${libs[@]}" -o "$build/replay"
(cd "$build" && sha256sum *_spv.h) > "$out/shaders.sha256"
python3 -B "$src/replay.py" "$out" "$build"
