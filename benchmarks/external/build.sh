#!/usr/bin/env bash
set -euo pipefail
out=$1
mkdir -p "$out"
bgfx=${BGFX_DIR:?Set BGFX_DIR to the pinned bgfx checkout}
flecs=${FLECS_DIR:-../flecs}/distr
src=benchmarks/external
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
flags=(-std=gnu11 -O3 -Wall -Wextra -Werror)
cc "${flags[@]}" -DVRX_BENCH_SCALING -DVRX_BENCH_EXTERNAL -fPIC -shared \
    benchmarks/support/gpu/vrx_gpu_time.c -o "$out/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$out"
for stage in vertex fragment; do
    "$bgfx/tools/bin/linux/shaderc" -f "$src/$stage.sc" --type "$stage" \
        --varyingdef "$src/varying.def.sc" --platform linux -p spirv -i "$bgfx/src" \
        -o "$out/bgfx_$stage.h" --bin2c "$stage"
done
cc -std=gnu11 -O3 -pthread -DFLECS_NDEBUG -c "$flecs/flecs.c" -o "$out/flecs.o"
cc "${flags[@]}" -DNDEBUG -DFLECS_NDEBUG -pthread -Ivendor/vrx/include -I"$flecs" -I"$out" \
    -I"$bgfx/include" -I"$bgfx/../bx/include" "$src"/*.c benchmarks/flecs/src/{Vrx,pool}.c \
    vendor/vrx/src/*.c vendor/vrx/src/{recording,resources,compiler,backend/sdlgpu}/*.c \
    "$out/flecs.o" "$bgfx"/.build/linux64_gcc/bin/lib{bgfx,bimg,bx}Release.a \
    -L"$out" -Wl,-rpath,'$ORIGIN' -l:timing.so "${sdl[@]}" -lstdc++ -lX11 -ldl -lm -o "$out/compare"
