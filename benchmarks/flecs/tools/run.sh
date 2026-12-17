#!/usr/bin/env bash
# Run from the repository root with a fresh output directory.
set -euo pipefail
out=$1
mkdir "$out"
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
here=benchmarks/flecs/tools
bash "$here/controls.sh" "$out/controls"
bash "$here/build.sh" "$build"
export VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing
for mode in control published; do
    binary=$build/vrx_flecs_benchmark
    if [[ $mode == control ]]; then binary=$build/control/vrx_flecs_benchmark; fi
    mkdir "$out/$mode"
    for order in forward reverse; do
        "$binary" "$order" > "$out/$mode/$order.log"
    done
    taskset -c 2,3 "$binary" check > "$out/$mode/limited.log"
done
python3 -B "$here/samples.py" "$out"
