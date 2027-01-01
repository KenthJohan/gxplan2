#!/usr/bin/env bash
# GNU ld on x86-64. Change descriptor validation and entry addresses
# independently, using identical prevalidated inputs in every executable.
set -euo pipefail
out=$(realpath "$1")
mkdir "$out"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
bench=benchmarks/vrx/cpu
lib=vendor/vrx
mkdir "$tmp/previous"
git archive 1496235 "$lib" | tar -xf - -C "$tmp/previous"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3)"
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -DVRX_BENCH_CONTENTION -DVRX_BENCH_NO_COMPILER_TIMERS
       -I"$lib/include" -I"$lib/tests/support")
probe=$PWD/$bench/vrx_upload_workers.c
for offset in 0 16 32 48; do
    cat > "$tmp/$offset.ld" <<EOF
SECTIONS {
  .single ALIGN(4096) + $offset : SUBALIGN(16) { *(.text.vrx_gring_alloc) }
  .block ALIGN(4096) + $offset : SUBALIGN(16) { *(.text.vrx_gring_alloc_block) . = ALIGN(4096); }
} INSERT BEFORE .text;
EOF
done
echo 'build,offset,single,block' > "$out/positions.csv"
for version in previous current; do
    (
        render=$lib/src/rendering
        constraints=constraints
        if [[ $version == previous ]]; then
            cd "$tmp/previous"
            render=$lib/src
            constraints=graph
        fi
        flags+=(-I"$render" -I"$render/resources")
        allocator="$render/resources/frame_allocator.c"
        units=()
        for source in "$render"/{*.c,recording/*.c,resources/*.c,"$constraints"/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c}; do
            if [[ $source != "$allocator" ]]; then units+=("$source"); fi
        done
        cc "${flags[@]}" -r "$probe" "$lib/tests/support/test_gpu.c" "${units[@]}" -o "$tmp/$version.o"
        builds=("$version")
        if [[ $version == current ]]; then
            # Only the ordinary descriptor predicates. Keep mapping, state,
            # owner, capacity, address and independent coverage checks.
            sed '/!count || !array->count || !layout.stride ||$/,+1c\
    if (!ring || !ring->mapped_base || !slice || !count)' "$allocator" > "$tmp/known.c"
            ! cmp -s "$allocator" "$tmp/known.c" || exit 1
            builds+=(known)
        fi
        for arm in "${builds[@]}"; do
            if [[ $arm == known ]]; then allocator="$tmp/known.c"; fi
            cc "${flags[@]}" -ffunction-sections -c "$allocator" -o "$tmp/allocator.o"
            for offset in 0 16 32 48; do
                exe="$tmp/$arm-$offset"
                cc -pthread -Wl,-T,"$tmp/$offset.ld" "$tmp/$version.o" "$tmp/allocator.o" "${libs[@]}" -o "$exe"
                single=$(nm "$exe" | awk '$3=="vrx_gring_alloc" {print "0x"$1}')
                block=$(nm "$exe" | awk '$3=="vrx_gring_alloc_block" {print "0x"$1}')
                echo "$arm,$offset,$single,$block" >> "$out/positions.csv"
                ((single >= 4096 && block > single && single % 4096 == offset && block % 4096 == offset))
            done
        done
    )
done
for run in 1 2; do
    offsets=(0 16 32 48)
    builds=(previous current known)
    layouts=(shared mirrored)
    if [[ $run == 2 ]]; then
        offsets=(48 32 16 0)
        builds=(known current previous)
        layouts=(mirrored shared)
    fi
    for offset in "${offsets[@]}"; do
        for arm in "${builds[@]}"; do
            for layout in "${layouts[@]}"; do
                args=()
                if [[ $layout == shared ]]; then args=(shared); fi
                file="$arm-$offset-$layout-$run.csv"
                echo "$file"
                taskset -c "${CPUS:-0-7}" "$tmp/$arm-$offset" "${args[@]}" > "$tmp/$file"
                gzip -nc "$tmp/$file" > "$out/$file.gz"
                gzip -dc "$out/$file.gz" | cmp - "$tmp/$file"
            done
        done
    done
done
