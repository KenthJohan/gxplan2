#!/usr/bin/env bash
# Compare the pre-6G.3A and current CPU builds in ABBA order.
set -euo pipefail
mkdir "$1"
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
git archive 09abae0 vendor/vrx tests | tar -x -C "$build"
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
for version in control current; do
    (
        if [[ $version == control ]]; then
            cd "$build"
            workload=(tests/vrx_baseline.c tests/vrx_test_gpu.c)
        else
            workload=(vendor/vrx/src/backend/*.c vendor/vrx/src/graph/*.c -Ivendor/vrx/tests/support benchmarks/vrx/cpu/vrx_baseline.c vendor/vrx/tests/support/test_gpu.c)
        fi
        cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include \
            "${workload[@]}" vendor/vrx/src/*.c \
            vendor/vrx/src/{recording,resources,compiler,backend/sdlgpu}/*.c \
            "${sdl[@]}" -o "$build/$version"
    )
done
for trial in control-1 current-1 current-2 control-2; do
    if [[ ${2:-} == --standard ]]; then
        "$build/${trial%-*}" > "$1/$trial.csv"
    else
        "$build/${trial%-*}" --controls | gzip -n > "$1/$trial.csv.gz"
    fi
done
if [[ ${2:-} == --standard ]]; then exit 0; fi
python3 -B benchmarks/tools/vrx_percentiles.py "$1"/{control-1,current-1,current-2,control-2}.csv.gz > "$1/percentiles.csv"
