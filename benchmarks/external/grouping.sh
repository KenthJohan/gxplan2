#!/usr/bin/env bash
# Build the test variant against exactly the control's dependencies and layers.
set -euo pipefail
out=$(realpath "${1:?new directory}")
base=$(realpath "${2:?unchanged --vulkan --controls build}")
options=()
extra=()
case ${3:-} in
    --isolated) options+=(-DVRX_BENCH_ISOLATED -Ivendor/vrx/tests/compact)
        extra+=(benchmarks/external/compact.c "$out/run/compact.o") ;;
    --singletons) options+=(-DVRX_BENCH_SINGLETONS) ;;
    "") ;;
    *) echo "Expected --singletons or --isolated" >&2; exit 2 ;;
esac
mkdir "$out"
mkdir -p "$out/tree/vendor" "$out/tree/benchmarks"
if [[ ${3:-} == --isolated ]]; then
    bash vendor/vrx/tests/compact/build.sh "$out/run" -O3 -DNDEBUG
    mkdir "$out/tree/vendor/vrx"
    cp -R vendor/vrx/src "$out/tree/vendor/vrx/"
else
    bash vendor/vrx/tests/grouping/variant.sh "$out/tree/vendor/vrx"
fi
cp -R vendor/vrx/{include,tests} "$out/tree/vendor/vrx/"
cp -R benchmarks/external "$out/tree/benchmarks/"
for path in vendor/work benchmarks/{flecs,support} support; do
    ln -s "$PWD/$path" "$out/tree/$path"
done
cp -R "$base"/{light,audit,timing.so,vrx_timing.json} "$out/"
src=benchmarks/external
glslangValidator -V "$src/grouping.vert" -o "$out/grouping.spv"
spirv-val "$out/grouping.spv"
glslangValidator -V "$src/grouping.vert" --vn grouping_vert -o "$out/grouping_vert.h"
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
cd "$out/tree"
cc -std=gnu11 -O3 -Wall -Wextra -Werror -DNDEBUG -DFLECS_NDEBUG -pthread \
    -DVRX_DIRECT_VULKAN -DVRX_BENCH_GROUPING "${options[@]}" -Ivendor/vrx/include -Ivendor/work/include -Ivendor/vrx/src \
    -I"$FLECS_DIR/distr" -I"$out" -I"$base" -I"$BGFX_DIR/include" -I"$BGFX_DIR/../bx/include" \
    "$src"/{main,sdl,bgfx,vulkan,probes,grouping}.c benchmarks/flecs/src/{Vrx,pool}.c \
    vendor/vrx/src/*.c vendor/vrx/src/{recording,resources,graph,compiler,backend,backend/sdlgpu,backend/vulkan}/*.c \
    "${extra[@]}" "$base/flecs.o" "$BGFX_DIR"/.build/linux64_gcc/bin/lib{bgfx,bimg,bx}Release.a \
    -L"$out" -Wl,-rpath,'$ORIGIN' -l:timing.so "${libs[@]}" -lstdc++ -lX11 -ldl -lm \
    -Wl,--wrap={vrx_validate_commands,vkx_replay,vrx_t2_sdlgpu_replay,SDL_WaitForGPUFences,vkWaitForFences} -o "$out/compare"
