# Flecs and VRX integration experiment

This is a finite offscreen SDL Vulkan experiment. Run `bake run benchmarks/flecs`
from the repository root for a reference and an extracted frame. The
[VRX contract](../../vendor/vrx/README.md#frame-lifecycle) applies unchanged.

## State and ownership

| Owner | Contract |
|---|---|
| Flecs world | Owns entity generations, mutable transforms and render components. Finish mutations and publish world transforms before borrowing table spans. Release all spans before structural changes. |
| Application | Assigns stable destination slots independently of Flecs IDs and row order. Replacing an occupant invalidates that slot. Only CPU descriptions may survive a frame. |
| View | Determines visibility and projection. A sequence identifies a slot in a phase. A packet may cover consecutive slots only within one instance reservation and with equal phase, depth, mesh and material. Shader identity is sequence plus local ID. |
| Executor | One job owns each encoder. Join before compiling. Nested work on the same pool runs inline. Overlap simulation only on disjoint storage. |
| VRX | Owns frame allocations, generated instance tables, command validation, submission and retirement. Every frame uploads fresh matrices, even when CPU extraction is incremental. |

The non-ECS control builds the same logical scene directly. The instrumented
runner checks expanded instances, bindings, transforms, native work and image
readbacks. Benchmark-only probes stay outside the application build.

## Build, run and verify

Use Bake with the sibling Flecs project available. The program opens a
hidden SDL window and renders into an 800 × 600 offscreen target. The
default run verifies the mixed world. `check` visits all eight scenes and
75 configurations with a short sample. Use the instrumented runner for
performance results.

```sh
bake rebuild benchmarks/flecs
bake run benchmarks/flecs
bake run benchmarks/flecs -- check
bash benchmarks/flecs/tools/run.sh /tmp/vrx-flecs-new
python3 -B benchmarks/flecs/tools/samples.py /tmp/vrx-flecs-new
python3 -B benchmarks/flecs/tools/patterns.py 5 10 scattered
```

The runner needs Linux, the [GPU scaling prerequisites](../../benchmarks/README.md#gpu-scaling),
a Flecs distribution at `../flecs/distr` or `$FLECS_DIR/distr`, a fresh
output directory and the CPU topology in the [report](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/flecs.md).
The placement control reads the pool from Git revision `09abae0`.
Use the same compiler, device and driver for repeats. The captured
fragment shader comes from [the scaling source](../../benchmarks/support/shaders/vrx_gpu_scaling.frag).
Regenerate it from the repository root with

```sh
glslc -mfmt=c benchmarks/support/shaders/vrx_gpu_scaling.frag -o - | clang-format --assume-filename=benchmarks/flecs/src/scaling_spv.h > benchmarks/flecs/src/scaling_spv.h
```

## Experiment code

The [persistent element comparison](../external/README.md#persistent-elements)
uses the same CHURN workload, stable destinations and Flecs queries. It
times selecting dirty runs separately from applying changes, including
migrations and replacements. It compares exact and page-rounded fetches
with a complete gather on SDL GPU and Vulkan.

| File | Responsibility |
|---|---|
| [Vrx.h](src/Vrx.h) and [Vrx.c](src/Vrx.c) | Flecs layouts, slot updates, query spans, transform publication, extraction, camera projection and direct scene generation |
| [pool.c](src/pool.c) | Persistent FIFO workers with two simultaneous batches, nested dispatch and a synchronous compiler executor |
| [render.c](src/render.c) and [pack.h](src/pack.h) | Frame budgets, per-lane reservations, contiguous commands, compilation, submission, readbacks and clocks |
| [main.c](src/main.c) | Paired workloads and reverse case order |
| [Test-only audit](tools/vrx_flecs_audit.c) | Replay mapped T2 transfers, independently sort the expected slots and check actual bindings and expanded records |
| [Grid](tools/grid.c), [placement](tools/placement.c) and [controls](tools/controls.sh) | Isolate the 6G.6 regressions before measuring extraction |
| [Build](tools/build.sh) and [run](tools/run.sh) | Build and measure the original counter control and the retained loop |
| [Samples](tools/samples.py) and [patterns](tools/patterns.py) | Verify Vulkan pairs and image checksums, summarize runs and replay dirty destination lengths for 8B |
