# VRX

VRX is a C rendering library for recording draws on multiple workers,
compiling them in a declared order and submitting them through SDL GPU or native Vulkan.

## Run an example

Run the examples from the repository root with Bake. The Flecs examples need Flecs available to Bake.
The [`flecs_modules` example](examples/flecs_modules/src/main.c) needs Flecs and SDL3.
[Spatials](examples/flecs_modules/src/Spatials.h), [Shapes](examples/flecs_modules/src/Shapes.h)
and [Surfaces](examples/flecs_modules/src/Surfaces.h) define the scene using Flecs alone.
Set `Position2` relative to the parent. Spatials adds `WorldTransform3` automatically
and computes its 3×3 matrix parent-first during `EcsPostUpdate`.
The camera and a group of shapes are siblings under the window. Moving the group
moves both shapes without moving the camera.

During `ecs_progress`, the [Sdl module](examples/flecs_modules/src/Sdl.c) creates
one native window for each `Window` entity at its requested size and attaches
`SdlWindow` to that entity. The window opens without rendering the shapes.
Closing it removes `Window` and releases its native window. Close the last window
to quit or pass `--frames N` to exit after N updates.

```sh
bake run examples/flecs_modules
bake run examples/flecs_modules -- --frames 12
```

The rendering examples need SDL3 and Vulkan development files.
The native path requires Vulkan 1.3 and dynamic rendering.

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
The four rendering examples use [shared rendering assets](support/rendering/).

## Build and verify

```sh
bake rebuild
bash examples/smoke.sh
bash vendor/vrx/tests/run.sh --gpu
bash format.sh --check
```

The [smoke script](examples/smoke.sh) rebuilds every example, runs `flecs_modules`
for 12 updates and runs each rendering example for 12 frames on SDL GPU and native Vulkan. It exercises
both extraction modes of the two-robot example on each backend.
The [library](vendor/vrx/) includes its own CPU tests. For performance
measurements, use [the benchmark runner](benchmarks/) and the
[Flecs experiment](benchmarks/flecs/). Bake builds the latter separately
with `bake rebuild benchmarks/flecs`.

See the [architecture](docs/architecture.md), [roadmap](TODO.md),
[engineering findings](docs/engineering-findings.md) and
[benchmark history](docs/benchmarks.md).
