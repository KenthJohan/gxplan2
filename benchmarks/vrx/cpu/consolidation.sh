#!/usr/bin/env bash
# Matched static consumers and untimed differential checks. Run at repo root.
set -euo pipefail
out=$(realpath -m "${1:?Supply a fresh output directory}")
mkdir "$out"
git archive 429fd35 vendor/vrx | tar -xf - -C "$out"
current=$PWD/vendor/vrx
probe=$PWD/benchmarks/vrx/cpu/consolidation.c
cmp "$out/vendor/vrx/include/vrx/vrx_work.h" "$current/include/vrx/vrx_work.h"
read -ra sdl <<<"$(pkg-config --cflags sdl3)"
wrap=(-Wl,--wrap={malloc,calloc,realloc,free})
flags=(-O2 -g -Wall -Wextra -Werror -Iinclude)
portable=(-std=c11 -pedantic-errors "${flags[@]}")
cases=(tests/work/{compiler,reference,replay,large,grouping,blocks}.c)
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
        cc "${flags[@]}" -std=gnu11 -pthread -Itests/support "${sdl[@]}" -DVRX_GRAPH_SPACE \
            tests/graph.c "$probe" src/{*.c,recording/*.c,resources/*.c,graph/*.c,compiler/*.c,backend/*.c} \
            "${wrap[@]}" -Wl,--wrap=vrx_graph_build -o "$out/$side-graph"
        "$out/$side-graph" > "$out/$side-graph.log"
        grep -c '^allocations=' "$out/$side-graph.log"
    )
    for compiler in gcc clang-19; do
        dir=$out/$side-$compiler
        mkdir "$dir"
        (
            cd "$root"
            echo "$side $compiler"
            for file in src/work/*.c; do
                "$compiler" "${portable[@]}" -fstack-usage -c "$file" -o "$dir/${file##*/}.o"
            done
            ar rcs "$dir/work.a" "$dir"/*.c.o
            "$compiler" "${portable[@]}" tests/work/consumer.c "$dir/work.a" -o "$dir/consumer"
            "$dir/consumer"
            if [[ $side == after ]]; then cases+=(tests/work/policies.c); fi
            "$compiler" "${portable[@]}" "${cases[@]}" "$dir/work.a" -o "$dir/tests"
            size -A "$dir/consumer" "$dir/tests" | grep -E '(:$|^\.(text|bss) )'
            objdump -dl "$dir/consumer" > "$dir/code"
            nm -S "$dir/consumer" > "$dir/symbols"
            # Inspect source lines too. Clang inlines the entire class merge.
            if [[ $side == after ]]; then
                if grep -E 'work_compile_policy|classes\.h:|policies\.c:|work_group_classes|schedule_classes' "$dir/code"; then exit 1; fi
            else
                grep -q 'classes\.h:' "$dir/code"
            fi
            # Keep each revision's private calls local. Expose just its
            # public entry under the probe name in a separate test link.
            ld -r "$dir"/*.c.o -o "$dir/module.o"
            objcopy -G work_compile "$dir/module.o"
            objcopy --redefine-sym work_compile=measured_compile "$dir/module.o"
        )
        (
            cd "$current"
            "$compiler" -std=c11 "${flags[@]}" "${sdl[@]}" "${cases[@]}" tests/work/policies.c \
                src/work/*.c "$probe" "$dir/module.o" "${wrap[@]}" -Wl,--wrap=work_compile -o "$dir/check"
            "$dir/check" > "$dir/plans.log"
            grep -q '^work 10000 0 ' "$dir/plans.log"
            grep -c '^work ' "$dir/plans.log"
        )
    done
done
cmp "$out/"{before,after}-graph.log
for log in "$out"/*/plans.log; do cmp "$out/before-gcc/plans.log" "$log"; done
echo "Matched public plans, diagnostics, checked replays and allocation reports"
