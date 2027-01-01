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
frozen=$PWD/docs/data/vrx-7f2/frames
lib=${2:-vendor/vrx}
tests=$lib/tests
render=$lib/src/rendering
analysis=$render/constraints
fixture=$bench/run.c
trace_probe=$bench/compile_trace.c
schedule=vrx_build_compact_schedule
control=038d028
git show 56a0bcb:vendor/vrx/tests/integration.c > "$tmp/integration.c"
if [[ $# == 2 && ! -d $render ]]; then
    # Keep exported Milestone 23 controls with their matching fixture.
    render=$lib/src
    analysis=$render/graph
    schedule=vrx_execution_build
    control=7d3d8c2
else
    # The pre-indirect fixture predates the rendering directory.
    sed -i -e 's@^#include "../src/@#include "../src/rendering/@' -e 's@recording/graph.h@recording/declarations.h@' "$tmp/integration.c"
fi
if grep -q vrx_frame_compile_parallel "$lib/include/vrx/vrx_frame.h"; then
    # Keep the exported control's three-argument trace hook and recorder.
    git archive "$control" benchmarks/vrx/gpu/graph/{run.c,audit.h,compile_trace.c} | tar -xf - -C "$tmp"
    fixture=$tmp/benchmarks/vrx/gpu/graph/run.c
    trace_probe=$tmp/benchmarks/vrx/gpu/graph/compile_trace.c
else
    # Only update the API calls in the working library's 56a0bcb fixture.
    sed -Ei 's/vrx_frame_compile\(([^)]+)\)/vrx_frame_compile(\1, NULL)/g; s/vrx_t2cmd_list_free/vrx_t2cmd_list_fini/g' "$tmp/integration.c"
fi
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$bench" -I"$tmp" -I"$lib/include" -I"$render" -I"$tests/support")
read -ra libs <<<"$(pkg-config --cflags --libs sdl3 vulkan)"
glslc -mfmt=c "$bench/scene.vert" -o "$tmp/indexed_spv.h"
glslc -mfmt=c -DARRAY "$bench/scene.vert" -o "$tmp/array_spv.h"
glslc -mfmt=c -DPLAIN "$tests/ids.frag" -o "$tmp/fragment_spv.h"
glslc -mfmt=c "$bench/cull.comp" -o "$tmp/buffer_spv.h"
allocator="$render/resources/frame_allocator.c"
planner="$render/compiler/execution.c"
units=()
for source in "$render"/{*.c,recording/*.c,resources/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c,backend/vulkan/*.c}; do
    if [[ $source != "$allocator" && $source != "$planner" ]]; then units+=("$source"); fi
done
cc "${flags[@]}" -r "${units[@]}" -o "$tmp/common.o"
# Resolve setup's revision allocator inside each library. Only the frame
# allocator below should consume the reserved generations in audit.h.
cc "${flags[@]}" -r "$planner" "$tmp/common.o" -o "$tmp/merged.o"
cc "${flags[@]}" -r -DVRX_SEPARATE_PASSES "$planner" "$tmp/common.o" -o "$tmp/separate.o"
cc "${flags[@]}" -c "$allocator" -o "$tmp/allocator.o"
cc "${flags[@]}" -r "$analysis"/*.c -o "$tmp/analysis.o"
build_audit() {
    local binary=$1 policy=$2
    shift 2
    cc "${flags[@]}" "$@" "$fixture" "$tmp/$policy.o" "$tmp/allocator.o" "$tmp/analysis.o" \
        -Wl,--wrap={"$schedule",vrx_next_generation,vkCmdCopyBuffer,SDL_UploadToGPUBuffer} "${libs[@]}" -o "$tmp/$binary"
}
build_audit audit merged
build_audit merged merged -DVRX_AUDIT_PASSES
build_audit separate separate -DVRX_AUDIT_PASSES -DVRX_SEPARATE_PASSES
# The indirect argument tests in 76a9887 changed the input program.
# Run the last pre-indirect integration fixture and the expanded one.
trace() {
    local suite=$1 source=$2
    # Historical command bytes contain a pass for every logical render.
    cc "${flags[@]}" -I"$tests" -DVRX_SEPARATE_PASSES "$source" "$trace_probe" -Wl,--wrap=vrx_frame_compile \
        "$tests/support/test_gpu.c" "$tmp/separate.o" "$tmp/allocator.o" "$tmp/analysis.o" "${libs[@]}" -o "$tmp/$suite"
    "$tmp/$suite" > "$tmp/$suite.trace"
}
trace integration "$tmp/integration.c"
trace indirect "$tests/integration.c"
trace copies "$tests/copies.c"
trace compute "$tests/compute.c"
cc "${flags[@]}" "$bench/historical.c" "$render/t2.c" -o "$tmp/historical"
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
head -1 "$out/audit.csv" > "$out/plan.csv"
sed -n '1s/^/policy,path,/p' "$out/audit.csv" > "$out/chains.csv"
run_audit() {
    local dir=$1 binary=$2
    shift 2
    mkdir "$dir"
    if ! (cd "$dir" && VK_LAYER_VALIDATE_SYNC=1 "../$binary" "$@") > rows 2> validation.log; then
        cat validation.log >&2
        exit 1
    fi
    cat validation.log >&2
    if grep -Eq 'Validation Error|VUID-|SYNC-HAZARD|ERROR / SPEC' validation.log rows; then exit 1; fi
}
for api in sdl vulkan; do
    for mode in 0 1; do
        for path in audit plan; do
            dir="$api-$mode"
            args=()
            if [[ $path == plan ]]; then dir="plan-$dir"; args=(plan); fi
            run_audit "$dir" audit "$api" "$mode" "${args[@]}"
            tail -n +2 rows | sed "s/^/$api,$mode,/" >> "$out/$path.csv"
            for policy in merged separate; do
                run_audit "$policy-$dir" "$policy" "$api" "$mode" "${args[@]}"
                tail -n +2 rows | sed "s/^/$policy,$path,$api,$mode,/" >> "$out/chains.csv"
            done
        done
        for prefix in '' merged- separate-; do
            diff -qr "$prefix$api-$mode" "${prefix}plan-$api-$mode"
        done
        # Only pass encoding and inherited bindings may differ between policies.
        for file in merged-"$api-$mode"/{chain,many,cut}{,.csv,.records} merged-"$api-$mode"/cut.t2; do
            cmp "$file" "separate-${file#merged-}"
        done
    done
    python3 -B "$bench/traces.py" --gpu "$api"
    sed -n "s/  sdl-/  $api-/p" "$base/outputs.sha256" | (cd history && sha256sum --quiet -c -)
done
for policy in merged separate; do
    for mode in 0 1; do
        diff -qr "$policy-sdl-$mode" "$policy-vulkan-$mode"
    done
done
sha256sum {merged,separate}-sdl-{0,1}/* > "$out/chains.sha256"
# Compare the normalized matrix command stream directly to 7F.2.
sed -n '/  sdl-/p' "$frozen/outputs.sha256" | (cd history && sha256sum --quiet -c -)
diff -u <(cut -d, -f1-3,5-15,18 "$out/audit.csv") <(cut -d, -f1-3,5-15,18 "$out/plan.csv")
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
        if [[ $file == commands.t2 ]]; then
            ./historical < "$file" | cmp - <(gzip -dc "$previous/$mode-$file.gz")
        else
            gzip -dc "$previous/$mode-$file.gz" | cmp - "$file"
        fi
    done
done
grep '^live,' "$base/audit.csv" | cut -d, -f2-16,19 | sort > expected
tail -n +2 "$out/audit.csv" | cut -d, -f1-15,18 | sort > actual
diff -u expected actual
sha256sum integration.trace indirect.trace copies.trace compute.trace {sdl,vulkan}-{0,1}/* > "$out/outputs.sha256"
