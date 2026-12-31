#!/usr/bin/env bash
# Exercise the complete private walk through the same deterministic targets.
set -euo pipefail
out=$(realpath -m "${1:?fresh directory}")
mkdir "$out"
cp -R vendor/{vrx,work} "$out"
patch --batch --fuzz=0 -p1 -d "$out/vrx" < benchmarks/vrx/gpu/validation/fragment.patch
for target in equivalence vulkan-commands; do
    bash vendor/vrx/tests/run.sh "--$target" > "$out/$target.log"
    bash "$out/vrx/tests/run.sh" "--$target" > "$out/fragment-$target.log"
    cmp "$out/$target.log" "$out/fragment-$target.log"
    grep -E 'legal streams|faults detected|unsupported runs' "$out/$target.log"
done
