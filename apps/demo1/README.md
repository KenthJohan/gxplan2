# VRX triangle

Run from the repository root with `bake run apps/demo1`. Close the window to
exit. The demo requires SDL 3 GPU support and a Vulkan driver supporting
SPIR-V. For a bounded smoke test, run the built executable with `--frames 3`.

The demo renders an instanced grid of particles using the shared triangle mesh.
The shader sources are in `shaders/`. After changing them, regenerate the
embedded headers from the repository root with:

```sh
glslangValidator -V --vn triangle_vert -o apps/demo1/src/triangle_vert.h apps/demo1/shaders/triangle.vert
glslangValidator -V --vn triangle_frag -o apps/demo1/src/triangle_frag.h apps/demo1/shaders/triangle.frag
glslangValidator -V --vn particles_vert -o apps/demo1/src/particles_vert.h apps/demo1/shaders/particles.vert
```
