#!/usr/bin/env bash
set -euo pipefail
o=$(realpath "$1")
for rev in 537d503 d729bb7 678ff78 9af4e82; do
    mkdir "$o/src-$rev"
    git archive "$rev" benchmarks vendor support | tar -xf - -C "$o/src-$rev"
done
jobs=()
for rev in 537d503 678ff78 9af4e82; do
    (cd "$o/src-$rev"; bash benchmarks/external/build.sh "$o/$rev" --vulkan --controls) >"$o/$rev-build.log" 2>&1 &
    jobs+=($!)
done
for rev in d729bb7 678ff78 9af4e82; do
    (cd "$o/src-$rev"; bash benchmarks/vrx/gpu/driven/visibility.sh "$o/$rev-views"; bash benchmarks/vrx/gpu/driven/visibility.sh "$o/$rev-light" --light) >"$o/$rev-views-build.log" 2>&1 &
    jobs+=($!)
done
for check in equivalence vulkan-commands; do
    (cd "$o/src-9af4e82"; bash vendor/vrx/tests/run.sh --"$check") > "$o/before-$check.log" 2>&1
    tail -4 "$o/before-$check.log"
done
for j in "${jobs[@]}"; do wait "$j"; done
for file in "$o"/*/{visibility,compare}; do sha256sum "$file"; nm -S "$file" | grep ' vrx_validate_commands$'; done
