# VRX SDL GPU backend

VRX records ordered GPU work without imposing scene, transform, sorting,
material, or shader-data layouts. The SDL backend supports explicit buffer
uploads, one color attachment with optional depth, graphics bindings, and
direct draws. A frame graph, compute, indirect draws, and other backends are
not implemented.

## Resources and ownership

The caller owns the SDL GPU device and, when used, the claimed window.
Initialize `vrx_sdlgpu_t` with that device, an optional window, and a
nonzero per-frame staging capacity divisible by 256. A null window is valid
for offscreen-only frames.

Create owned buffers and textures with `vrx_sdlgpu_buffer_create` and
`vrx_sdlgpu_texture_create`. Alternatively, explicitly import caller-owned SDL
objects with descriptions matching their actual size, format, and usage.
Resource creation, import, and destruction require an inactive frame and
exclusive backend access. VRX never releases an imported object.

Handles are valid only for the backend that created them. Destruction
immediately invalidates the handle and defers release of owned resources until
the backend has waited for all potentially dependent frame fences. Finalizing
the backend releases remaining owned resources; SDL defers their physical
destruction as needed. The caller must keep imported resources, pipelines,
samplers, the device, and the window alive until dependent GPU work completes.
For example, the caller can wait with `SDL_WaitForGPUIdle` before releasing
borrowed objects.

The initial texture contract supports single-sample 2D RGBA8, BGRA8, and D32
textures. Buffer and texture usage flags must match their intended bindings;
SDL may reject unsupported formats or usage combinations. SDL does not allow
a buffer to have both vertex and index usage.

The caller provides a borrowed `vrx_sdlgpu_pipeline_t` table and, if needed, a
borrowed SDL sampler table. Pipeline metadata must describe the actual
pipeline's attachment formats and required binding slots. Slot masks use bit
N for slot N, with slots in the range 0-31; SDL uniform slots are limited to
0-3 per stage. Keep the tables unchanged during submission and keep their SDL
objects alive through GPU completion.

## Frame lifecycle

1. Call `vrx_sdlgpu_begin`. It waits for the selected slot's fence and maps
   the slot's upload buffer.
2. Allocate staging slices with `vrx_gring_alloc`. Returned offsets are
   relative to this frame's transfer buffer, not destination GPU buffers.
   Allocations can run concurrently; writers must finish before submission.
   Alignment must be a power of two no larger than 256, and the mapped base
   must satisfy it.
3. Reset reusable `vrx_commands_t` lists for the active ring. Each list has a
   single recording owner and fixed command and uniform-data capacity.
   Producers may use separate lists concurrently; after joining them, append
   lists in the required order with `vrx_commands_append`. Recording copies
   uniform data and does not allocate.
4. Record uploads, render passes, bindings, and draws in execution order.
   Upload source offsets, destination offsets, and sizes must be four-byte
   aligned. A pass uses the swapchain or an offscreen color texture and may
   include a matching-size depth texture. Pipeline attachment formats and
   required binding masks must match the pass and commands.
5. Call `vrx_sdlgpu_submit_commands` once. It validates before unmapping,
   replays the commands in order, submits, and fences the frame. Do not modify
   staging, command lists, resource registrations, or borrowed tables while
   submission is in progress. Do not reuse staging pointers after submission.

Validation failures leave the frame mapped and active for correction or
`vrx_sdlgpu_abort`. Abort invalidates the frame's lists and staging pointers
and lets the caller replace resources before beginning another frame. SDL
failures poison the backend; stop the frame loop and finalize it. If a
swapchain is unavailable, the whole command list is skipped and an empty frame
is submitted. If the swapchain extent changes and no longer matches a depth
attachment, SDL requires the acquired image to be submitted before VRX can
report the mismatch; abort the frame and recreate the attachment.

VRX checks handle generations, resource usage and ranges, pass nesting,
pipeline attachment formats, required binding masks, and index-buffer ranges.
The caller is responsible for pipeline metadata, vertex layouts and ranges,
index values, shader data layout, and ensuring imported metadata is correct.
SDL requires uniform data to follow its shader layout rules. SDL also documents
portability limitations for built-in vertex/instance IDs with nonzero draw
offsets; use zero offsets when relying on those built-ins.

## API reference

Generate the warning-clean HTML reference from the repository root:

```sh
doxygen vendor/vrx/Doxyfile
```

The entry point is `docs/vrx-doxygen/html/index.html`.

## Tests

From the repository root:

```sh
cc -std=gnu11 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include \
  tests/vrx_gring.c vendor/vrx/src/vrx_gring.c -o /tmp/vrx_gring_test
/tmp/vrx_gring_test
cc -std=gnu11 -Wall -Wextra -Werror -Ivendor/vrx/include \
  tests/vrx_resource.c vendor/vrx/src/*.c $(pkg-config --cflags --libs sdl3) \
  -o /tmp/vrx_resource_test
/tmp/vrx_resource_test
cc -std=gnu11 -Wall -Wextra -Werror -Ivendor/vrx/include \
  tests/vrx_commands.c vendor/vrx/src/*.c $(pkg-config --cflags --libs sdl3) \
  -o /tmp/vrx_commands_test
/tmp/vrx_commands_test
cc -std=gnu11 -Wall -Wextra -Werror -Ivendor/vrx/include \
  tests/vrx_gpu_smoke.c vendor/vrx/src/*.c $(pkg-config --cflags --libs sdl3) \
  -o /tmp/vrx_gpu_smoke
xvfb-run -a /tmp/vrx_gpu_smoke
bake rebuild -r
```

The GPU smoke test requires an SDL-supported Vulkan device and verifies
indexed draws and depth ordering across offscreen passes by reading back the
color output. Use an existing
display instead of `xvfb-run` where appropriate.
