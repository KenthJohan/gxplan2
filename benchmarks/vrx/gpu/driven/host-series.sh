#!/usr/bin/env bash
# Requires the CPU executables from benchmarks/run.sh (standard flags)
# and the placed builds from host.sh. Alternate the first build per round.
set -euo pipefail
out=$1
dest=$2
mkdir "$dest"
for round in {1..6}; do
    names=(d729bb7 base)
    if ((round%2==0)); then names=(base d729bb7); fi
    for build in "${names[@]}"; do
        taskset -c 4-7 "$out/cpu-$build" > "$dest/$build-$round.csv"
    done
    for layout in normal page; do
        unset VRX_PROBE_PAGES
        if [[ $layout == page ]]; then export VRX_PROBE_PAGES=1; fi
        for offset in 0 16 32 48; do
            for build in "${names[@]}"; do
                root=$out/host-$build
                prefix=$dest/$build-$layout-$offset-$round
                taskset -c 4 "$root/3-$offset" > "$prefix-validate.csv"
                taskset -c 4-7 "$root/2-$offset" > "$prefix-standard.csv"
            done
        done
    done
    unset VRX_PROBE_PAGES
    names=(base 56a0bcb)
    if ((round%2==0)); then names=(56a0bcb base); fi
    for build in "${names[@]}"; do
        taskset -c 4-7 "$out/cpu-$build" > "$dest/gather-$build-$round.csv"
        taskset -c 4 "$out/host-$build/3-0" > "$dest/gather-$build-$round-validate.csv"
    done
done
for round in {1..6}; do
    names=(stack register)
    if ((round%2==0)); then names=(register stack); fi
    for offset in 0 16 32 48; do
        for variant in "${names[@]}"; do
            taskset -c 4 "$out/host-base/$variant-$offset" > "$dest/$variant-$offset-$round.csv"
        done
    done
done
