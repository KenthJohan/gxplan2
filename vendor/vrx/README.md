# VRX SDL GPU backend

VRX records ordered Tier 1 GPU work without imposing scene, transform,
material, or shader-data layouts. An optional Tier 2 collector orders
self-contained draws within caller-defined passes. The SDL backend supports
explicit buffer uploads, one color attachment with optional depth, graphics
bindings, and direct draws. A frame graph, compute, indirect draws, and other
backends are not implemented.

## Resources and ownership

The caller owns the SDL GPU device and any claimed windows. Initialize
`vrx_sdlgpu_t` with the device and a nonzero per-frame staging capacity
divisible by 256. Register each claimed window with
`vrx_sdlgpu_swapchain_register`; use its handle as the color target of a pass.
No window is needed for offscreen-only frames. One backend can use multiple
windows and a shared resource table. All registered windows must be created
on the thread that acquires and submits their swapchains.

Create owned buffers and textures with `vrx_sdlgpu_buffer_create` and
`vrx_sdlgpu_texture_create`. Alternatively, explicitly import caller-owned SDL
objects with descriptions matching their actual size, format, and usage.
Resource creation, import, and destruction require an inactive frame and
exclusive backend access. VRX never releases an imported object.

Handles are valid only for the backend that created them. Destruction
immediately invalidates the handle and defers release of owned resources until
the backend has waited for all potentially dependent frame fences. Unregistering
a swapchain invalidates its handle without releasing its window. Finalizing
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
borrowed SDL sampler table. The indexed `graphics_pipelines` and
`graphics_requirements` tables must describe the actual pipelines' attachment
formats and required binding slots. Slot masks use bit
N for slot N, with slots in the range 0-31; SDL uniform slots are limited to
0-3 per stage. Use the same requirements table for Tier 2 collection and SDL
submission. Keep the tables unchanged during collection and submission and
keep their SDL objects alive through GPU completion.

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
   aligned. A pass uses a registered swapchain or an offscreen color texture and may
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
swapchain is unavailable, only its render passes are skipped; offscreen work
and other windows continue. If an extent changes and no longer matches a depth
attachment, SDL requires already acquired images to be submitted before VRX
can report the mismatch; this may present empty images. Abort the frame and
recreate the attachment. An SDL acquisition failure after another window was
acquired also requires an empty submission and poisons the backend.

VRX checks handle generations, resource usage and ranges, pass nesting,
pipeline attachment formats, required binding masks, and index-buffer ranges.
The caller is responsible for pipeline metadata, vertex layouts and ranges,
index values, shader data layout, and ensuring imported metadata is correct.
SDL requires uniform data to follow its shader layout rules. SDL also documents
portability limitations for built-in vertex/instance IDs with nonzero draw
offsets; use zero offsets when relying on those built-ins.

## Optional Tier 2 draws

Initialize one `vrx_t2_producer_t` per recording owner and reset each for the
active ring. `vrx_t2_producer_draw` copies a self-contained descriptor and its
uniform data into fixed-capacity storage without allocating. The producer may
record packets for different pass IDs and pipelines in any order. Each packet
must specify every binding required by its pipeline, even if a previous packet
uses the same binding.

After all producers join, provide their pointers in a stable caller-defined
order. For each caller-ordered render pass, begin the Tier 1 pass and call
`vrx_t2_emit_pass` with the complete list of valid pass IDs, then end the pass.
The collector emits only that pass's packets sorted by ascending 64-bit key.
Equal keys follow producer order and then local submission order; producer
completion time is irrelevant. One pass may target each registered window or
an offscreen texture. The caller associates each ID with its target by
opening that Tier 1 render pass before emitting packets for the ID. The
collector does not infer resource dependencies or
choose ordering keys: callers must encode transparency, UI ordering, and other
hazards correctly. It does not sort across pass boundaries.

Producer recording and pass emission return false for invalid input or
capacity exhaustion. Emission leaves the destination list and uniform bytes
unchanged on failure and consumes no staging allocations. Reset producers for
each new frame. Direct ordered Tier 1 commands can be recorded alongside emitted
packets. See [the collector tests](../../tests/vrx_t2.c) and the multi-window
packet dispatch in [the command tests](../../tests/vrx_commands.c).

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
cc -std=gnu11 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include \
  tests/vrx_t2.c vendor/vrx/src/*.c $(pkg-config --cflags --libs sdl3) \
  -o /tmp/vrx_t2_test
/tmp/vrx_t2_test
cc -std=gnu11 -Wall -Wextra -Werror -Ivendor/vrx/include \
  tests/vrx_gpu_smoke.c vendor/vrx/src/*.c $(pkg-config --cflags --libs sdl3) \
  -o /tmp/vrx_gpu_smoke
xvfb-run -a /tmp/vrx_gpu_smoke
bake rebuild -r
```

The GPU smoke test requires an SDL-supported Vulkan device and verifies Tier 2
indexed draws, depth ordering, and sampling an offscreen pass by reading back
the final color output. Use an existing display instead of `xvfb-run` where
appropriate.
