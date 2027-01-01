#!/usr/bin/env bash
# The private encoding experiments build against isolated source trees.
set -euo pipefail
out=$1
tests=vendor/vrx/tests
glslc -mfmt=c "$tests/buffer.comp" -o "$out/buffer_spv.h"
glslc -mfmt=c "$tests/instances.vert" -o "$out/instances_spv.h"
glslc -mfmt=c "$tests/minimap.vert" -o "$out/minimap_spv.h"
glslc -mfmt=c "$tests/ids.vert" -o "$out/indexed_spv.h"
glslc -mfmt=c -DARRAY "$tests/ids.vert" -o "$out/array_spv.h"
glslc -mfmt=c -DARRAY -DTINT "$tests/ids.vert" -o "$out/tint_spv.h"
glslc -mfmt=c "$tests/ids.frag" -o "$out/fragment_spv.h"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
for tree in vendor/vrx/src "$out"/src-{original,first,fused}; do
    echo "$tree"
    cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -I"$tests/support" -I"$out" \
        "$tests/ids.c" "$tree"/rendering/*.c "$tree"/rendering/{recording,resources,constraints,compiler,backend,backend/sdlgpu,backend/vulkan}/*.c \
        "${libs[@]}" -o "$out/check-ids"
    VK_LAYER_VALIDATE_SYNC=1 "$out/check-ids" 2>&1 | tee "$out/ids.log"
    if grep -Eq 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' "$out/ids.log"; then exit 1; fi
    echo "SDL and Vulkan shader IDs and images passed"
done
