#!/usr/bin/env bash
# One process per configuration, paired in both renderer orders.
set -euo pipefail
out=$1
mkdir "$out"
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
bash benchmarks/external/build.sh "$build"
export VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing
for mode in 0 2 1 3; do
    for run in 1 2; do
        renderers=(0 1 2)
        if [[ $run == 2 ]]; then renderers=(2 1 0); fi
        scenes=({0..4})
        if [[ $mode == 2 || $mode == 3 ]]; then renderers=(0); fi
        if [[ $mode == 3 ]]; then scenes=(2 3); fi
        for scene in "${scenes[@]}"; do
            for renderer in "${renderers[@]}"; do
                reference=0
                if [[ $mode == 0 && $run == 1 && $renderer == 0 ]]; then reference=1; fi
                name=$mode-$run-$scene-$renderer
                echo "$name"
                "$build/compare" "$renderer" "$scene" "$mode" "$build/ref-$scene" "$reference" > "$build/$name.log"
                echo "case=$name" >> "$build/samples.log"
                cat "$build/$name.log" >> "$build/samples.log"
            done
        done
    done
done
gzip -nc "$build/samples.log" > "$out/samples.log.gz"
gzip -dc "$out/samples.log.gz" | cmp - "$build/samples.log"
python3 -B benchmarks/external/samples.py "$out" > "$out/summary.csv"
