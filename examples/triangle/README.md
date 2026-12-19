# Triangle and particles

Run `bake run examples/triangle` from the repository root with SDL3 and a Vulkan
driver supporting SPIR-V. SDL GPU is the default. Add `--vulkan` after
`--` for [native Vulkan](../../vendor/vrx/README.md#native-vulkan). Close the window to exit or use
`bake run examples/triangle -- --frames 12` to exercise frame slot reuse.

Follow [main.c](src/main.c) from device setup to teardown.

1. Create a window and a [managed renderer](../../vendor/vrx/README.md#managed-renderer).
2. Upload [the mesh](../../support/rendering/triangle.h) once and create two pipelines and an empty material.
3. Begin one color pass. Write a matrix and record the indexed triangle in the opaque phase, then the 32-instance particle grid in the strict phase.
4. End the frame. The compiler joins the matrix and generated instance record in one 80-byte transfer.
5. Destroy the renderer before the window. It drains submissions and releases owned resources.

For reference image comparisons and timestamps, see
[GPU verification](../../benchmarks/README.md#gpu-verification).
