# VRX

VRX is a C rendering library for recording draws on multiple workers,
compiling them in a declared order and submitting them through SDL GPU or native Vulkan.

## Run an example

Use Bake from the repository root with SDL3 and Vulkan development files.
The native path requires Vulkan 1.3 and dynamic rendering. The Flecs examples need Flecs available to Bake.

```sh
bake run examples/triangle
bake run examples/flecs_instancing
bake run examples/flecs_render_graph
bake run examples/flecs_incremental
bake run examples/triangle -- --vulkan
bake run examples/flecs_instancing -- --vulkan
bake run examples/flecs_render_graph -- --vulkan
bake run examples/flecs_incremental -- --vulkan
```

Start with [the triangle and particles](examples/triangle/) for the frame lifecycle.
[The rotating ring](examples/flecs_instancing/) shows how to extract Flecs components
into an instanced draw with explicit pass order.
[The asteroid field](examples/flecs_render_graph/) uses a render graph to
order a compute dispatch and two draws. Press **Space** to pause, **G** to
inspect the graph and **V** to switch the presented color.
[The two robots](examples/flecs_incremental/) show successive revisions of a
Flecs scene. Press **F** to switch extraction modes and **Right** to step
through material changes, table migration, slot reuse and cancellation.
All examples use [shared rendering assets](support/rendering/).

## Build and verify

```sh
bake rebuild
bash examples/smoke.sh
bash vendor/vrx/tests/run.sh --gpu
bash format.sh --check
```

The [smoke script](examples/smoke.sh) explicitly rebuilds all four examples
and runs each for 12 frames on SDL GPU and native Vulkan. It exercises
both extraction modes of the two-robot example on each backend.
The [library](vendor/vrx/) includes its own CPU tests. For performance
measurements, use [the benchmark runner](benchmarks/) and the
[Flecs experiment](benchmarks/flecs/). Bake builds the latter separately
with `bake rebuild benchmarks/flecs`.

See the [architecture](docs/architecture.md), [roadmap](TODO.md),
[engineering findings](docs/engineering-findings.md) and
[benchmark history](docs/benchmarks.md).
