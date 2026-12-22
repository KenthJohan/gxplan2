#!/usr/bin/env bash
# Run in both build orders. Keep the inline reservation specialization in both.
set -euo pipefail
out=$(realpath "$1")
mkdir "$out"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
revision=63720119999eacc82e2b2ce41cddbd34192f21b6
bench=benchmarks/vrx/cpu
git archive "$revision" vendor/vrx/{src,tests,include} "$bench" | tar -xf - -C "$tmp"
mkdir "$tmp/7h2"
git archive 561ae26 vendor/vrx/{src,tests,include} "$bench" | tar -xf - -C "$tmp/7h2"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3)"
build() {
    local name=$1 tree=$2 lib=$2/vendor/vrx
    shift 2
    local sources=("$lib"/src/{*.c,recording/*.c,resources/*.c,graph/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c} "$lib/tests/support/test_gpu.c")
    local flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$lib/include" -I"$lib/src" -I"$lib/tests/support")
    cc "${flags[@]}" -r "${sources[@]}" -o "$tmp/$name.o"
    cc "${flags[@]}" "$@" "$tmp/7h2/$bench/vrx_allocation.c" "$tmp/$name.o" "${libs[@]}" -o "$tmp/$name-owners"
    # Same scenes, verification and timers. Use the existing persistent pool.
    sed '/puts("scene,workers/a\
        for (size_t i = 0; i < SDL_arraysize(scenes); ++i) {\
            if (small_writes(scenes[i].kind) || scenes[i].kind == ALPHA) {\
                run(scenes + i, VRX_COMPILE_REFERENCE, EXTENDED_RUN);\
                run(scenes + i, VRX_COMPILE_OPTIMIZED, EXTENDED_RUN);\
            }\
        }\
        return 0;' "$tree/$bench/vrx_baseline.c" > "$tmp/$name.c"
    cc "${flags[@]}" "$tmp/$name.c" "$tmp/$name.o" "${libs[@]}" -o "$tmp/$name-scenes"
    cc "${flags[@]}" -DVRX_BENCH_CONTENTION -DVRX_BENCH_NO_COMPILER_TIMERS \
        "$tree/$bench/vrx_upload_workers.c" "${sources[@]}" "${libs[@]}" -o "$tmp/$name-workers"
}
build 7g "$tmp" -DBITMAP
build 7h2 "$tmp/7h2"
for test in owners scenes workers; do
    for run in 7g-1 7h2-1 7h2-2 7g-2; do
        file="$test-$run.csv"
        taskset -c "${CPUS:-0-7}" "$tmp/${run%-*}-$test" > "$tmp/$file"
        if (( $(stat -c %s "$tmp/$file") >= 102400 )); then
            gzip -nc "$tmp/$file" > "$out/$file.gz"
            gzip -dc "$out/$file.gz" | cmp - "$tmp/$file"
        else
            cp "$tmp/$file" "$out/"
        fi
    done
done
