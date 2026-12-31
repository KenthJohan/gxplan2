#!/usr/bin/env bash
# Build the generated-only probe alongside the original controls.
set -euo pipefail
out=$1
src=benchmarks/vrx/gpu/generated
bash -x "$src/execute.sh" "$out"
for file in bounded.comp order.vert order.frag; do
    name=${file/./_}
    glslc --target-env=vulkan1.1 "$src/$file" -o "$out/$name.spv"
    spirv-val --target-env vulkan1.3 "$out/$name.spv"
    glslc --target-env=vulkan1.1 -mfmt=c "$src/$file" -o "$out/$name.h"
done
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$out" "$src/verify.c" -lvulkan -o "$out/verify"
