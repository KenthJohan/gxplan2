# VRX SDL GPU backend

The caller creates the SDL GPU device, claims the window, and owns the
pipelines, materials, and registered static buffers. Initialize the backend
with a per-frame dynamic capacity that is a nonzero multiple of 256 bytes.
Backend finalization releases its own buffers, transfer buffers, and fences;
it does not release caller-owned resources. Keep caller-owned resources alive
until all submissions using them have completed.

The backend reserves buffer handles 0 and 1 for the dynamic vertex and index
buffers. Register static buffers with handles 2 through
`VRX_MAX_GPU_BUFFERS - 1`, their actual byte sizes, and their SDL usage flags.
SDL does not allow vertex and index usage on the same buffer.

## Frame lifecycle

1. Call `vrx_t2_sdlgpu_begin`. It waits for the selected frame slot's
   fence and maps that slot's upload buffer.
2. Allocate geometry with `vrx_gring_alloc`, choosing `VRX_GRING_VERTEX` or
   `VRX_GRING_INDEX`. Allocations may be made concurrently. Alignment must be
   a power of two no larger than 256, and the mapped base must meet it. Check
   the return value for invalid requests or exhausted capacity.
3. Fill each slice and submit draws with `vrx_stream_submit_indexed` or
   `vrx_stream_submit_array`. Each thread must use its own stream bucket. Join
   all producers before executing; the allocator's atomic head alone does not
   publish their writes.
4. Sort with `vrx_stream_rsort`, then call `vrx_t2cmd_compile` while staging
   is mapped. Initialize a `vrx_t2cmd_list_t` once and reuse it across frames;
   compilation validates the sorted snapshot and draw payloads, and replaces
   the list contents. Sort again after any subsequent successful submission;
   even an empty stream must be sorted. Free the list when finished.
5. Call `vrx_t2_sdlgpu_submit` with the compiled list, then clear the stream
   before the next frame. Submission validates the list before unmapping staging
   memory, uploads the used range to both GPU buffers, replays the list, and
   fences the submission. The caller retains the list. Do not retain
   slice pointers after execution, or reference a dynamic slice in a later
   frame or in external GPU submissions.

If compilation or submission validation fails, the frame remains mapped and
active for correction or finalization. After an SDL failure,
stop the frame loop and finalize the backend. A submission failure makes the
backend unusable for subsequent frames.

## Draw contract

`vrx_gcmd_indexed_t` describes an indexed draw and `vrx_gcmd_array_t`
describes a non-indexed draw. Both contain a model matrix, vertex buffer
handle and byte offset, count, and instance count. Indexed draws also require
an index buffer handle, an aligned byte offset, and an index element size of
2 or 4 bytes; `count` is the number of indices. Array draw `count` is the
number of vertices. Both counts must be nonzero. Offsets select the start of
each binding; first vertex/index and
first instance are zero. The caller must ensure vertex data and index values
fit the pipeline's vertex layout and the selected buffers.
Instance IDs use the shader's built-in instance index; no separate instance
index buffer is generated.

Sort keys select pass, pipeline, material, and depth. Pass changes begin a new
render pass preserving the swapchain contents. Each pipeline must accept a
model matrix at vertex uniform slot 0; each material's fragment samplers start
at slot 0 and must match its pipeline. Sort keys must encode the intended
ordering, including any transparency ordering.

The typed submission API constructs the tag and copies the full payload.
Sort entries remain 16 bytes with 16-byte alignment, and their arrays start on
64-byte boundaries. Stream initialization and submission report failure; the
caller must handle capacity exhaustion. Do not mutate stream internals or
registered backend resources while a frame is being recorded or executed.

## Tests

From the repository root:

```sh
cc -std=gnu11 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include \
  tests/vrx_stream.c vendor/vrx/src/vrx_stream.c vendor/vrx/src/vrx_gring.c \
  vendor/vrx/src/vrx_t2.c \
  vendor/vrx/src/vrx_t2_sdlgpu.c $(pkg-config --cflags --libs sdl3) \
  -o /tmp/vrx_stream_test
/tmp/vrx_stream_test
cc -std=gnu11 -Wall -Wextra -Werror -Ivendor/vrx/include \
  tests/vrx_backend_dispatch.c vendor/vrx/src/vrx_stream.c \
  vendor/vrx/src/vrx_gring.c \
  vendor/vrx/src/vrx_t2.c vendor/vrx/src/vrx_t2_sdlgpu.c \
  $(pkg-config --cflags --libs sdl3) -o /tmp/vrx_backend_dispatch_test
/tmp/vrx_backend_dispatch_test
bake rebuild -r
```
