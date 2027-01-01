#!/usr/bin/env bash
# From the repository root. One pinned CPU, eight alternating pairs.
set -euo pipefail
out=$(realpath -m "${1:?Supply a fresh output directory}")
mkdir "$out"
git archive a862ca2 vendor/vrx | tar -xf - -C "$out"
# The control uses the former combined node and step layout.
git archive ea437e3 benchmarks/vrx/cpu/work-batches.c | tar -xf - -C "$out"
probes=$PWD/benchmarks/vrx/cpu
for side in before after; do
    root=$PWD/vendor/vrx
    work=src/work/compiler
    batch=src/rendering/compiler/batch.c
    work_probe=$probes/work-batches.c
    if [[ $side == before ]]; then
        root=$out/vendor/vrx
        work=src/work
        batch=src/compiler/batch.c
        work_probe=$out/benchmarks/vrx/cpu/work-batches.c
    fi
    (
        cd "$root"
        flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude -Itests/support)
        for kind in production exchange select; do
            src=("$batch")
            if [[ $kind != production ]]; then
                src+=(tests/exchange/trials.c -Wl,--wrap=vrx_batch_phase)
                if [[ $side == after ]]; then src+=(tests/exchange/score.c); fi
                if [[ $kind == select ]]; then src+=(-DVRX_TEST_SELECT); fi
            fi
            gcc "${flags[@]}" "$probes/batches.c" "${src[@]}" -Wl,--wrap=realloc -o "$out/$side-$kind"
        done
        gcc -std=c11 -pedantic-errors -O2 -Wall -Wextra -Werror -Iinclude -I"$work" \
            "$work_probe" "$work"/*.c -o "$out/$side-work"
    )
done
echo 'pair,side,case,batches,repeats,total_thread_ns' > "$out/times.csv"
for pair in {1..8}; do
    sides=(before after)
    if ((pair % 2 == 0)); then sides=(after before); fi
    for kind in production exchange select work; do
        for side in "${sides[@]}"; do
            taskset -c "${CPU:-4}" "$out/$side-$kind" "$kind" |
                sed "s/^/$pair,$side,/" >> "$out/times.csv"
        done
    done
done
