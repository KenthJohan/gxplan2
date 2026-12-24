#!/usr/bin/env bash
# Check the working library against the frozen control without patching it.
set -euo pipefail
out=$(realpath "$1")
mkdir "$out"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
base=$PWD/docs/data/vrx-7h1/graph
bench=$PWD/benchmarks/vrx/gpu/graph
previous=$PWD/docs/data/vrx-7h4/graph
lib=vendor/vrx
tests=$lib/tests
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$bench" -I"$tmp" -I"$lib/include" -I"$lib/src" -I"$tests/support")
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
glslc -mfmt=c "$bench/scene.vert" -o "$tmp/indexed_spv.h"
glslc -mfmt=c -DARRAY "$bench/scene.vert" -o "$tmp/array_spv.h"
glslc -mfmt=c -DPLAIN "$tests/ids.frag" -o "$tmp/fragment_spv.h"
glslc -mfmt=c "$bench/cull.comp" -o "$tmp/buffer_spv.h"
cc "${flags[@]}" -r "$lib"/src/{*.c,recording/*.c,resources/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c} -o "$tmp/library.o"
cc "${flags[@]}" -r "$lib"/src/graph/*.c -o "$tmp/analysis.o"
cc "${flags[@]}" "$bench/run.c" "$tmp/library.o" "$tmp/analysis.o" -Wl,--wrap=vrx_execution_build "${libs[@]}" \
    -Wl,--wrap={vkCmdCopyBuffer,SDL_UploadToGPUBuffer} -o "$tmp/audit"
for suite in integration copies compute; do
    cc "${flags[@]}" "$tests/$suite.c" "$bench/compile_trace.c" -Wl,--wrap=vrx_frame_compile \
        "$tests/support/test_gpu.c" "$tmp/library.o" "$tmp/analysis.o" "${libs[@]}" -o "$tmp/$suite"
    "$tmp/$suite" > "$tmp/$suite.trace"
done
# Prove the unit conversion is the only shader change.
sed 's/record.x \/ 64u/record.x/' "$bench/scene.vert" > "$tmp/matrix.vert"
cd "$tmp"
python3 -B "$bench/traces.py" "$out"
sha256sum *_spv.h > "$out/shaders.sha256"
cmp "$previous/shaders.sha256" "$out/shaders.sha256"
mv indexed_spv.h bytes.h
glslc -mfmt=c matrix.vert -o indexed_spv.h
sha256sum --quiet -c "$base/shaders.sha256"
# Omit historical workspace instrumentation columns. Keep actual compiler peak.
head -1 "$base/audit.csv" | cut -d, -f2-19 > "$out/audit.csv"
for api in sdl vulkan; do
    for mode in 0 1; do
        mkdir "$api-$mode"
        (cd "$api-$mode" && VK_LAYER_VALIDATE_SYNC=1 ../audit "$api" "$mode") > rows 2> validation.log
        cat validation.log >&2
        if grep -Eq 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' validation.log; then exit 1; fi
        tail -n +2 rows | cut -d, -f1-16 | sed "s/^/$api,$mode,/" >> "$out/audit.csv"
    done
    sed -n "s/  sdl-/  $api-/p" "$base/outputs.sha256" | sha256sum --quiet -c -
done
for file in sdl-{0,1}/*.{records,t2,csv}; do
    cmp "$file" "vulkan-${file#sdl-}"
done
# Keep a single copy of each identical stream, in audit row order. The
# t2_B and records_B columns delimit scenes in the uncompressed files.
for mode in 0 1; do
    echo scene,work,draw,table_record,payload_byte,matrix,sequence,local_id > references.csv
    : > commands.t2
    : > tables.records
    while IFS=, read -r api m scene rest; do
        if [[ $api == sdl && $m == "$mode" ]]; then
            cat "sdl-$mode/$scene.t2" >> commands.t2
            cat "sdl-$mode/$scene.records" >> tables.records
            cat "sdl-$mode/$scene.csv" >> references.csv
        fi
    done < "$out/audit.csv"
    for file in commands.t2 tables.records references.csv; do
        gzip -nc "$file" > "$out/$mode-$file.gz"
        gzip -dc "$out/$mode-$file.gz" | cmp - "$file"
        gzip -dc "$previous/$mode-$file.gz" | cmp - "$file"
    done
done
grep '^live,' "$base/audit.csv" | cut -d, -f2-16,19 | sort > expected
tail -n +2 "$out/audit.csv" | cut -d, -f1-15,18 | sort > actual
diff -u expected actual
sha256sum integration.trace copies.trace compute.trace {sdl,vulkan}-{0,1}/* > "$out/outputs.sha256"
