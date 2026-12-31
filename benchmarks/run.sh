#!/usr/bin/env bash
# Run from the repository root. CPU output is CSV, diagnostics go to stderr.
set -euo pipefail
case "${1:-}:$#" in
    :0|--gpu:1|--extended:1|--upload-workers:1) ;;
    --execution:2|--controls:2|--parallel-controls:2|--gpu-controls:2|--gpu-staging:2|--gpu-scaling:2|--uploads:2) mkdir -- "$2" ;;
    *)
        echo "Usage: bash benchmarks/run.sh [--gpu|--extended|--upload-workers|--controls DIR|--parallel-controls DIR|--gpu-controls DIR|--uploads DIR|--gpu-staging DIR|--gpu-scaling DIR|--execution DIR]" >&2
        exit 2 ;;
esac
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
if [[ ${1:-} == --execution ]]; then
    bash benchmarks/vrx/gpu/graph/run.sh "$2" "$build"
    exit 0
fi
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror)
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
sources=(vendor/vrx/src/*.c vendor/vrx/src/recording/*.c vendor/vrx/src/resources/*.c
         vendor/vrx/src/graph/*.c vendor/vrx/src/compiler/*.c vendor/vrx/src/backend/*.c vendor/vrx/src/backend/sdlgpu/*.c)
compile_workload() {
    cc "${flags[@]}" -pthread -Ivendor/vrx/include -Ivendor/work/include -Ivendor/vrx/tests/support "$@" "${sources[@]}" "${sdl[@]}"
}

if [[ ${1:-} == --upload-workers ]]; then
    compile_workload -DVRX_BENCH_CONTENTION -DVRX_BENCH_NO_COMPILER_TIMERS \
        benchmarks/vrx/cpu/vrx_upload_workers.c vendor/vrx/tests/support/test_gpu.c -o "$build/workers"
    "$build/workers"
    exit 0
fi
if [[ ${1:-} == --controls || ${1:-} == --parallel-controls ]]; then
    compile_workload benchmarks/vrx/cpu/vrx_baseline.c vendor/vrx/tests/support/test_gpu.c -o "$build/on"
    compile_workload -DVRX_BENCH_NO_COMPILER_TIMERS benchmarks/vrx/cpu/vrx_baseline.c vendor/vrx/tests/support/test_gpu.c -o "$build/off"
    files=()
    for repeat in 1 2; do
        for timers in on off; do
            file="$2/$timers-$repeat.csv"
            "$build/$timers" "$1" > "$file"
            files+=("$file")
        done
    done
    python3 -B benchmarks/tools/vrx_percentiles.py --paired "${files[@]}" > "$2/percentiles.csv"
    exit 0
fi

if [[ ${1:-} != --gpu-* && ${1:-} != --uploads ]]; then
    compile_workload benchmarks/vrx/cpu/vrx_baseline.c vendor/vrx/tests/support/test_gpu.c -o "$build/baseline"
    if [[ ${1:-} == --extended ]]; then
        "$build/baseline" --extended
    else
        "$build/baseline"
    fi
    if [[ ${1:-} != --gpu ]]; then
        exit 0
    fi
fi
layer_flags=()
case $1 in
    --gpu-staging) layer_flags=(-DVRX_BENCH_SCALING -DVRX_BENCH_STAGING) ;;
    --gpu-scaling) layer_flags=(-DVRX_BENCH_SCALING) ;;
esac
cc "${flags[@]}" "${layer_flags[@]}" -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$build/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$build/time.json"
if [[ $1 == --gpu-scaling || $1 == --gpu-staging ]]; then
    # Compile the same source units as compile_workload. Keep this instrumented
    # Bake target private so GNU wrapping never affects application builds.
    target="$build/scaling"
    mkdir -p "$target/src"
    cp -R vendor/vrx/include "$target"
    cp -R vendor/work/include/work "$target/include/"
    suite=vrx_${1#--}
    suite=${suite//-/_}
    cp --parents "${sources[@]}" vendor/vrx/src/{,*/,backend/sdlgpu/}*.h \
        "benchmarks/vrx/gpu/$suite.c" benchmarks/vrx/gpu/*.h \
        benchmarks/vrx/gpu/vrx_upload_times.c benchmarks/support/gpu/*.h support/rendering/*.h "$target/src"
    glslc -mfmt=c benchmarks/support/shaders/vrx_gpu_scaling.frag -o "$target/include/scaling_spv.h"
    cat > "$target/project.json" <<'JSON'
{
    "id": "vrx_gpu_scaling",
    "type": "application",
    "value": {"public": false},
    "lang.c": {
        "c-standard": "gnu11",
        "cflags": ["-O2", "-Wall", "-Wextra", "-Werror", "-pthread"],
        "ldflags": ["-Wl,--wrap=SDL_WaitForGPUFences,--wrap=SDL_SubmitGPUCommandBufferAndAcquireFence",
                    "-Wl,--wrap=vrx_validate_commands,--wrap=vrx_t2_sdlgpu_replay"],
        "lib": ["SDL3", "pthread"]
    }
}
JSON
    bake rebuild "$target"
    files=()
    for mode in latency throughput throughput latency; do
        log="$build/${#files[@]}.log"
        VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
            bake run "$target" -- "$mode" > "$log"
        files+=("$log")
    done
    python3 -B "benchmarks/tools/$suite.py" "$2" "${files[@]}"
    exit 0
fi
if [[ $1 == --uploads ]]; then
    compile_workload benchmarks/vrx/gpu/vrx_gpu_controls.c -o "$build/off"
    compile_workload benchmarks/vrx/gpu/vrx_gpu_controls.c benchmarks/vrx/gpu/vrx_upload_times.c \
        -Wl,--wrap=SDL_WaitForGPUFences,--wrap=SDL_SubmitGPUCommandBufferAndAcquireFence \
        -Wl,--wrap=vrx_validate_commands,--wrap=vrx_t2_sdlgpu_replay -o "$build/on"
    files=()
    for repeat in 1 2; do
        for timers in off on; do
            log="$build/$timers-$repeat.log"
            VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
                "$build/$timers" --uploads > "$log"
            files+=("$log")
        done
    done
    python3 -B benchmarks/tools/vrx_gpu_samples.py "$2" "${files[@]}"
    exit 0
fi
if [[ $1 == --gpu-controls ]]; then
    compile_workload benchmarks/vrx/gpu/vrx_gpu_controls.c -o "$build/controls"
    for repeat in 1 2; do
        VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
            "$build/controls" > "$build/$repeat.log"
    done
    python3 -B benchmarks/tools/vrx_gpu_samples.py "$2" "$build/1.log" "$build/2.log"
    exit 0
fi
bake run benchmarks/vrx/gpu/smoke -- --verify
VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
    bake run benchmarks/vrx/gpu/smoke -- --frames 12 | tee "$build/frames"
awk '
    /^frame=/ {cpu++}
    /^gpu_frame=/ {split($2, ns, "="); if (ns[2] > 0) gpu++}
    END {
        if (cpu != 12 || gpu != 12) {
            print "Expected twelve CPU and twelve GPU samples" > "/dev/stderr"
            exit 1
        }
    }
' "$build/frames"
