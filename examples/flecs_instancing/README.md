# A rotating ring with Flecs and VRX

With Flecs available to Bake, run `bake run examples/flecs_instancing` from the
repository root. The default is SDL GPU. Pass `-- --vulkan --frames 12` to
exercise [native Vulkan](../../vendor/vrx/README.md#native-vulkan). Close the window
to exit or pass `-- --frames 12` for a short run.

[main.c](src/main.c) imports the [Vrx module](src/Vrx.c), registers Rotate
and creates twelve triangles. The module defines [the components and tag](src/Vrx.h)
and registers Render. At setup the application creates a [renderer](../../vendor/vrx/README.md#managed-renderer),
uploads the shared mesh once and stores its geometry and bindings in the
RenderContext singleton. Each frame refreshes the encoder, sequence and error.
One `ecs_progress()` call runs Rotate in
`EcsOnUpdate` and Render in `EcsOnStore`. Render reads the updated angles
and records draws before the application compiles and submits the frame.

Render matches entities with a Transform and the Renderable tag. Each
Flecs batch gets one matrix allocation and one indexed draw sized to
the batch. VRX can combine compatible draws across tables. Instance order
follows iteration order and may change as entities move between tables.

Create or delete entities between frames without maintaining slot indices.
An empty query leaves only the background visible. The default storage budget covers
16,384 matrices with one generated record each. Packet and upload limits also apply. Exceeding capacity
cancels the frame and exits with an error.

The [Flecs benchmarks](../../benchmarks/flecs/) cover changing populations,
worker scheduling and multiple views.
