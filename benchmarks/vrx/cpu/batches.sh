#!/usr/bin/env bash
# From the repository root. One pinned CPU, eight alternating pairs.
set -euo pipefail
out=$(realpath -m "${1:?Supply a fresh output directory}")
mkdir "$out"
git archive e7ac1bd vendor/vrx | tar -xf - -C "$out"
probe=$PWD/benchmarks/vrx/cpu/batches.c
for side in before after; do
    root=$PWD/vendor/vrx
    if [[ $side == before ]]; then root=$out/vendor/vrx; fi
    (
        cd "$root"
        flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude -Itests/support)
        if [[ $side == before ]]; then
            flags+=(-DCONTROL_E7AC1BD)
            patch --batch --fuzz=0 -s -o "$out/control.c" src/compiler/batch.c < tests/exchange/batch.patch
        fi
        for kind in production exchange select; do
            src=(src/compiler/batch.c)
            if [[ $kind != production ]]; then
                if [[ $side == before ]]; then
                    src=(-Isrc/compiler -Itests/exchange "$out/control.c")
                else
                    src+=(tests/exchange/trials.c -Wl,--wrap=vrx_batch_phase)
                fi
                if [[ $kind == select ]]; then src+=(-DVRX_TEST_SELECT); fi
            fi
            gcc "${flags[@]}" "$probe" "${src[@]}" -Wl,--wrap=realloc -o "$out/$side-$kind"
        done
    )
done
echo 'pair,side,case,draws,repeats,total_thread_ns' > "$out/times.csv"
for pair in {1..8}; do
    sides=(before after)
    if ((pair % 2 == 0)); then sides=(after before); fi
    for kind in production exchange select; do
        for side in "${sides[@]}"; do
            taskset -c "${CPU:-4}" "$out/$side-$kind" "$kind" |
                sed "s/^/$pair,$side,/" >> "$out/times.csv"
        done
    done
done
