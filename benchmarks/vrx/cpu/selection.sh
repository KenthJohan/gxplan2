#!/usr/bin/env bash
# Untimed Work-only links and public comparison. Optional second argument
# selects the control revision. The original Milestone 21 control is the default.
set -euo pipefail
out=$(realpath -m "${1:?Supply a fresh output directory}")
mkdir "$out"
control=$(git rev-parse --verify "${2:-38b6afb}^{commit}")
git archive "$control" vendor/vrx/{src/work,tests/work,include/vrx/vrx_work.h} | tar -xf - -C "$out"
current=$PWD/vendor/vrx
# The measured entry takes the same declarations on both sides. Each
# revision's consumer checks its own plan finalizer independently.
work_api() {
    cc -std=c11 -E -P -x c "$1/include/vrx/vrx_work.h" |
        sed -E '/^void work_(free|plan_fini)\(work_plan \*plan\);$/d'
}
work_api "$out/vendor/vrx" > "$out/control.api"
work_api "$current" > "$out/current.api"
cmp "$out/control.api" "$out/current.api"
flags=(-std=c11 -pedantic-errors -O2 -g -Wall -Wextra -Werror -Iinclude)
cases=(tests/work/{compiler,reference,replay,large,grouping,blocks}.c)
probe=$PWD/benchmarks/vrx/cpu/consolidation.c
read -ra sdl <<<"$(pkg-config --cflags sdl3)"
for side in before after; do
    root=$current
    if [[ $side == before ]]; then root=$out/vendor/vrx; fi
    # The consolidation control still shipped the comparison policies.
    if [[ $side == before && $control == 429fd35* ]]; then
        policies=()
    else
        policies=(tests/work/policies.c)
    fi
    for area in src/work tests/work; do
        printf '%s %s lines / bytes ' "$side" "$area"
        find "$root/$area" -name '*.[ch]' -exec cat {} + | wc -lc
    done
    for compiler in gcc clang-19; do
        dir=$out/$side-$compiler
        mkdir "$dir"
        (
            cd "$root"
            # Each revision supplies its own standalone Work sources.
            mapfile -t sources < <(find src/work -name '*.c' | sort)
            for file in "${sources[@]}"; do
                "$compiler" "${flags[@]}" -fstack-usage -c "$file" -o "$dir/${file##*/}.o"
            done
            ar rcs "$dir/work.a" "$dir"/*.c.o
            "$compiler" "${flags[@]}" tests/work/consumer.c "$dir/work.a" -o "$dir/consumer"
            "$dir/consumer"
            "$compiler" "${flags[@]}" "${cases[@]}" "${policies[@]}" "$dir/work.a" -o "$dir/tests"
            cd "$dir"
            echo "$side $compiler"
            size -A consumer tests | grep -E '(:$|^\.(text|bss) )'
            objdump -dl consumer > code
            nm -S consumer > symbols
            if ((${#policies[@]})); then
                if grep -E '(classes|regions)\.h:|policies\.c:|work_compile_policy|compile_comparison|work_group_classes|schedule_classes' code; then exit 1; fi
            else
                grep -q 'classes\.h:' code
            fi
            # Only the public entry of this revision is visible to the probe.
            ld -r ./*.c.o -o module.o
            objcopy -G work_compile module.o
            objcopy --redefine-sym work_compile=measured_compile module.o
        )
        (
            cd "$current"
            # Same current fixtures on both sides. Only this allocation probe
            # uses the SDL headers. No rendering source or library is linked.
            "$compiler" "${flags[@]}" "${sdl[@]}" "${cases[@]}" tests/work/policies.c src/work/compiler/*.c "$probe" "$dir/module.o" \
                -Wl,--wrap={malloc,calloc,realloc,free,work_compile} -o "$dir/check"
            "$dir/check" > "$dir/plans.log"
            grep -c '^work ' "$dir/plans.log"
            grep '^work 10000 0 ' "$dir/plans.log"
        )
        # Match diagnostics, retained bytes and every observation across
        # revisions. Require identical costs across compilers per revision.
        grep '^work ' "$dir/plans.log" > "$dir/costs.log"
        sed -E '/^work /s/ allocations=.* plan_B=/ plan_B=/' "$dir/plans.log" > "$dir/observations.log"
        cmp "$out/before-gcc/observations.log" "$dir/observations.log"
        cmp "$out/$side-gcc/costs.log" "$dir/costs.log"
    done
done
echo "Matched public plans, diagnostics and replays. Compare before-gcc/costs.log and after-gcc/costs.log for allocation changes."
