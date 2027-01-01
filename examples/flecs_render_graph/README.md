# Flecs render graph

Run from the repository root with Flecs available to Bake, SDL3 and Vulkan
development files, and a device supporting buffer compute.

```sh
bake rebuild examples/flecs_render_graph
bake run examples/flecs_render_graph
bake run examples/flecs_render_graph -- --vulkan
bake run examples/flecs_render_graph -- --frames 12
bake run examples/flecs_render_graph -- --vulkan --frames 12
```

| Key | Action |
|---|---|
| Space | Pause or resume orbital motion. Rendering continues. |
| V | Switch presentation between the scene and the scene with velocity arrows. |
| + / − | Add or remove 16 asteroids, from 16 to 512. The keypad also works. |
| G | Toggle graph and renderer statistics in the title. |
| Esc | Quit. |

![Paused asteroid field with velocity arrows](../../docs/data/vrx-7g/overlay.png)

## What to look for

Start with 96 asteroids. Pause and press **G**, then toggle **V** several
times. The arrow tails should stay on the same asteroid centers. The
arrows point along the instantaneous velocity. With arrows hidden, change
the population and toggle them back on. Every current asteroid gets one
arrow, even after reusing all three frame slots.

| Presented version | Declared groups | Live groups | Recorded draws | Emitted draws | Dispatches |
|---|---:|---:|---:|---:|---:|
| Overlay color | 3 | 3 | 2 | 2 | 1 |
| Scene color | 3 | 1 | 2 | 1 | 0 |

## How the frame works

[Flecs](src/field.c) updates positions and velocities together. Extraction
writes one 16-byte [asteroid](src/field.h) and one velocity per entity in
the same query order. Each asteroid stores its world center and one rotation
axis scaled by size. The [vertex shader](../../support/rendering/shaders/asteroids.vert)
forms the perpendicular axis and projects both axes and the center.

[Resizing](src/main.c) updates the projection from the drawable aspect
ratio. A changed projection replaces the 476-byte mesh vertex buffer.
Vertex attribute 2 and the first pair of floats in the compute motion
input carry the same projection. Try both wide and tall windows while
paused. The bodies should retain their shape and the arrows their alignment.

At setup, [`scene_plan`](src/graph.c) compiles one plan with two presentation
choices. It declares the mesh, arrays, maximum sizes and allowed reads.
Each frame, `vrx_renderer_begin_plan` selects the choice and opens a new mapping.
After success the example takes worker zero with `vrx_renderer_encoder`.
It calls `vrx_renderer_end` after recording or `vrx_renderer_cancel` on error.
Workers can fill the groups in any order. Here the overlay draw precedes
the [compute dispatch](../../support/rendering/shaders/arrows.comp) in recording order.
The scene clears and stores the first color. The overlay selects that
color for load and the generated vertices for input, then stores a second
version of the same target. Those reads order both producers before the
overlay. There are no explicit edges.

**V** changes just the presentation root. Both draws and all three groups
are always present. With the scene selected, VRX culls the overlay and
its dispatch. Entry transfers still include the velocity slice used only
by compute. For *N* asteroids the title reports the same **40N + 8 bytes**
either way, comprising 16N for bodies, 8N + 8 for velocities and projection,
and 16N for the generated instance table. At 96 asteroids this is 3,848 B
per frame, excluding mesh setup. The GPU writes the arrow vertices
directly. The output version and draw cover only the current population.

**G** reads the current frame counts through `vrx_renderer_stats` after frame end.
It adds no graph build, commands or transfers. A skipped presentation executes none of that work. The
example continues on a skip and exits on a failure.

See the [plan checks](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/dynamic-lists.md), [recording comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/recording.md) and
[matrix controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/compact-asteroids.md) for both backends.
