#!/usr/bin/env bash
set -euo pipefail
out=$1
mkdir "$out"
glslc -mfmt=c -DRUNS vendor/vrx/tests/visibility.vert -o "$out/runs_vert.h"
glslc -mfmt=c vendor/vrx/tests/ids.frag -o "$out/fragment_spv.h"
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$out" benchmarks/vrx/gpu/generated/support.c -lvulkan -o "$out/support"
