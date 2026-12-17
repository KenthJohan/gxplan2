# Triangle and particles

Run `bake run examples/triangle` from the repository root with SDL3 and a Vulkan
driver supporting SPIR-V. Close the window to exit or use
`bake run examples/triangle -- --frames 12` to exercise frame slot reuse.

Follow [main.c](src/main.c) from device setup to teardown.

1. Create the [SDL pipelines](../../support/rendering/) and supply immutable binding tables.
2. Begin a frame with one color pass and two phases.
3. Reserve vertex, index and matrix slices. Record an indexed triangle
   in the opaque phase and a 32-instance particle grid in the strict phase.
4. Compile and submit. The compiler adds an instance record and emits three
   uploads. The [memory layout](../../docs/architecture.md#current-upload-path)
   accounts for all 148 transferred bytes.
5. Finalize the backend before releasing the pipelines and device.

For reference image comparisons and timestamps, see
[GPU verification](../../benchmarks/README.md#gpu-verification).
