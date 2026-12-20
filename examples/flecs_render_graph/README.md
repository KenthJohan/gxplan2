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

![Paused asteroid field with velocity arrows](../../docs/vrx-7g/overlay.png)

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
writes one matrix and one velocity per asteroid in the same query order.
The [graph](src/graph.c) fixes three work IDs and kinds at begin. It records
the overlay first, before completing the [compute dispatch](../../support/rendering/shaders/arrows.comp).
The scene clears and stores the first color. The overlay selects that
color for load and the generated vertices for input, then stores a second
version of the same target. Those reads order both producers before the
overlay. There are no explicit edges.

**V** changes just the presentation root. Both draws and all three groups
are always present. With the scene selected, VRX culls the overlay and
its dispatch. Entry transfers still include the velocity slice used only
by compute. For *N* asteroids the title reports the same **88N + 8 bytes**
either way, comprising 64N for matrices, 8N + 8 for velocities and scale,
and 16N for the generated instance table. The GPU writes the arrow vertices
directly. The output version and draw cover only the current population.

**G** requests a separate [public graph inspection](../../vendor/vrx/README.md#dependencies-and-liveness)
before submission. Emitted work and transfer counts come from the renderer's
compiled plan. A skipped presentation executes none of that work. The
example continues on a skip and exits on a failure.

See the [paused image comparisons and reproduction steps](../../docs/benchmarks/asteroids.md)
for both backends.
