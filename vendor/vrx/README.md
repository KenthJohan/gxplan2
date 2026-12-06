# VRX SDL GPU backend

The caller creates and owns the SDL GPU device, claims the window, and owns all
GPU resources. Initialize the backend with that device and window, then supply
arrays of pipelines, materials and meshes that remain valid during execution.
The pipeline and material IDs in each sort key and the mesh ID in each command
index those arrays. Each mesh supplies a vertex buffer at slot 0, an index
buffer, its index element size, and its total index count. Each material
supplies fragment samplers starting at slot 0; its bindings must match its
pipeline's shader. Mesh commands push the model matrix to vertex uniform slot 0.
Particle commands draw the mesh as `particle_count` instances and push
`emitter_pos` to the same uniform slot. Pipelines must use a corresponding
uniform buffer and interpret the uniform data for their command type.

Each execution sorts the stream, clears the window swapchain, and draws indexed
meshes and particle instances. Pass IDs establish order and start a new render
pass on the same swapchain, preserving the previous pass's contents. An empty
stream still clears the window. Execution returns false and sets an SDL error
for unsupported commands, invalid IDs, or SDL failures. Clear the stream after
execution and finalize it when finished; backend finalization does not release
caller-owned resources.

Run the stream and command-validation test from the repository root with:

```sh
cc -std=gnu99 -Wall -Wextra -Werror -Ivendor/vrx/include tests/vrx_stream.c vendor/vrx/src/vrx_stream.c vendor/vrx/src/vrx_backend_sdlgpu.c $(pkg-config --cflags --libs sdl3) -o /tmp/vrx_stream_test
/tmp/vrx_stream_test
```
