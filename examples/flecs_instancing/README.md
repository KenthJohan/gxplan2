# A rotating ring with Flecs and VRX

With Flecs available to Bake, run `bake run examples/flecs_instancing` from the
repository root. The example uses SDL3 GPU and Vulkan. Close the window
to exit or pass `-- --frames 12` for a short run.

[main.c](src/main.c) creates twelve entities. Each has a rotation angle
and a distinct slot in the ring. The Flecs system advances the angles.
After each tick, a query copies the resulting matrices into one allocation
for the current VRX frame. The fixed slots keep instance order independent
of iteration order. One indexed draw renders the shared mesh twelve times.

The scene has a fixed population. No Flecs pointers or GPU slices survive
extraction into the next frame. The [Flecs benchmarks](../../benchmarks/flecs/)
cover changing populations, worker scheduling and multiple views.
