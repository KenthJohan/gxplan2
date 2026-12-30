#!/usr/bin/env bash
# Replay 9.6 raw windows without a GPU. Do not compare rounded CSV ratios.
set -euo pipefail
root=${1:-docs/data/vrx-9/integrated}
external=benchmarks/external
src=benchmarks/vrx/gpu/driven
scratch=$(mktemp -d)
trap 'rm -f "$scratch/summary.csv"; rmdir "$scratch"' EXIT

verify_summary() {
    local dir=$1
    shift
    echo "$dir"
    python3 -B "$@" > "$scratch/summary.csv"
    if [[ -e "$dir/summary.csv.gz" ]]; then
        gzip -cd "$dir/summary.csv.gz" | cmp - "$scratch/summary.csv"
    else
        cmp "$dir/summary.csv" "$scratch/summary.csv"
    fi
}
for group in core graphs threads scale; do
    verify_summary "$root/$group" "$external/integrated.py" "$group" "$root/$group"
done
for group in repeated indirect-pairs disabled stride-pairs stride-second; do
    command=("$external/paired_tables.py")
    case $group in
        indirect-pairs) command+=(--indirect) ;;
        disabled) command=("$external/disabled.py") ;;
        stride-*) command=("$external/disabled.py" --stride) ;;
    esac
    for dir in "$root/$group"/*; do verify_summary "$dir" "${command[@]}" "$dir"; done
done
for dir in "$root"/{v-*,paired94/*}; do
    flags=()
    if [[ $dir == *-light ]]; then flags=(--light); fi
    verify_summary "$dir" "$src/visibility.py" "$dir/samples.log.gz" "${flags[@]}"
done
verify_summary "$root/grid" "$src/isolated/compare.py" "$root/grid/samples.log.gz"
for data in "$root" "$root/confirm"; do
    for group in plans scan density native-scan; do
        python3 -B "$src/strategy.py" "$group" audit "$data/$group-audit/samples.log.gz"
        for phase in detail light; do
            dir="$data/$group-$phase"
            verify_summary "$dir" "$src/strategy.py" "$group" "$phase" "$dir/samples.log.gz"
        done
    done
    python3 -B "$src/runs.py" audit "$data/audit/samples.log.gz"
    for mode in runs runs-light; do
        verify_summary "$data/$mode" "$src/runs.py" "$mode" "$data/$mode/samples.log.gz"
    done
    verify_summary "$data/compete" "$src/compete.py" "$data/compete/samples.log.gz"
    python3 -B "$external/indirect.py" audit "$data/indirect-audit/audit.log.gz"
    for mode in time light; do
        dir="$data/indirect-$mode"
        verify_summary "$dir" "$external/indirect.py" "$mode" "$dir/samples.log.gz"
    done
    for group in tables updates; do
        python3 -B "$src/run.py" "$data/$group/samples.log.gz" "$scratch/summary.csv"
        cmp "$data/$group/summary.csv" "$scratch/summary.csv"
    done
    python3 -B "$src/audit_updates.py" "$data/updates/samples.log.gz"
done
