# VRX triangle

Run from the repository root with `bake run apps/demo1`. Close the window to
exit. The demo requires SDL 3 GPU support and a Vulkan driver supporting
SPIR-V. For a bounded smoke test, run `bake run apps/demo1 -- --frames 12`.
Each line reports compiler counts and begin-to-submit CPU time in nanoseconds.
Run `bake run apps/demo1 -- --verify` to compare separate reference and
batched renders of two transformed triangles plus the particle grid. The
demo checks both triangles are visible and compares every pixel. The
[VRX test instructions](../../vendor/vrx/README.md#tests) also cover device
timestamps and CPU workloads.

The demo uploads a triangle, its indices, and its model matrix to the dynamic
ring each frame. Indexed draws address matrices allocated through the transform
registry by transform index. It draws the 16-bit indexed triangle and an
instanced, non-indexed particle grid in separate passes.
Run at least four frames to exercise reuse of a ring slot.
The shader sources are in `shaders/`. After changing them, regenerate the
embedded headers from the repository root with:

```sh
glslangValidator -V --vn triangle_vert -o apps/demo1/src/triangle_vert.h apps/demo1/shaders/triangle.vert
glslangValidator -V --vn triangle_frag -o apps/demo1/src/triangle_frag.h apps/demo1/shaders/triangle.frag
glslangValidator -V --vn particles_vert -o apps/demo1/src/particles_vert.h apps/demo1/shaders/particles.vert
```
