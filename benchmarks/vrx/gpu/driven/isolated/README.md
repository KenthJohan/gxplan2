# Optional direct Vulkan controls

Two independent comparisons render the same 256 × 256 opaque grid. A
4 × 4 tile is one meshlet with 25 vertices and 32 triangles. Every pixel
identifies the material, tile and cell. All resources are immutable after
setup. Check all pixels after completion in separate validation processes.

* Compare 64 material bindings, one packed buffer and one nonuniform
  descriptor array. Keep conventional indexed geometry throughout. The
  array indexes 64 fixed ranges. This tests bindless access to buffer
  resources, with no streaming or update-after-bind.
* Repeat the packed indexed control against a mesh shader consuming one
  packed word per triangle with three local indices. Keep one material
  table, 4,096 tiles and all 131,072 triangles. No task shader or culling.

Each process enables only the optional feature needed by that test.
Unsupported requests return 77. No VRX strategy, plan, scheduling, GPU
visibility or indirect path participates. No result here establishes the
value of changing state dynamically or expanding work.
