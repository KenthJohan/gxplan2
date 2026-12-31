#!/usr/bin/env bash
# Build the isolated validator, gather and allocator placement controls
# against an exported revision. The benchmark never edits that tree.
set -euo pipefail
out=$(realpath -m "$1")
probe=$PWD/benchmarks/vrx/gpu/driven/host.c
cd "$2"
mkdir -p "$out"
lib=vendor/vrx/src
sources=("$lib"/*.c "$lib"/{recording,resources,graph,compiler,backend,backend/sdlgpu}/*.c vendor/vrx/tests/support/test_gpu.c)
flags=(-std=gnu11 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -Ivendor/work/include -Ivendor/vrx/tests/support -I"$lib")
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
for opt in 2 3; do
    if [[ $opt == 2 ]]; then
        main=benchmarks/vrx/cpu/vrx_baseline.c
        target=vrx_gring_alloc
        file=$lib/resources/frame_allocator.c
    else
        main=$probe
        target=vrx_validate_commands
        file=$lib/backend/validate.c
    fi
    objects=()
    for unit in "${sources[@]}" "$main" "$(dirname "$probe")/alignment.c"; do
        obj=$out/$opt-${unit//\//-}.o
        if [[ $unit == "$file" ]]; then
            cc "${flags[@]}" -O"$opt" -S "$unit" "${sdl[@]}" -o "$out/$opt.s"
            objects+=("$out/$opt.o")
        else
            cc "${flags[@]}" -O"$opt" -c "$unit" "${sdl[@]}" -o "$obj"
            objects+=("$obj")
        fi
    done
    for offset in 0 16 32 48; do
        # Put padding before the symbol, preserving all compiler decisions.
        sed "/^$target:/i .p2align 8\n.space $((256+offset)),0x90" "$out/$opt.s" > "$out/placed.s"
        cc -c "$out/placed.s" -o "$out/$opt.o"
        binary=$out/$opt-$offset
        cc -pthread -Wl,--wrap=aligned_alloc "${objects[@]}" "${sdl[@]}" -o "$binary"
        address=$(nm "$binary" | awk -v sym="$target" '$3==sym {print $1}')
        (( 16#$address % 256 == offset ))
        nm -S "$binary" | grep -E ' (vrx_validate_commands|vrx_gring_alloc|vrx_schedule_gather)$'
    done
done
if [[ ${3:-} == --operand ]]; then
    python3 -B "$(dirname "$probe")/operand.py" "$out"
    for offset in 0 16 32 48; do
        for variant in stack register; do
            sed "/^$target:/i .p2align 8\n.space $((256+offset)),0x90" "$out/$variant.s" > "$out/placed.s"
            cc -c "$out/placed.s" -o "$out/3.o"
            binary=$out/$variant-$offset
            cc -pthread -Wl,--wrap=aligned_alloc "${objects[@]}" "${sdl[@]}" -o "$binary"
            nm -S "$binary" | grep ' vrx_validate_commands$'
            objcopy --only-section=.text -O binary "$binary" "$binary.text"
        done
        python3 - "$out/stack-$offset.text" "$out/register-$offset.text" <<'PY'
from pathlib import Path
import sys
a, b = [Path(p).read_bytes() for p in sys.argv[1:]]
assert a.count(bytes.fromhex("3a04240f85")) == 1
assert a.replace(bytes.fromhex("3a04240f85"), bytes.fromhex("4438c80f85")) == b
PY
    done
fi
