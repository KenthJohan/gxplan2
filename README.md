# VRX

VRX is a C rendering library for recording draws on multiple workers,
compiling them in a declared order and submitting them through SDL GPU or native Vulkan.

## Run an example

Run the examples from the repository root with Bake. The Flecs examples need Flecs available to Bake.
The [`flecs_modules` example](examples/flecs_modules/src/main.c) uses Flecs and
the VRX SDL GPU backend.
[Scenes](examples/flecs_modules/src/Scenes.h), [Spatials](examples/flecs_modules/src/Spatials.h),
[Shapes](examples/flecs_modules/src/Shapes.h) and [Surfaces](examples/flecs_modules/src/Surfaces.h)
define the scene and its views using Flecs alone.
The [Vrx module](examples/flecs_modules/src/Vrx.c) imports the scene modules and SDL.
During `EcsPostUpdate`, [Surfaces](examples/flecs_modules/src/Surfaces.c) computes
`Camera2.view_projection` once per camera from its `Position2`, rotation, zoom
and viewport dimensions. The camera center maps to `(0, 0)`. World Y increases
downward and the top-left of the viewport maps to `(-1, 1)`. The viewport offset
stays separate so the same projection works anywhere on the target.
A valid projection requires a `Position2`, positive viewport dimensions
and positive zoom.

Each window owns one camera. Both cameras show `MainScene` at different
zoom levels. The exclusive `Views` relationship selects one scene per camera.
Calling `ecs_add_pair(world, camera, Views, other_scene)` switches just
that camera. Deleting a scene removes its contents and any `Views` pairs
pointing to it. The cameras stay with their windows.

Each scene root points to itself with `ecs_add_pair(world, root, Scene, root)`.
A shape belongs to the nearest `ChildOf` ancestor with this pair. Relationships
derived from `Scene` with `IsA` also qualify. Moving a group to another scene
moves its shapes with it. The group, three rectangles and three circles opt in
to `WorldTransform3`. Spatials combines their relative positions parent-first
once per update, so moving the group affects both views.

During `ecs_progress`, the [Sdl module](examples/flecs_modules/src/Sdl.c) creates
one native window for each `Window` entity at its requested size and attaches
`SdlWindow` to that entity. The two windows [share one renderer](vendor/vrx/README.md#recording-across-windows),
rectangle mesh, material and pipeline. Each `VrxTarget` holds its own window handle.
`BeginFrame` gathers the windows and declares one pass per target.
`DrawRectangles` matches rectangles and cameras in one query.
`Scene(up, $scene)` binds the nearest scene root and `Views($camera, $scene)`
selects cameras viewing that root. Rectangles without a scene ancestor are skipped.
For each camera with a valid projection and a live target on an ancestor,
it projects the shared world transforms and records the rectangles in the
target's pass. The [rectangle shaders](support/rendering/README.md) clip each shape
to the camera's viewport. Each pass draws lower Flecs entity numbers first,
independently of query order. `EndFrame` compiles once and presents both
views. Circles remain in the scene for a later step.

Closing either window releases its target before SDL destroys the native window.
The remaining window keeps using the same renderer.
Close the last window to quit or pass `--frames N` to exit after N updates.

```sh
bake run examples/flecs_modules
bake run examples/flecs_modules -- --frames 12
```

The following four examples support both SDL GPU and native Vulkan and need
SDL3 and Vulkan development files.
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
The rendering examples use [shared rendering assets](support/rendering/).

## Build and verify

```sh
bake rebuild
bash examples/smoke.sh
bash vendor/vrx/tests/run.sh --gpu
bash format.sh --check
```

The [smoke script](examples/smoke.sh) rebuilds every example, runs `flecs_modules`
for 12 SDL GPU frames and runs the other examples for 12 frames on SDL GPU and native Vulkan. It exercises
both extraction modes of the two-robot example on each backend.
The [library](vendor/vrx/) includes its own CPU tests. For performance
measurements, use [the benchmark runner](benchmarks/) and the
[Flecs experiment](benchmarks/flecs/). Bake builds the latter separately
with `bake rebuild benchmarks/flecs`.

See the [architecture](docs/architecture.md), [roadmap](TODO.md),
[engineering findings](docs/engineering-findings.md) and
[benchmark history](docs/benchmarks.md).
