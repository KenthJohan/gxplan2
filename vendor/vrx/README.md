# VRX SDL GPU backend

The caller creates and owns the SDL GPU device, claims the window, and owns all
GPU resources. Initialize the backend with that device and window, then supply
arrays of pipelines, materials and meshes that remain valid during execution.
The pipeline and material IDs in each sort key and the mesh ID in each mesh
command index those arrays. Each mesh supplies a vertex buffer at slot 0 and an
index buffer. Each material supplies fragment samplers starting at slot 0;
its bindings must match its pipeline's shader. The mesh model matrix is pushed
to vertex uniform slot 0, so pipelines must use a corresponding uniform buffer.

Each execution sorts the stream, clears the window swapchain, and draws indexed
meshes. Pass IDs establish order and start a new render pass on the same
swapchain, preserving the previous pass's contents. An empty stream still
clears the window. Particle commands are not implemented and cause execution
to fail. Execution returns false and sets an SDL error for unsupported commands,
invalid IDs, or SDL failures. Clear the stream after execution and finalize it
when finished; backend finalization does not release caller-owned resources.

Run the stream and command-validation test from the repository root with:

```sh
cc -std=gnu99 -Wall -Wextra -Werror -Ivendor/vrx/include tests/vrx_stream.c vendor/vrx/src/vrx_stream.c vendor/vrx/src/vrx_backend_sdlgpu.c $(pkg-config --cflags --libs sdl3) -o /tmp/vrx_stream_test
/tmp/vrx_stream_test
```
