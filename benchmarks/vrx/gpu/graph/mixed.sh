#!/usr/bin/env bash
# Use the archived sources and shaders from paired.sh OUT reuse.
set -euo pipefail
out=$(realpath "$1")
probe=$PWD/benchmarks/vrx/gpu/graph
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
echo 'version,api,mode,scene,indexed,arrays,records,tables,owner_B,owner_capacity_B,selection_B,selection_capacity_B,compiler_B' > "$out/mixed.csv"
for version in 7h current; do
    (
        lib=vendor/vrx/src/rendering
        constraints=constraints
        if [[ $version == 7h ]]; then
            cd "$out/7h"
            lib=vendor/vrx/src
            constraints=graph
        fi
        build="$out/graph-$version"
        mkdir -p "$build/mixed"
        # Match the shared-input upload log size and allow a 10,001st packet.
        sed 's/MAX_DRAWS + 256/mode == VRX_COMPILE_REFERENCE ? 20003 : 10003/' \
            benchmarks/vrx/gpu/graph/device.h > "$build/mixed/device.h"
        cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$build/mixed" -I"$build" \
            -Ivendor/vrx/include -I"$lib" -Ivendor/vrx/tests/support "$probe/mixed.c" \
            "$lib"/{*.c,recording/*.c,"$constraints"/*.c,resources/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c} \
            "${libs[@]}" -o "$build/mixed/run"
        for api in sdl vulkan; do
            for mode in 0 1; do
                VK_LAYER_VALIDATE_SYNC=1 "$build/mixed/run" "$api" "$mode" > "$out/rows" 2> "$out/validation.log" || {
                    cat "$out/validation.log" >&2
                    exit 1
                }
                if grep -E 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' "$out/validation.log" "$out/rows"; then exit 1; fi
                sed "s/^/$version,$api,$mode,/" "$out/rows" >> "$out/mixed.csv"
            done
        done
    )
done
for version in 7h current; do
    for api in sdl vulkan; do
        diff -u <(grep '^7h,sdl,' "$out/mixed.csv" | cut -d, -f3-12) \
                <(grep "^$version,$api," "$out/mixed.csv" | cut -d, -f3-12)
    done
done
