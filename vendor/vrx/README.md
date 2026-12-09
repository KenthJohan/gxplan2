# VRX SDL GPU backend

The caller creates the SDL GPU device, claims the window, and owns the
pipelines, materials, and registered static buffers. Initialize the backend
with a per-frame dynamic capacity that is a nonzero multiple of 256 bytes.
Backend finalization releases its own buffers, transfer buffers, and fences;
it does not release caller-owned resources. Keep caller-owned resources alive
until all submissions using them have completed.

The renderer reserves `VRX_DYNAMIC_VERTEX_BUFFER`, `VRX_DYNAMIC_INDEX_BUFFER`,
and `VRX_DYNAMIC_STORAGE_BUFFER` for the dynamic vertex, index, and
graphics-storage buffers. Register static vertex or index buffers with handles
`VRX_DYNAMIC_BUFFER_COUNT` through `VRX_MAX_GPU_BUFFERS - 1`, their actual byte
sizes, and their SDL usage flags. SDL does not allow vertex and index usage on the same buffer.
The storage buffer contains the frame's transform table and is bound for
indexed vertex shaders.

## Frame lifecycle

1. Call `vrx_t2_sdlgpu_begin`. It waits for the selected frame slot's
   fence and maps that slot's upload buffer.
2. Allocate geometry or generic storage as byte ranges with `vrx_gring_alloc`.
   The ring returns an offset and mapped pointer, not a GPU buffer handle.
   Allocate matrices with `vrx_transforms_alloc(&backend.transforms, count, &slice)`;
   it reserves contiguous, 64-byte-aligned storage and records the matrix slots
   for validation. Allocations may be made concurrently.
   Alignment must be a power of two no larger than 256, and the mapped base
   must meet it. Check the return value for invalid requests or exhausted
   capacity.
3. Fill each slice and submit draws with `vrx_stream_submit_indexed` or
   `vrx_stream_submit_array`. For dynamic geometry, select
   `VRX_DYNAMIC_VERTEX_BUFFER` and `VRX_DYNAMIC_INDEX_BUFFER` in the draw and
   use the corresponding slice offsets. Each thread must use its own stream
   bucket. Join all producers before executing; the allocator's atomic head
   alone does not publish their writes.
4. Sort with `vrx_stream_rsort`, then call `vrx_t2cmd_compile` with the active
   ring and transform registry while staging is mapped. The compiler gathers
   transform indices into the ring, records a copy pass covering the final staging range before the
   render passes, and may batch adjacent compatible indexed commands explicitly
   marked `VRX_GCMD_INDEXED_BATCHABLE`. Initialize a `vrx_t2cmd_list_t` once
   and reuse it across frames; compilation validates the sorted snapshot and
   draw payloads, and replaces the list contents. Sort again after any
   subsequent successful submission; even an empty stream must be sorted.
   Do not allocate or modify staging after compilation; a changed allocation
   range or frame generation invalidates the list. Free the list when finished.
5. Call `vrx_t2_sdlgpu_submit` with the compiled list, then clear the stream
   before the next frame. Submission validates the list before unmapping staging
   memory, replays the list's uploads to all three dynamic GPU buffers and draws,
   and fences the submission. The caller retains the list. Do not retain
   slice pointers after execution, or reference a dynamic slice in a later
   frame or in external GPU submissions.

Swapchain acquisition and command-buffer submission are backend frame lifecycle
operations, not Tier-2 commands. If no swapchain texture is available, the
backend skips replay and still submits and fences the command buffer. The
lower-level `vrx_t2_sdlgpu_execute` also replays uploads; callers using it
directly must pad and unmap staging, set `ring.mapped_base` to NULL, and ensure
the list and resources are valid.

If compilation or submission validation fails, the frame remains mapped and
active for correction or finalization. After an SDL failure,
stop the frame loop and finalize the backend. A submission failure makes the
backend unusable for subsequent frames.

## Draw contract

`vrx_gcmd_indexed_t` describes an indexed draw and `vrx_gcmd_array_t`
describes a non-indexed draw. Both contain a vertex buffer handle and byte
offset, count, and instance count. Indexed draws carry a `transform_index`
instead of a model matrix; it selects the first `mat4` in the frame's dynamic
storage buffer. Allocate matrices with `vrx_transforms_alloc`, initialize every
matrix used by the draw, and set `transform_index` to
`slice.byte_offset / sizeof(float[16])`. The compiler gathers each instance's
transform index into a contiguous list for the GPU. Each referenced matrix slot
must have been allocated in the current frame; validation does not detect
uninitialized data. Set
`VRX_GCMD_INDEXED_BATCHABLE` only for order-independent draws; adjacent marked
indexed draws with matching pass, pipeline, material, buffers, offsets, and
index count are emitted as one instanced draw. Other draws retain their
original order and remain separate. Array draws retain their single model
matrix uniform. Indexed draws also require
an index buffer handle, an aligned byte offset, and an index element size of
2 or 4 bytes; `count` is the number of indices. Array draw `count` is the
number of vertices. Both counts must be nonzero. Offsets select the start of
each binding; first vertex/index and
first instance are zero. The caller must ensure vertex data and index values
fit the pipeline's vertex layout and the selected buffers.
Indexed vertex shaders read the transform table from vertex storage slot 0 and
the gathered, 16-byte-stride instance-index list from slot 1. Vertex uniform
slot 0 contains the base index into that list; `gl_InstanceIndex` selects each
transform index, which then selects the matrix. Array vertex shaders continue
to receive one model matrix through vertex uniform slot 0.
Compiler-generated instance lists use generic storage and are not matrices.

## Performance boundaries

Public API Doxygen comments label three execution phases. **Hot path** functions
run while individual producers record a frame and must remain allocation-free;
keep sorting, synchronization, validation, and GPU work out of those calls.
**Frame-boundary hot path** functions run once per frame after producers join or
when the backend rotates slots. **Setup and teardown paths** allocate or release
reusable resources and are never part of steady-state recording.

For standalone use, initialize a `vrx_transforms_t` with an initialized ring,
begin each frame with `vrx_transforms_begin` (rather than `vrx_gring_begin`),
and release it with `vrx_transforms_fini`. Do not reset the ring independently.
The registry records one byte per possible 64-byte matrix slot. Begin/reset,
validation, and finalization must not race with allocations or writes.

Sort keys select pass, pipeline, material, and depth. Pass changes begin a new
render pass preserving the swapchain contents. Each indexed pipeline must
declare two vertex storage buffers and a 4-byte vertex uniform; each array
pipeline must accept a model matrix at vertex uniform slot 0. Each material's
fragment samplers start at slot 0 and must match its pipeline. Sort keys must
encode the intended ordering, including any transparency ordering.

## API documentation

Generate the warning-clean HTML reference from the repository root:

```sh
doxygen vendor/vrx/Doxyfile
```

The entry point is `docs/vrx-doxygen/html/index.html`.

The typed submission API constructs the tag and copies the full payload.
Sort entries remain 16 bytes with 16-byte alignment, and their arrays start on
64-byte boundaries. Stream initialization and submission report failure; the
caller must handle capacity exhaustion. Do not mutate stream internals or
registered backend resources while a frame is being recorded or executed.

## Tests

From the repository root:

```sh
cc -std=gnu11 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include \
  tests/vrx_stream.c vendor/vrx/src/vrx_stream.c vendor/vrx/src/vrx_gring.c vendor/vrx/src/vrx_transforms.c \
  vendor/vrx/src/vrx_t2.c \
  vendor/vrx/src/vrx_t2_sdlgpu.c $(pkg-config --cflags --libs sdl3) \
  -o /tmp/vrx_stream_test
/tmp/vrx_stream_test
cc -std=gnu11 -Wall -Wextra -Werror -Ivendor/vrx/include \
  tests/vrx_backend_dispatch.c vendor/vrx/src/vrx_stream.c \
  vendor/vrx/src/vrx_gring.c vendor/vrx/src/vrx_transforms.c \
  vendor/vrx/src/vrx_t2.c vendor/vrx/src/vrx_t2_sdlgpu.c \
  $(pkg-config --cflags --libs sdl3) -o /tmp/vrx_backend_dispatch_test
/tmp/vrx_backend_dispatch_test
bake rebuild -r
```
