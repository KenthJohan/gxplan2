#!/usr/bin/env bash
set -euo pipefail
out=$1
src=benchmarks/vrx/gpu/driven/isolated
mkdir "$out"
shader() {
    glslc --target-env=vulkan1.3 -mfmt=c "$src/grid.$1" "-D$2" -o "$out/$2.h"
}
shader vert GRID
shader mesh MESH
shader frag GROUPED
shader frag PACKED
shader frag BINDLESS
cc -std=gnu11 -O3 -Wall -Wextra -Werror -I"$out" "$src/grid.c" -lvulkan -o "$out/grid"
