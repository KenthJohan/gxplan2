#!/usr/bin/env bash
# Run in a fresh directory, one VK_DRIVER_FILES selection at a time.
set -euo pipefail
out=$(realpath "$1")
mkdir "$out"
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
graph=benchmarks/vrx/gpu/graph
lib=vendor/vrx
glslc -mfmt=c "$graph/scene.vert" -o "$build/indexed_spv.h"
glslc -mfmt=c -DARRAY "$graph/scene.vert" -o "$build/array_spv.h"
glslc -mfmt=c -DPLAIN "$lib/tests/ids.frag" -o "$build/fragment_spv.h"
glslc -mfmt=c "$graph/cull.comp" -o "$build/buffer_spv.h"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$build" -I"$lib/include" -I"$lib/src/rendering" -I"$lib/tests/support" \
    "$graph/quotas.c" "$lib"/src/rendering/{*.c,recording/*.c,constraints/*.c,compiler/*.c,resources/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c} \
    -Wl,--wrap={vkCmdCopyBuffer,SDL_UploadToGPUBuffer} "${libs[@]}" -o "$build/quotas"
for api in sdl vulkan; do
    VK_LAYER_VALIDATE_SYNC=1 "$build/quotas" "$api" audit 2>&1 | tee "$out/$api.log"
    if grep -Eq 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' "$out/$api.log"; then exit 1; fi
done
for order in forward reverse; do
    for api in sdl vulkan; do
        file=$api-$order.csv
        "$build/quotas" "$api" "$order" > "$build/$file"
        gzip -nc "$build/$file" > "$out/$file.gz"
        gzip -dc "$out/$file.gz" | cmp - "$build/$file"
    done
done
