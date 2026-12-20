#!/usr/bin/env bash
# Run from the repository root. CPU output is CSV, diagnostics go to stderr.
set -euo pipefail
case "${1:-}:$#" in
    :0|--gpu:1|--extended:1|--upload-workers:1|--ordering:1) ;;
    --execution:2|--graph:2|--scheduling:2|--gpu-scheduling:2|--emission:2|--parallel:2|--parallel-controls:2|--overdraw:2|--depth-policies:2|--gpu-policies:2|--efficiency:2|--controls:2|--gpu-controls:2|--gpu-memory:2|--gpu-replay:2|--gpu-staging:2|--gpu-scaling:2|--uploads:2) mkdir -- "$2" ;;
    *)
        echo "Usage: bash benchmarks/run.sh [--execution DIR|--graph DIR|--scheduling DIR|--gpu-scheduling DIR|--emission DIR|--parallel DIR|--parallel-controls DIR|--ordering|--overdraw DIR|--depth-policies DIR|--gpu-policies DIR|--gpu|--extended|--upload-workers|--efficiency DIR|--controls DIR|--gpu-controls DIR|--gpu-memory DIR|--gpu-replay DIR|--gpu-staging DIR|--gpu-scaling DIR|--uploads DIR]" >&2
        exit 2 ;;
esac
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
if [[ ${1:-} == --execution ]]; then
    bash benchmarks/vrx/gpu/graph/run.sh "$2" "$build"
    exit 0
fi
if [[ ${1:-} == --graph ]]; then
    bash benchmarks/vrx/cpu/graph/run.sh "$2" "$build"
    exit 0
fi
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror)
read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
sources=(vendor/vrx/src/*.c vendor/vrx/src/recording/*.c vendor/vrx/src/resources/*.c
         vendor/vrx/src/graph/*.c vendor/vrx/src/compiler/*.c vendor/vrx/src/backend/*.c vendor/vrx/src/backend/sdlgpu/*.c)
compile_workload() {
    cc "${flags[@]}" -pthread -Ivendor/vrx/include -Ivendor/vrx/tests/support "$@" "${sources[@]}" "${sdl[@]}"
}

if [[ ${1:-} == --scheduling || ${1:-} == --gpu-scheduling ]]; then
    flecs=${FLECS_DIR:-../flecs}/distr
    cc -std=gnu11 -O2 -pthread -DFLECS_NDEBUG -c "$flecs/flecs.c" -o "$build/flecs.o"
    cc "${flags[@]}" -pthread -DFLECS_NDEBUG -I"$flecs" benchmarks/support/simulation/vrx_simulation.c "$build/flecs.o" -lm -o "$build/simulation"
    if [[ $1 == --scheduling ]]; then
        compile_workload -DVRX_BENCH_SCHEDULING benchmarks/vrx/cpu/vrx_parallel.c vendor/vrx/tests/support/test_gpu.c \
            -Wl,--wrap=vrx_emit -o "$build/parallel"
        python3 -B benchmarks/tools/vrx_schedule_runs.py "$2" "$build/simulation" "$build/parallel"
        for label in idle-1 busy-1 busy-2 idle-2; do
            mv "$2/$label.log" "$2/$label.csv"
            gzip -n "$2/$label.csv"
        done
        python3 -B benchmarks/tools/vrx_scheduling.py "$2"
        exit 0
    fi
fi
if [[ ${1:-} == --ordering ]]; then
    compile_workload benchmarks/vrx/cpu/vrx_ordering.c vendor/vrx/tests/support/test_gpu.c -o "$build/ordering"
    "$build/ordering"
    exit 0
fi
if [[ ${1:-} == --efficiency ]]; then
    compile_workload benchmarks/vrx/cpu/vrx_traversal.c vendor/vrx/tests/support/test_gpu.c -o "$build/traversal"
    compile_workload -DVRX_BENCH_NO_COMPILER_TIMERS benchmarks/vrx/cpu/vrx_recording.c vendor/vrx/tests/support/test_gpu.c -o "$build/record"
    for repeat in 1 2; do
        "$build/traversal" > "$2/traversal-$repeat.csv"
        "$build/record" > "$2/record-$repeat.csv"
    done
    python3 -B benchmarks/tools/vrx_efficiency.py "$2"/{traversal,record}-{1,2}.csv > "$2/percentiles.csv"
    exit 0
fi
if [[ ${1:-} == --upload-workers ]]; then
    compile_workload -DVRX_BENCH_CONTENTION -DVRX_BENCH_NO_COMPILER_TIMERS \
        benchmarks/vrx/cpu/vrx_upload_workers.c vendor/vrx/tests/support/test_gpu.c -o "$build/workers"
    "$build/workers"
    exit 0
fi
if [[ ${1:-} == --emission ]]; then
    compile_workload benchmarks/vrx/cpu/vrx_parallel.c vendor/vrx/tests/support/test_gpu.c -o "$build/on"
    compile_workload -DVRX_BENCH_NO_COMPILER_TIMERS benchmarks/vrx/cpu/vrx_parallel.c vendor/vrx/tests/support/test_gpu.c -o "$build/off"
    for timers in on off; do
        "$build/$timers" emission | gzip -n > "$2/emission-$timers.csv.gz"
    done
    python3 -B benchmarks/tools/vrx_parallel.py "$2"/emission-{on,off}.csv.gz > "$2/percentiles.csv"
    exit 0
fi
if [[ ${1:-} == --parallel ]]; then
    compile_workload benchmarks/vrx/cpu/vrx_parallel.c vendor/vrx/tests/support/test_gpu.c -o "$build/parallel"
    for series in mix spread scale sweep; do
        "$build/parallel" "$series" > "$2/$series.csv"
    done
    python3 -B benchmarks/tools/vrx_parallel.py "$2"/{mix,spread,scale,sweep}.csv > "$2/percentiles.csv"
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

if [[ ${1:-} != --gpu-* && ${1:-} != --overdraw && ${1:-} != --depth-policies && ${1:-} != --uploads ]]; then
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
memory=0
if [[ $1 == --gpu-memory ]]; then
    compile_workload benchmarks/vrx/cpu/vrx_churn.c vendor/vrx/tests/support/test_gpu.c -o "$build/churn"
    "$build/churn" > "$2/churn.csv"
    memory=1
    set -- --gpu-replay "$2"
fi
layer_flags=()
summary_flags=()
if [[ $1 == --overdraw || $1 == --depth-policies ]]; then
    layer_flags+=(-DVRX_BENCH_OVERDRAW -DVRX_BENCH_SCALING)
    summary_flags+=(--overdraw)
elif [[ $1 == --gpu-policies ]]; then
    layer_flags+=(-DVRX_BENCH_SCALING -DVRX_BENCH_POLICIES)
elif [[ $1 == --gpu-replay || $1 == --gpu-staging ]]; then
    layer_flags+=(-DVRX_BENCH_SCALING -DVRX_BENCH_STAGING)
    if [[ $memory == 1 ]]; then
        layer_flags+=(-DVRX_BENCH_MEMORY)
    elif [[ $1 == --gpu-replay && ${VRX_REPLAY_AUDIT:-0} == 1 ]]; then
        layer_flags+=(-DVRX_BENCH_AUDIT)
    fi
elif [[ $1 == --gpu-scaling || $1 == --gpu-scheduling ]]; then
    layer_flags+=(-DVRX_BENCH_SCALING)
fi
cc "${flags[@]}" "${layer_flags[@]}" -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$build/timing.so"
cp benchmarks/support/gpu/vrx_timing.json "$build/time.json"
if [[ $1 == --gpu-policies || $1 == --gpu-scheduling || $1 == --gpu-scaling || $1 == --gpu-replay || $1 == --gpu-staging ]]; then
    # Compile the same source units as compile_workload. Keep this instrumented
    # Bake target private so GNU wrapping never affects application builds.
    target="$build/scaling"
    mkdir -p "$target/src"
    cp -R vendor/vrx/include "$target"
    suite=vrx_${1#--}
    suite=${suite//-/_}
    if [[ $1 == --gpu-replay ]]; then suite=vrx_gpu_staging; fi
    if [[ $1 == --gpu-policies || $1 == --gpu-scheduling ]]; then suite=vrx_gpu_scaling; fi
    cp vendor/vrx/tests/support/pool.h "$target/include/"
    cp -R --parents vendor/vrx/src "benchmarks/vrx/gpu/$suite.c" benchmarks/vrx/gpu/*.h \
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
    if [[ $1 == --gpu-policies ]]; then
        glslc -DALPHA=0.5 -mfmt=c benchmarks/support/shaders/vrx_gpu_scaling.frag -o "$target/include/alpha_spv.h"
        sed -i 's/"-O2"/"-O2", "-DVRX_BENCH_REPLAY", "-DVRX_BENCH_POLICIES"/
                s/--wrap=vrx_validate_commands/--wrap=SDL_CreateGPUGraphicsPipeline,--wrap=vrx_order_phase,--wrap=vrx_validate_commands/' "$target/project.json"
        for variant in ordinary audit; do
            if [[ $variant == audit ]]; then
                sed -i 's/"-O2"/"-O2", "-DVRX_BENCH_AUDIT"/' "$target/project.json"
                cc "${flags[@]}" "${layer_flags[@]}" -DVRX_BENCH_AUDIT -fPIC -shared benchmarks/support/gpu/vrx_gpu_time.c -o "$build/timing.so"
            fi
            bake rebuild "$target"
            for order in forward reverse; do
                unset REVERSE
                if [[ $order == reverse ]]; then export REVERSE=1; fi
                for rotation in 0 1 2 3; do
                    ROTATION=$rotation VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
                        bake run "$target" -- throughput > "$build/$variant-$order-$rotation.log"
                done
            done
        done
        python3 -B benchmarks/tools/vrx_gpu_policies.py "$2" "$build"
        exit 0
    fi
    if [[ $1 == --gpu-scheduling ]]; then
        sed -i 's/"-O2"/"-O2", "-DVRX_BENCH_SCHEDULING"/' "$target/project.json"
        bake rebuild "$target"
        VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
            python3 -B benchmarks/tools/vrx_schedule_runs.py "$2" "$build/simulation" bake run "$target" -- throughput
        python3 -B benchmarks/tools/vrx_scheduling.py "$2" --gpu
        exit 0
    fi
    if [[ $1 == --gpu-replay ]]; then
        sed -i 's/"-O2"/"-O2", "-DVRX_BENCH_REPLAY"/' "$target/project.json"
        if [[ $memory == 1 ]]; then
            sed -i 's/"-O2"/"-O2", "-DVRX_BENCH_MEMORY"/' "$target/project.json"
            bake rebuild "$target"
            unset REVERSE
            for order in ascending descending; do
                VRX_LAYER="$build/timing.so" VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
                    bake run "$target" -- throughput > "$2/$order.log"
                export REVERSE=1
            done
            python3 -B benchmarks/tools/vrx_gpu_memory.py "$2"
            exit 0
        fi
        if [[ ${VRX_REPLAY_AUDIT:-0} == 1 ]]; then
            sed -i 's/"-O2"/"-O2", "-DVRX_BENCH_AUDIT"/' "$target/project.json"
            bake rebuild "$target"
            unset REVERSE
            VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
                bake run "$target" -- throughput > "$2/audit.log"
            python3 -B benchmarks/tools/vrx_gpu_replay.py "$2" --audit
            exit 0
        fi
        for variant in ordinary profile; do
            modes=(latency throughput throughput latency)
            if [[ $variant == profile ]]; then
                sed -i 's/"-O2"/"-O2", "-DVRX_BENCH_VALIDATION"/' "$target/project.json"
                modes=(throughput throughput)
            fi
            bake rebuild "$target"
            for i in "${!modes[@]}"; do
                unset REVERSE
                if ((i >= ${#modes[@]} / 2)); then export REVERSE=1; fi
                VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
                    bake run "$target" -- "${modes[i]}" > "$2/$variant-$i.log"
            done
        done
        python3 -B benchmarks/tools/vrx_gpu_replay.py "$2"
        exit 0
    fi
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
if [[ $1 == --depth-policies ]]; then
    glslc -mfmt=c benchmarks/support/shaders/vrx_overdraw.frag -o "$build/heavy_spv.h"
    for scale in 1 2 4; do
        for shader in simple heavy; do
            options=(-DSCALE="$scale" -I"$build")
            if [[ $shader == heavy ]]; then options+=(-DHEAVY); fi
            compile_workload "${options[@]}" benchmarks/vrx/gpu/vrx_overdraw.c \
                -Wl,--wrap=SDL_CreateGPUGraphicsPipeline,--wrap=SDL_BeginGPURenderPass -o "$build/controls"
            dir="$2/${scale}x-$shader"
            mkdir "$dir"
            for order in forward reverse; do
                args=()
                if [[ $order == reverse ]]; then args=(reverse); fi
                VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
                    "$build/controls" "${args[@]}" > "$build/$order.log"
            done
            python3 -B benchmarks/tools/vrx_gpu_samples.py --overdraw "$dir" "$build"/{forward,reverse}.log
        done
    done
    exit 0
fi
if [[ $1 == --gpu-controls || $1 == --overdraw ]]; then
    if [[ $1 == --overdraw ]]; then
        compile_workload benchmarks/vrx/gpu/vrx_overdraw.c -Wl,--wrap=SDL_CreateGPUGraphicsPipeline,--wrap=SDL_BeginGPURenderPass -o "$build/controls"
    else
        compile_workload benchmarks/vrx/gpu/vrx_gpu_controls.c -o "$build/controls"
    fi
    for repeat in 1 2; do
        VK_ADD_LAYER_PATH="$build" VK_INSTANCE_LAYERS=VK_LAYER_VRX_timing \
            "$build/controls" > "$build/$repeat.log"
    done
    python3 -B benchmarks/tools/vrx_gpu_samples.py "${summary_flags[@]}" "$2" "$build/1.log" "$build/2.log"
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
