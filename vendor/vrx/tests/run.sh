#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Iinclude -Itests/support)
sources=(src/*.c src/{recording,resources,compiler,backend}/*.c)
cc "${flags[@]}" tests/portable.c "${sources[@]}" -o "$build/portable"
"$build/portable"
echo "portable backend passed"
if [[ ${1:-} == --portable ]]; then exit 0; fi
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
sources+=(src/backend/sdlgpu/*.c)
for suite in stream compiler planning backend_dispatch renderer resources uploads coalesce replay; do
    cc "${flags[@]}" "tests/$suite.c" tests/support/test_gpu.c "${sources[@]}" "${sdl[@]}" -o "$build/$suite"
    "$build/$suite"
    echo "$suite passed"
done
if [[ ${1:-} == --gpu ]]; then
    glslc -mfmt=c tests/ids.vert -o "$build/indexed_spv.h"
    glslc -mfmt=c -DARRAY tests/ids.vert -o "$build/array_spv.h"
    glslc -mfmt=c tests/ids.frag -o "$build/fragment_spv.h"
    cc "${flags[@]}" -I"$build" tests/ids.c "${sources[@]}" "${sdl[@]}" -o "$build/ids"
    "$build/ids"
    echo "shader IDs passed"
fi
