#!/usr/bin/env bash
# Matched static consumers and untimed differential checks. Run at repo root.
set -euo pipefail
out=$(realpath -m "${1:?Supply a fresh output directory}")
control=${2:-429fd35}
bash benchmarks/vrx/cpu/selection.sh "$out" "$control"
git archive "$control" vendor/vrx | tar -xf - -C "$out"
current=$PWD/vendor/vrx
probe=$PWD/benchmarks/vrx/cpu/consolidation.c
read -ra sdl <<<"$(pkg-config --cflags sdl3)"
wrap=(-Wl,--wrap={malloc,calloc,realloc,free})
flags=(-O2 -g -Wall -Wextra -Werror -Iinclude)
for side in before after; do
    root=$current
    if [[ $side == before ]]; then root=$out/vendor/vrx; fi
    (
        cd "$root"
        echo "$side production and test C lines / bytes"
        for area in src tests; do
            find "$area" -name '*.[ch]' -print0 | xargs -0 cat | wc -lc
        done
        # The public graph builder projects renderer-specific work IDs.
        if [[ $side == before && ! -d src/rendering ]]; then
            sources=(src/{*.c,recording/*.c,resources/*.c,graph/*.c,compiler/*.c,backend/*.c})
        else
            sources=(src/rendering/{*.c,recording/*.c,resources/*.c,constraints/*.c,compiler/*.c,backend/*.c})
        fi
        cc "${flags[@]}" -std=gnu11 -pthread -Itests/support "${sdl[@]}" -DVRX_GRAPH_SPACE \
            tests/graph.c "$probe" "${sources[@]}" \
            "${wrap[@]}" -Wl,--wrap=vrx_graph_build -o "$out/$side-graph"
        "$out/$side-graph" > "$out/$side-graph.log"
        grep -c '^allocations=' "$out/$side-graph.log"
    )
done
cmp "$out/"{before,after}-graph.log
echo "Matched public renderer graph allocations"
