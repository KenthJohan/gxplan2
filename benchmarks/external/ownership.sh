#!/usr/bin/env bash
# Same inputs, checks and clocks as the 6I controls. No bgfx checkout required.
set -euo pipefail
out=$1
mkdir "$out"
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
flecs=${FLECS_DIR:-../flecs}/distr
src=benchmarks/external
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror)
cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL -fPIC -shared \
    benchmarks/support/gpu/vrx_gpu_time.c -o "$build/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$build"
cc -std=gnu11 -O3 -pthread -DFLECS_NDEBUG -c "$flecs/flecs.c" -o "$build/flecs.o"
if [[ ${2:-} == --paired ]]; then flags+=(-DVRX_PAIRED_END); fi
cc "${flags[@]}" -DNDEBUG -DFLECS_NDEBUG -DVRX_OWNERSHIP -pthread -Ivendor/vrx/include -I"$flecs" \
    "$src"/{main,sdl}.c benchmarks/flecs/src/{Vrx,pool}.c vendor/vrx/src/rendering/*.c \
    vendor/vrx/src/rendering/{recording,resources,constraints,compiler,backend,backend/sdlgpu}/*.c "$build/flecs.o" \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=posix_memalign \
    -L"$build" -Wl,-rpath,'$ORIGIN' -l:timing.so "${sdl[@]}" -lm -o "$build/compare"
export VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing
orders=("0 3 4" "4 3 0" "0 3 4" "4 3 0")
scenes=({0..4})
if [[ ${2:-} == --rotate ]]; then
    orders=("0 3 4" "4 3 0" "3 4 0" "0 4 3" "3 0 4" "4 0 3")
    scenes=(1 2)
fi
if [[ ${2:-} == --paired ]]; then
    scenes=(2)
    orders=("3" "4" "4" "3")
fi
for mode in 0 1; do
    if [[ ${2:-} == --paired && $mode == 0 ]]; then
        echo "case=0-1-2-0" >> "$build/samples.log"
        "$build/compare" 0 2 0 "$build/ref-2" 1 >> "$build/samples.log"
        continue
    fi
    run=0
    for order in "${orders[@]}"; do
        run=$((run + 1))
        read -ra renderers <<< "$order"
        for scene in "${scenes[@]}"; do
            for renderer in "${renderers[@]}"; do
                reference=0
                if [[ $mode == 0 && $run == 1 && $renderer == 0 ]]; then reference=1; fi
                name=$mode-$run-$scene-$renderer
                echo "$name"
                echo "case=$name" >> "$build/samples.log"
                "$build/compare" "$renderer" "$scene" "$mode" "$build/ref-$scene" "$reference" >> "$build/samples.log"
            done
        done
    done
done
gzip -nc "$build/samples.log" > "$out/samples.log.gz"
gzip -dc "$out/samples.log.gz" | cmp - "$build/samples.log"
if [[ ${2:-} == --paired ]]; then
    python3 -B "$src/paired.py" "$out" > "$out/summary.csv"
else
    python3 -B "$src/samples.py" "$out" --ownership "${@:2}" > "$out/summary.csv"
fi
