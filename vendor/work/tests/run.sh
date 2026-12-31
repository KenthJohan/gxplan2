#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
# Compile the independent oracle alone first. Supply a package archive
# as the sole argument to check an already-built library instead of src/.
cc11() {
    "${CC:-cc}" -std=c11 -pedantic-errors -Wall -Wextra -Werror "$@"
}
cc11 tests/reference.c tests/cases.c -o "$build/reference"
"$build/reference"
if [ "$#" -eq 0 ]; then
    set -- src/*.c
fi
cc11 -Iinclude tests/reference.c tests/compiler.c tests/replay.c tests/large.c "$@" -o "$build/compiler"
"$build/compiler"
cc11 tests/blocks.c tests/partitions.c -o "$build/partitions"
"$build/partitions"
