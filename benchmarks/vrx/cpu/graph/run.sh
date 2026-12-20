#!/usr/bin/env bash
# Called by benchmarks/run.sh. Never patch the checkout or a shared build.
set -euo pipefail
out=$1
build=$2
bench=benchmarks/vrx/cpu/graph
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$bench")
arms=(7b 7e pair arrays arena csr bits split exact)
modes=(wall stages audit)

archive() {
    local src="$build/$1"
    mkdir "$src"
    git archive "$2" vendor/vrx/{include,src} | tar -xf - -C "$src" --strip-components=2
    cc "${flags[@]}" -I"$src/include" -r "$src"/src/{*.c,recording/encoder.c,{compiler,resources,backend}/*.c} -o "$src/shared.o"
    cp -R "$src" "$src-probes"
    # The private name type acquired the vrx_ prefix after 7B.
    if [[ $1 == 7b ]]; then
        git archive "$2" vendor/vrx/tests/{graph.c,support/variable_work.h} | tar -xf - -C "$src" --strip-components=2
        sed 's/vrx_name_t /name_t  /' "$bench/probes.patch" | patch -s -d "$src-probes" -p1
    else
        patch -s -F0 -d "$src-probes" -p1 < "$bench/probes.patch"
    fi
}

archive 7b d80e69224882ea138e84b261dd5f3edfc318bacf
archive 7e 3f5605bb4d739bf59b25dc0f45a927724e72f16b
candidate() {
    cp -R "$build/$2" "$build/$1"
    patch -s -F0 -d "$build/$1" -p1 < "$bench/$1.patch"
}
candidate pair 7e-probes
candidate rows pair
candidate split pair
candidate exact 7e-probes

compile() {
    local arm=$1 mode=$2 src="$build/$1"
    local opts=()
    case $arm in
        7b|7e) if [[ $mode == stages || $mode == audit ]]; then src+=-probes; fi ;;
        arrays|arena) src="$build/pair"; opts+=("-D${arm^^}") ;;
        csr) src="$build/rows" ;;
        bits) src="$build/rows"; opts+=(-DBITS) ;;
        split) opts+=(-DSPLIT) ;;
    esac
    case $mode in
        stages) opts+=(-DPROFILE) ;;
        audit) opts+=(-DAUDIT) ;;
        faults) opts+=(-DFAULTS) ;;
    esac
    local sources=("$bench/workspace.c" "$src"/src/{recording/logical.c,graph/*.c} "$src/shared.o")
    opts+=(-I"$src/include" -I"$src/src")
    cc "${flags[@]}" "${opts[@]}" "$bench/run.c" "${sources[@]}" -o "$build/$arm-$mode"
    if [[ $mode == wall ]]; then
        # The current graph suite also needs partial updates, introduced after 7B.
        local tests=vendor/vrx/tests
        if [[ $arm == 7b ]]; then tests="$src/tests"; fi
        cc "${flags[@]}" "${opts[@]}" -I"$tests/support" "$tests/graph.c" "${sources[@]}" -o "$build/graph"
        "$build/graph"
        echo "$arm graph suite passed" >&2
    fi
}

for arm in "${arms[@]}"; do
    for mode in "${modes[@]}"; do compile "$arm" "$mode"; done
done

# Buffer complete files before compression. Compare decompressed bytes and
# keep the smaller allocation table readable.
measure() {
    local mode=$1 arm order i j
    shift
    local arms=("$@") file="$out/$mode.csv"
    for order in forward reverse; do
        for i in "${!arms[@]}"; do
            j=$i
            if [[ $order == reverse ]]; then j=$((${#arms[@]}-1-i)); fi
            arm=${arms[j]}
            echo "$mode $order $arm" >&2
            if [[ $mode == fixed ]]; then
                MALLOC_MMAP_THRESHOLD_=33554432 MALLOC_TRIM_THRESHOLD_=67108864 \
                    "$build/$arm-faults" > "$build/raw"
            else
                "$build/$arm-$mode" > "$build/raw"
            fi
            if [[ ! -e $file ]]; then
                sed -n '1s/^/arm,order,/p' "$build/raw" > "$file"
            fi
            sed "1d;s/^/$arm,$order,/" "$build/raw" >> "$file"
        done
    done
    if (( $(stat -c %s "$file") >= 102400 )); then
        gzip -nc "$file" > "$file.gz"
        gzip -dc "$file.gz" | cmp - "$file"
        mv "$file" "$build"
    fi
}

for mode in "${modes[@]}"; do measure "$mode" "${arms[@]}"; done
# Investigate the access-sizing regression at default and fixed glibc thresholds.
for arm in 7e exact; do compile "$arm" faults; done
for mode in faults fixed; do measure "$mode" 7e exact; done
python3 -B "$bench/check.py" "$out" > "$out/percentiles.csv"
