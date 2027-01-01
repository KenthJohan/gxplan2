#!/usr/bin/env bash
# Run after test.sh, using its patched tree and the same two SDL stub suites.
set -euo pipefail
out=$(realpath "${1:?test.sh output directory}")
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
for tree in vendor/vrx "$out/vrx"; do
    (
        cd "$tree"
        sources=(src/rendering/*.c src/rendering/{recording,resources,constraints,compiler,backend,backend/sdlgpu}/*.c tests/support/{test_gpu,schedule}.c)
        for suite in planning integration; do
            cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Iinclude -Itests/support \
                "tests/$suite.c" "${sources[@]}" -Wl,--wrap=vrx_lower_graph_schedule "${sdl[@]}" -o "$out/$suite"
            "$out/$suite"
            echo "$tree $suite passed"
        done
    )
done
