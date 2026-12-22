#!/usr/bin/env bash
# Each process owns one device and one renderer for the scene sequence.
set -euo pipefail
out=$(realpath "$1")
build=$(realpath "$2")
bench=benchmarks/vrx/gpu/graph
arms=(7e live pair pairlive reuse exact split)
backends=(sdl vulkan)

append_samples() {
    local file="$out/$1.csv"
    if [[ ! -e $file ]]; then
        sed -n "1s/^/$2,/p" "$build/raw" > "$file"
    fi
    sed "1d;s/^/$3,/" "$build/raw" >> "$file"
}

archive_table() {
    local file="$out/$1.csv"
    if (( $(stat -c %s "$file") >= 102400 )); then
        gzip -nc "$file" > "$file.gz"
        gzip -dc "$file.gz" | cmp - "$file"
        mv "$file" "$build"
    fi
}

audit() {
    local arm api mode dir
    for arm in "${arms[@]}"; do
        for api in "${backends[@]}"; do
            for mode in 0 1; do
                dir="$build/$arm/$api-$mode"
                mkdir "$dir"
                echo "audit $arm $api $mode" >&2
                (cd "$dir" && VK_LAYER_VALIDATE_SYNC=1 ../audit "$api" "$mode") > "$build/raw" 2>"$build/errors" || {
                    cat "$build/errors" >&2
                    exit 1
                }
                if grep -E 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' "$build/errors" "$build/raw"; then exit 1; fi
                # One exact byte stream per mode across backends and builds.
                for file in "$dir"/*.bin; do
                    name=$(basename "$file" .bin)
                    cmp "$file" "$build/7e/sdl-$mode/$name.bin"
                    cmp "$dir/$name" "$build/7e/sdl-0/$name"
                done
                cmp "$dir/resident" "$dir/explicit"
                for scene in half quarter shared; do
                    cmp "$dir/views" "$dir/$scene"
                done
                append_samples audit arm,backend,mode "$arm,$api,$mode"
            done
        done
    done
    (cd "$build/7e" && sha256sum {integration,copies,compute}.trace sdl-{0,1}/*) > "$out/outputs.sha256"
    archive_table audit
}

measure() {
    local repeat pos arm api idx
    for repeat in 1 2 3 4; do
        for pos in "${!arms[@]}"; do
            idx=$pos
            if ((repeat % 2 == 0)); then idx=$((${#arms[@]}-1-pos)); fi
            arm=${arms[idx]}
            for api in "${backends[@]}"; do
                echo "time $repeat $arm $api" >&2
                "$build/$arm/time" "$api" 0 > "$build/raw"
                append_samples frames run,arm,backend "$repeat,$arm,$api"
            done
        done
        backends=("${backends[1]}" "${backends[0]}")
    done
    archive_table frames
}

controls() {
    local arm i=0
    for arm in 7e live pair pairlive split exact exact split pairlive pair live 7e; do
        echo "cpu $arm" >&2
        "$build/$arm/cpu" > "$build/raw"
        append_samples cpu run,arm "$((i/6+1)),$arm"
        i=$((i+1))
    done
    archive_table cpu
}

case ${3:-all} in
    control)
        mkdir "$out" "$build"
        arms=(7e live)
        bash "$bench/build.sh" "$build" "${arms[@]}"
        audit
        grep -E '^(arm|7e|live),' docs/data/vrx-7f2/frames/audit.csv | cmp - "$out/audit.csv"
        cmp docs/data/vrx-7f2/frames/outputs.sha256 "$out/outputs.sha256"
        (cd "$build" && sha256sum *_spv.h) > "$out/shaders.sha256"
        ;;
    all)
        bash "$bench/build.sh" "$build" "${arms[@]}"
        audit
        measure
        controls
        python3 -B "$bench/check.py" "$out" > "$out/summary.csv"
        archive_table summary
        ;;
    audit) audit ;;
    measure) measure ;;
    controls) controls ;;
    *) exit 2 ;;
esac
