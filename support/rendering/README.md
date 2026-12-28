# Shared rendering assets

Examples and GPU benchmarks share vertex layouts, pipeline creation
and embedded SPIR-V. [Example setup](example.h) selects SDL GPU by default
or native Vulkan with `--vulkan`. Each vertex shader declares its SPIR-V,
vertex attributes and VRX instance layout. A zero layout selects the array
draw's inline model matrix. Both backends use the same declarations.

The [indexed shader](shaders/triangle.vert) reads a 16-byte record at
the uniform base plus the hardware instance ID. Word zero is an absolute
byte offset in frame storage. The [model layout](model.h) uses 64-byte
matrices aligned to 64, so this shader divides the offset by 64 to index
its matrix array. The [VRX draw contract](../../vendor/vrx/README.md#draw-contract)
also permits other record layouts.

The [rectangle pipelines](rectangle.h) draw an indexed unit quad. Each
64-byte instance holds the projected basis, center, size, straight RGBA and
viewport scale and offset. The [vertex shader](shaders/rectangle.vert)
maps camera coordinates into the window and passes the local position and
half size to the fragment shader. [Solid rectangles](shaders/rectangle.frag),
[rounded rectangles](shaders/rounded_rectangle.frag) and [circles](shaders/circle.frag)
share the viewport clip and straight alpha blending. The latter two compute
coverage from a signed distance in local coordinates.

The [graph example](../../examples/flecs_render_graph/) uses
[arrows.comp](shaders/arrows.comp) to emit nine packed [vertices](vertex.h)
per asteroid. It and [asteroids.vert](shaders/asteroids.vert) read the same
16-byte aligned vec4 records. XY is world position. ZW is the first
rotation axis multiplied by the uniform size. The perpendicular axis
is (-W, Z). Apply the two projection factors after forming the axes.
Vertex location 2 carries those factors in the resident mesh. Compute
reads the identical pair followed by one velocity per instance from
the second slice. VRX supplies absolute word offsets for both slices and the output.
[array.vert](shaders/array.vert) applies the array model matrix directly.

Regenerate the headers from the repository root.

```sh
glslangValidator -V --vn triangle_vert -o support/rendering/triangle_vert.h support/rendering/shaders/triangle.vert
glslangValidator -V --vn triangle_frag -o support/rendering/triangle_frag.h support/rendering/shaders/triangle.frag
glslangValidator -V --vn rectangle_vert -o support/rendering/rectangle_vert.h support/rendering/shaders/rectangle.vert
glslangValidator -V --vn rectangle_frag -o support/rendering/rectangle_frag.h support/rendering/shaders/rectangle.frag
glslangValidator -V --vn rounded_rectangle_frag -o support/rendering/rounded_rectangle_frag.h support/rendering/shaders/rounded_rectangle.frag
glslangValidator -V --vn circle_frag -o support/rendering/circle_frag.h support/rendering/shaders/circle.frag
glslangValidator -V --vn particles_vert -o support/rendering/particles_vert.h support/rendering/shaders/particles.vert
glslangValidator -V --vn array_vert -o support/rendering/array_vert.h support/rendering/shaders/array.vert
glslangValidator -V --vn asteroids_vert -o support/rendering/asteroids_vert.h support/rendering/shaders/asteroids.vert
glslangValidator -V --vn arrows_comp -o support/rendering/arrows_spv.h support/rendering/shaders/arrows.comp
```
