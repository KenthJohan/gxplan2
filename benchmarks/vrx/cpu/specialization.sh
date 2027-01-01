#!/usr/bin/env bash
# Run from the repository root with full history. Keep control code intact
# and give each renderer the same projection, replay and allocation fixtures.
set -euo pipefail
out=$(realpath -m "${1:?Supply a fresh result directory}")
profile=${2:-}
if [[ -n $profile && $profile != --profile ]]; then echo "Expected --profile" >&2; exit 2; fi
mkdir "$out"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
bench=benchmarks/vrx/cpu
graph=$tmp/$bench/graph
git archive 74f110c "$bench"/graph/{run.c,workspace.c,probe.h} | tar -xf - -C "$tmp"
control=${VRX_GRAPH_CONTROL:-6f877ae}
git archive "$control" vendor/vrx benchmarks/vrx/cpu/projection-times.c | tar -xf - -C "$tmp"
# Use the expanded Milestone 23 cases with their original private calls and includes.
git archive 7d3d8c2 vendor/vrx/tests/{graph.c,plans.c,equivalence,support/projection.h} \
    "$bench"/{arrays,joins,specialization}.c benchmarks/vrx/gpu/graph/space.h | tar -xf - -C "$tmp"
# Both Milestone 23 controls kept compact results in a separate array.
sed -Ei 's/->projections\[([[:alnum:]]+)\]\.execution/->executions[\1]/g' "$tmp/vendor/vrx/tests/plans.c"
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
build() (
    cd "$1"
    name=$2
    prefix=$tmp/$name
    lib=vendor/vrx
    work_src=$lib/src/work/compiler
    render=$lib/src/rendering
    constraints=constraints
    join=vrx_recording_join_inputs
    hooks=(-Wl,--wrap={vrx_declare_render_dependencies,vrx_resolve_storage_hazards,vrx_build_region_lifetimes})
    if [[ $name == before ]]; then
        work_src=$lib/src/work
        render=$lib/src
        constraints=graph
        join=vrx_graph_join
        hooks=(-Wl,--wrap={vrx_graph_dependencies,vrx_graph_select,vrx_graph_lifetimes})
    fi
    work_tests=$lib/tests/work
    flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$lib/include" -I"$render" -I"$lib/tests/support")
    src=("$render"/{*.c,recording/*.c,"$constraints"/*.c,resources/*.c,compiler/*.c,backend/*.c})
    if [[ $profile ]]; then
        # Each revision clocks declaration return through storage preparation.
        cc "${flags[@]}" -DPROFILE -I"$graph" "$graph"/{run,workspace}.c "$bench/projection-times.c" "${src[@]}" \
            "${hooks[@]}" -o "$prefix-profile"
        return
    fi
    cc "${flags[@]}" -r "${src[@]}" -o "$prefix.o"
    for suite in graph plans; do
        cc "${flags[@]}" "$lib/tests/$suite.c" "$prefix.o" -o "$prefix-$suite"
        VRX_TRACE_PROJECTIONS=1 "$prefix-$suite" > "$out/$name-$suite.txt"
    done
    # Compare production on both sides. The newer runner also builds private variants.
    cc "${flags[@]}" -I"$work_tests" "$lib"/tests/equivalence/*.c "$work_tests/reference.c" \
        "$lib/tests/support/test_gpu.c" "$prefix.o" "$render"/backend/sdlgpu/*.c "${sdl[@]}" -o "$prefix-equivalence"
    "$prefix-equivalence" > "$out/$name-equivalence.txt"
    for suite in arrays joins; do
        extra=()
        if [[ $suite == joins ]]; then extra=(-Wl,--wrap={"$join",vrx_instantiate}); fi
        cc "${flags[@]}" "$bench/$suite.c" "$lib/tests/support/test_gpu.c" "${src[@]}" "$render"/backend/sdlgpu/*.c \
            -Wl,--wrap={malloc,calloc,realloc} "${extra[@]}" "${sdl[@]}" -o "$prefix-$suite"
        "$prefix-$suite" > "$out/$name-$suite.csv"
    done
    cc "${flags[@]}" "$graph"/{run,workspace}.c "$prefix.o" -o "$prefix-public"
    cc "${flags[@]}" -DLIVE_ONLY "$graph"/{run,workspace}.c "$prefix.o" -o "$prefix-compact"
    flags+=(-I"$work_src")
    cc "${flags[@]}" -r "$work_src"/*.c -o "$prefix-work.o"
    cc "${flags[@]}" "$bench/specialization.c" "$prefix.o" "$prefix-work.o" -o "$prefix-stages"
    cc "${flags[@]}" -DVRX_ISOLATED_RANGES "$bench/specialization.c" "$prefix.o" "$prefix-work.o" -o "$prefix-isolated"
    cc "${flags[@]}" -DVRX_SPACE "$bench/specialization.c" "$prefix.o" "$prefix-work.o" \
        -Wl,--wrap={malloc,calloc,realloc,free} "${sdl[@]}" -o "$prefix-space"
    "$prefix-space" > "$out/$name-space.txt"
    # Temporary allocations can change. Match the retained products.
    awk '{print $1, $2, $NF}' "$out/$name-space.txt" > "$out/$name-retained.txt"
)
# Each side uses its own Work sources, including the private types inspected by the probe.
build "$tmp" before
# Only the working-tree build needs the new private paths and compact call.
sed -i 's@"graph/internal.h"@"constraints/internal.h"@' "$graph/workspace.c"
sed -i -e 's@"graph/execution.h"@"constraints/projection.h"@' \
    -e 's/vrx_execution_build(/vrx_build_compact_schedule(/' "$graph/run.c"
build "$PWD" after
if [[ $profile ]]; then
    suites=(profile)
else
    suites=(public compact stages isolated)
    for file in graph.txt plans.txt equivalence.txt arrays.csv joins.csv retained.txt; do
        cmp "$out/before-$file" "$out/after-$file"
    done
fi
for suite in "${suites[@]}"; do
    rounds=4
    if [[ $suite == stages || $suite == isolated ]]; then rounds=12; fi
    for ((run=1; run<=rounds; run++)); do
        builds=(before after)
        order=()
        if (( run % 2 == 0 )); then builds=(after before); fi
        if (( (run-1) % 4 >= 2 )) && [[ $suite == stages ]]; then order=(reverse); fi
        for arm in "${builds[@]}"; do
            file=$out/$arm-$suite-$run.csv
            taskset -c "${CPU:-4}" "$tmp/$arm-$suite" "${order[@]}" > "$file"
            if [[ $suite == stages || $suite == isolated ]]; then
                # Every other pair reverses the paths within each stage trial.
                cmp <(cut -d, -f1-3 "$out/before-$suite-1.csv" | sort) <(cut -d, -f1-3 "$file" | sort)
            else
                cmp <(cut -d, -f1-6 "$out/before-${suites[0]}-1.csv") <(cut -d, -f1-6 "$file")
            fi
        done
    done
done
