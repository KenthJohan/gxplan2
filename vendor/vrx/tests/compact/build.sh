#!/usr/bin/env bash
# Build the isolated front end once. Only the run API is visible to the
# host. Reuse the ordinary recorder, batcher, T2 writer and backend.
set -euo pipefail
out=$(realpath "${1:?new directory}")
shift
here=$(cd "$(dirname "$0")" && pwd)
cd "$here/../.."
mkdir "$out"
cp -R src "$out/"
patch -s --batch --fuzz=0 -p1 -d "$out/src" <"$here/compiler.patch"
cc_flags=(-std=gnu11 -Wall -Wextra -Werror -pthread -ffunction-sections -fdata-sections
          -Iinclude -I../work/include -I"$out/src" -I"$here" -include runs.h
          -Dvrx_expand_recording=run_expand "$@")
objects=()
for file in compiler/{compile,graph,instances,instantiate,schedule,sort,validate}.c recording/logical.c; do
    obj="$out/$(basename "$file").o"
    cc "${cc_flags[@]}" -c "$out/src/$file" -o "$obj"
    objects+=("$obj")
done
cc "${cc_flags[@]}" -c "$here/runs.c" -o "$out/runs.o"
ld -r --gc-sections -u run_compile -u run_record -u run_expand \
    "${objects[@]}" "$out/runs.o" -o "$out/frontend.o"
objcopy -G run_compile -G run_record -G run_expand "$out/frontend.o" "$out/compact.o"
