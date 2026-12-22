#!/usr/bin/env bash
set -euo pipefail
out=$(realpath "$1")
mkdir -p "$out/fixtures"
git archive 74f110c95dfa63592681fe383ed6f11fd420aa97 \
    benchmarks/vrx/{cpu,gpu}/graph vendor/vrx/{tests,src,include} support/rendering |
    tar -xf - -C "$out/fixtures"
root=$PWD
cd "$out/fixtures"
bench=benchmarks/vrx/gpu/graph
cpu=benchmarks/vrx/cpu/graph
tests=vendor/vrx/tests
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$bench" -I"$cpu" -I"$out")
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
mkdir -p "$out/base"
git -C "$root" archive 3f5605bb4d739bf59b25dc0f45a927724e72f16b vendor/vrx/{include,src} |
    tar -xf - -C "$out/base" --strip-components=2
mkdir -p "$out/base/tests"
cp -R "$tests/support" "$out/base/tests/"
patch -s -F0 -d "$out/base" -p1 < "$cpu/probes.patch"
glslc -mfmt=c "$bench/scene.vert" -o "$out/indexed_spv.h"
glslc -mfmt=c -DARRAY "$bench/scene.vert" -o "$out/array_spv.h"
glslc -mfmt=c -DPLAIN "$tests/ids.frag" -o "$out/fragment_spv.h"
glslc -mfmt=c "$bench/cull.comp" -o "$out/buffer_spv.h"
cc "${flags[@]}" -I"$out/base/include" -r "$out"/base/src/{*.c,recording/encoder.c,resources/*.c,backend/{*.c,sdlgpu/*.c,vulkan/*.c}} -o "$out/shared.o"

build_arm() {
    local arm=$1 tree="$out/$1"
    local opts=(-I"$tree/include" -I"$tree/src" -I"$tree/tests/support")
    cp -R "$out/base" "$tree"
    case $arm in
        pair|split|pairlive)
            patch -s -F0 -d "$tree" -p1 < "$cpu/pair.patch" ;;
        exact) patch -s -F0 -d "$tree" -p1 < "$cpu/exact.patch" ;;
        reuse) patch -s -F0 -d "$tree" -p1 < "$bench/reuse.patch"; opts+=(-DREUSE_KEYS) ;;
        7e|live) ;;
        *) exit 2 ;;
    esac
    case $arm in
        split) patch -s -F0 -d "$tree" -p1 < "$cpu/split.patch"; opts+=(-DSPLIT) ;;
        live|pairlive)
            # Pair has one extra allocation to retire in the new shared cleanup.
            if [[ $arm == pairlive ]]; then
                sed -i '/drop(LOOKUP, g.slots);/d' "$tree/src/graph/graph.c"
            fi
            patch -s -F0 -d "$tree" -p1 < "$bench/live.patch"
            if [[ $arm == pairlive ]]; then
                sed -i '/drop(ARCS, g->arcs);/a\	drop(LOOKUP, g->slots);' "$tree/src/graph/graph.c"
            fi
            opts+=(-DLIVE_ONLY) ;;
    esac
    cc "${flags[@]}" "${opts[@]}" -r "$tree"/src/compiler/*.c -o "$tree/compiler.o"
    local sources=("$tree"/src/{recording/logical.c,graph/*.c} "$tree/compiler.o" "$out/shared.o")
    cc "${flags[@]}" "${opts[@]}" -DPROFILE "$bench/run.c" "${sources[@]}" "${libs[@]}" -o "$tree/time"
    cc "${flags[@]}" "${opts[@]}" -DAUDIT "$bench/run.c" "$cpu/workspace.c" "${sources[@]}" "${libs[@]}" \
        -Wl,--wrap={vkCmdCopyBuffer,SDL_UploadToGPUBuffer} -o "$tree/audit"
    cc "${flags[@]}" "${opts[@]}" -r "${sources[@]}" -o "$tree/library.o"
    cc "${flags[@]}" "${opts[@]}" "$cpu/run.c" "$cpu/workspace.c" "$tree/library.o" "${libs[@]}" -o "$tree/cpu"
    local extra=()
    for suite in graph integration compute copies; do
        extra=()
        if [[ $suite != graph ]]; then
            extra+=("$bench/compile_trace.c" -Wl,--wrap=vrx_frame_compile)
        elif [[ $arm == live || $arm == pairlive ]]; then
            extra+=("$bench/equivalence.c" -Wl,--wrap=vrx_graph_build)
        fi
        cc "${flags[@]}" "${opts[@]}" "$tests/$suite.c" "${extra[@]}" "$tests/support/test_gpu.c" "$tree/library.o" "${libs[@]}" -o "$tree/$suite"
        "$tree/$suite" > "$tree/$suite.trace"
        if [[ $suite != graph ]]; then
            test -s "$tree/$suite.trace"
            cmp "$out/7e/$suite.trace" "$tree/$suite.trace"
        fi
    done
    echo "$arm graph, integration, compute and copy tests passed"
}
shift
for arm in "$@"; do build_arm "$arm"; done
