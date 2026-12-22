# Shared rendering assets

Examples and GPU benchmarks use the same vertex layout, pipeline creation
and embedded SPIR-V. [Example setup](example.h) selects SDL GPU by default
or native Vulkan with `--vulkan`. Both consume the same geometry, matrices
and shader binaries. Each vertex shader specifies its SPIR-V and whether it
uses the indexed storage tables or the array draw's model matrix.

The [indexed shader](shaders/triangle.vert) reads a 16-byte record at
the uniform base plus the hardware instance ID. Word zero is an absolute
byte offset in frame storage. The [model layout](model.h) uses 64-byte
matrices aligned to 64, so this shader divides the offset by 64 to index
its matrix array. The [VRX draw contract](../../vendor/vrx/README.md#draw-contract)
also permits other record layouts.

The [graph example](../../examples/flecs_render_graph/) uses
[arrows.comp](shaders/arrows.comp) to emit nine packed [vertices](vertex.h)
per asteroid. It reads the same model matrices as the indexed draw and a
second slice containing the projection scale followed by one velocity per
instance. VRX supplies absolute word offsets for both slices and the output.
[array.vert](shaders/array.vert) applies the array model matrix directly.

Regenerate the headers from the repository root.

```sh
glslangValidator -V --vn triangle_vert -o support/rendering/triangle_vert.h support/rendering/shaders/triangle.vert
glslangValidator -V --vn triangle_frag -o support/rendering/triangle_frag.h support/rendering/shaders/triangle.frag
glslangValidator -V --vn particles_vert -o support/rendering/particles_vert.h support/rendering/shaders/particles.vert
glslangValidator -V --vn array_vert -o support/rendering/array_vert.h support/rendering/shaders/array.vert
glslangValidator -V --vn arrows_comp -o support/rendering/arrows_spv.h support/rendering/shaders/arrows.comp
```
