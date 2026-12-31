#!/usr/bin/env bash
# Paired diagnostic only. Both builds log the same existing compiler clocks.
set -euo pipefail
out=$(realpath "${1:?new directory}")
mkdir "$out"
bash vendor/vrx/tests/grouping/variant.sh "$out/variant"
for side in before after; do
    tree="$out/src-$side"
    mkdir "$tree"
    git archive cc82332 vendor benchmarks support | tar -xf - -C "$tree"
    if [[ $side == after ]]; then
        cp -R "$out/variant/src" "$tree/vendor/vrx/"
    fi
    (
        cd "$tree"
        src=benchmarks/external
        sed -i '/uint64_t argument_ns;/a\    vrx_compile_stats_t stages;' "$src/scene.h"
        sed -i '/o->instance = stats.instance_ns;/a\    o->stages = stats;' "$src/sdl.c"
        sed -i '/Observation o = samples\[k\];/a\        printf("resolve_ns=%" PRIu64 " gather_ns=%" PRIu64 " packet_ns=%" PRIu64 " partition_ns=%" PRIu64 " sort_ns=%" PRIu64 " batch_ns=%" PRIu64 " allocate_ns=%" PRIu64 " copy_ns=%" PRIu64 " ", o.stages.resolve_ns, o.stages.gather_ns, o.stages.validate_ns, o.stages.partition_ns, o.stages.sort_ns, o.stages.batch_ns, o.stages.allocate_ns, o.stages.copy_ns);' "$src/main.c"
        bash "$src/build.sh" "$out/$side" --vulkan --controls
    )
done
