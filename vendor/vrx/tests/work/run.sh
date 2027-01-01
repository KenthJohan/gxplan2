#!/bin/sh
set -eu
tests=$(cd "$(dirname "$0")" && pwd)
vrx=$tests/../..
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
cc11() {
    "${CC:-cc}" -std=c11 -pedantic-errors -Wall -Wextra -Werror "$@"
}
# The oracle and partition checks build independently of the compiler.
cc11 "$tests/reference.c" "$tests/cases.c" -o "$build/reference"
"$build/reference"
cc11 "$tests/driver.c" -o "$build/driver"
"$build/driver"
if [ "$#" -eq 0 ]; then
    set -- "$vrx"/src/work/compiler/*.c
fi
cc11 -I"$vrx/include" "$tests/reference.c" "$tests/compiler.c" "$tests/replay.c" "$tests/large.c" \
    "$tests/policies.c" "$tests/grouping.c" "$tests/blocks.c" "$@" -o "$build/compiler"
"$build/compiler"
cc11 "$tests/blocks.c" "$tests/partitions.c" -o "$build/partitions"
"$build/partitions"
