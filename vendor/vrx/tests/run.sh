#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Iinclude -Itests/support)
sources=(src/*.c src/{recording,resources,compiler,backend/sdlgpu}/*.c)
for suite in stream compiler planning backend_dispatch renderer resources uploads coalesce replay; do
    cc "${flags[@]}" "tests/$suite.c" tests/support/test_gpu.c "${sources[@]}" "${sdl[@]}" -o "$build/$suite"
    "$build/$suite"
    echo "$suite passed"
done
