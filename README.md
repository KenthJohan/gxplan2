# VRX

VRX is one C library with a portable Work compiler and a renderer.
The renderer records draws on multiple workers, compiles them in a
declared order and submits them through SDL GPU or native Vulkan.

## Architectural goal

**A domain-independent theory of work compilation, with a domain-specific implementation optimized for rendering.**

The [Work compiler](vendor/vrx/WORK.md) lets us test which operations
can move or combine without graphics hardware. The renderer uses
[Work's graph compiler](docs/architecture.md#work-compiler) with its own
group indices, ranges and storage rules. Both modules ship in `libvrx.a`.
Work also [builds independently in C11](docs/architecture.md#work-within-vrx).

## Run an example

Run the examples from the repository root with Bake. The Flecs examples need Flecs available to Bake.
The [`flecs_modules` example](examples/flecs_modules/src/main.c) uses Flecs and
the VRX SDL GPU backend.
[Scenes](examples/flecs_modules/src/Scenes.h), [Spatials](examples/flecs_modules/src/Spatials.h),
[Shapes](examples/flecs_modules/src/Shapes.h), [Surfaces](examples/flecs_modules/src/Surfaces.h)
and [Rendering](examples/flecs_modules/src/Rendering.h) define the scene, views
and rendering profiles using Flecs alone.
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

The main camera uses the `Standard` profile. The overview uses `Rounded`.
Pass `--compare Standard Rounded` for two views at the same zoom. Swap the
names to swap techniques or use the same name twice to compare identical views.

| Profile | Rectangle | Circle |
|---|---|---|
| `Standard` | Solid quad | Signed distance field (SDF) |
| `Rounded` | Rounded corners using an SDF | Inherited from `Standard` |

Each profile is an entity with a `(DrawWith, shape)` mapping for each shape type.
`Rounded` inherits from `Standard` and overrides only its rectangle mapping.
A camera inherits its defaults with `ecs_add_pair(world, camera, EcsIsA, profile)`.
Flecs allows multiple `IsA` bases. To switch profiles, remove the old base
with `ecs_remove_pair(world, camera, EcsIsA, old_profile)` before adding the new one.

A shape uses its own mapping first, then the nearest `ChildOf` ancestor with
a mapping for that shape type, then the camera default. A group can change
how rectangles look while its circles still follow the camera.

Try `--mixed --compare Standard Rounded` to see all three cases at equal zoom.

| Rectangle | Technique source | Main view | Comparison view |
|---|---|---|---|
| Blue, left | Camera default | Square corners | Rounded corners |
| Green, upper right | `RightColumn` group selects `SdfRectangle` | Rounded corners | Rounded corners |
| Purple, lower right | Shape overrides its group with `QuadRectangle` | Square corners | Square corners |

Use the same calls on a shape, group or scene root.

```c
// Set or replace a rectangle override.
ecs_set_pair(world, entity, DrawWith, ecs_id(Rectangle), {.technique = SdfRectangle});

// Remove the override to use the next available mapping.
ecs_remove_pair(world, entity, ecs_id(DrawWith), ecs_id(Rectangle));
```

The next draw uses the current hierarchy. The Vrx module checks technique
compatibility when a mapping is set and checks that cameras have defaults
for both shapes when they inherit a profile.

To try a third profile, add these lines before `return profiles` in
[`create_profiles`](examples/flecs_modules/src/main.c). Run with
`--compare Square Standard` to check that both views look identical.

```c
ecs_entity_t square = ecs_entity(world, {.name = "Square", .parent = profiles});
ecs_add_pair(world, square, EcsIsA, rounded);
ecs_set_pair(world, square, DrawWith, ecs_id(Rectangle), {.technique = QuadRectangle});
```

During `ecs_progress`, the [Sdl module](examples/flecs_modules/src/Sdl.c) creates
one native window for each `Window` entity at its requested size and attaches
`SdlWindow` to that entity. The two windows [share one renderer](vendor/vrx/README.md#recording-across-windows),
quad mesh, material and technique pipelines. Each `VrxTarget` holds its own window handle.
`BeginFrame` gathers the windows and declares one pass per target.
`DrawRectangles` and `DrawCircles` each use one query.
`Scene(up, $scene)` binds the nearest scene root and `Views($camera, $scene)`
selects cameras viewing that root. Shapes without a scene ancestor are skipped.
For rectangles, the optional `DrawWith(self|up, Rectangle)` term finds the
nearest override. `DrawWith($camera, Rectangle)` supplies the default.
Circles use the same query structure with `Circle`. Entities in the same
Flecs table can select different techniques through their own mappings.
For each camera with a valid projection and a live target on an ancestor,
the system projects the shared world transforms and records the shapes in the
target's pass. The [shape shaders](support/rendering/README.md) clip each shape
to the camera's viewport. Each pass draws lower Flecs entity numbers first,
independently of query order. `EndFrame` compiles once and presents both
views.

Closing either window releases its target before SDL destroys the native window.
The remaining window keeps using the same renderer.
Close the last window to quit or pass `--frames N` to exit after N updates.

```sh
bake run examples/flecs_modules
bake run examples/flecs_modules -- --compare Standard Rounded
bake run examples/flecs_modules -- --mixed --compare Standard Rounded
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
Include `<vrx/vrx_work.h>` and link `libvrx.a` to use Work alone.
Run `sh vendor/vrx/tests/work/isolate.sh` for the standalone C11 tests,
`sh vendor/vrx/tests/archive.sh` for the [clean library and consumer check](vendor/vrx/WORK.md#build-and-test) and
`bash vendor/vrx/tests/run.sh --equivalence` to check VRX against the
[independent test reference](docs/work-equivalence.md#reusable-plans).
The [library](vendor/vrx/) includes its own CPU tests. For performance
measurements, use [the benchmark runner](benchmarks/) and the
[Flecs experiment](benchmarks/flecs/). Bake builds the latter separately
with `bake rebuild benchmarks/flecs`.

See the [architecture](docs/architecture.md), [roadmap](TODO.md),
[engineering findings](docs/engineering-findings.md) and
[benchmark history](docs/benchmarks.md).
