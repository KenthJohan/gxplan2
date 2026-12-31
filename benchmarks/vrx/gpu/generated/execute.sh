#!/usr/bin/env bash
# Build the execution experiment independently of the object-only probe.
set -euo pipefail
out=$1
src=benchmarks/vrx/gpu/generated
mkdir "$out"
shader() {
    local name=$1
    shift
    glslc "$@" -o "$out/$name.spv"
    spirv-val --target-env vulkan1.3 "$out/$name.spv"
    glslc -mfmt=c "$@" -o "$out/$name.h"
}
shader runs_vert -DRUNS vendor/vrx/tests/visibility.vert
shader fragment_spv vendor/vrx/tests/ids.frag
shader classify vendor/vrx/tests/runs.comp
shader scatter -DCOMPACT vendor/vrx/tests/runs.comp
shader groups "$src/groups.comp"
shader sequences "$src/sequences.comp"
shader selection_vert "$src/selection.vert"
shader selection_frag "$src/selection.frag"
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$out" "$src/execute.c" -lvulkan -o "$out/execute"
