# A rotating ring with Flecs and VRX

With Flecs available to Bake, run `bake run examples/flecs_instancing` from the
repository root. The example uses SDL3 GPU and Vulkan. Close the window
to exit or pass `-- --frames 12` for a short run.

[main.c](src/main.c) starts with twelve triangles. Each frame begins with
a shared mesh upload. One `ecs_progress()` call runs Rotate in
`EcsOnUpdate` and Render in `EcsOnStore`. Render reads the updated angles
and records draws before the application compiles and submits the frame.

Render matches entities with a Transform and the Renderable tag. Each
Flecs batch gets one matrix allocation and one indexed draw sized to
the batch. VRX can combine compatible draws across tables. Instance order
follows iteration order and may change as entities move between tables.

Create or delete entities between frames without maintaining slot indices.
An empty query leaves only the background visible. The configured storage
fits 32 instances including their generated records. Exceeding capacity
cancels the frame and exits with an error.

The [Flecs benchmarks](../../benchmarks/flecs/) cover changing populations,
worker scheduling and multiple views.
