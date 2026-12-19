# Shared rendering assets

Examples and GPU benchmarks use the same vertex layout, pipeline creation
and embedded SPIR-V. [Example setup](example.h) selects SDL GPU by default
or native Vulkan with `--vulkan`. Both consume the same geometry, matrices
and shader binaries. Regenerate the headers from the repository root.

```sh
glslangValidator -V --vn triangle_vert -o support/rendering/triangle_vert.h support/rendering/shaders/triangle.vert
glslangValidator -V --vn triangle_frag -o support/rendering/triangle_frag.h support/rendering/shaders/triangle.frag
glslangValidator -V --vn particles_vert -o support/rendering/particles_vert.h support/rendering/shaders/particles.vert
```
