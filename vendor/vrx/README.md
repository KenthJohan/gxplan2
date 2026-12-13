# VRX SDL GPU backend

Create an SDL GPU device, claim a window and initialize the backend with
the per-slot capacities and request limit described below. The application
owns the device, window, pipeline and material tables, sampler bindings and
optional offscreen target. Keep those tables immutable and their contents alive through completion.

## Resource identity and ownership

The six distinct handle types in `vrx_resource.h` carry a slot and generation
in an opaque ID. Only buffers have a registry today. Pipeline and material
**sort keys** still contain compact indices into caller-owned tables.
A zero ID is invalid. The low eight bits select a slot. The remaining 56 bits
are a nonzero process-wide generation, shared by frame begins and buffer
registrations. Exhaustion fails new requests permanently before wraparound.
Copy handles by value. Never construct IDs from slot numbers.

A `vrx_buffer_desc_t` describes bytes, usage, memory class and an optional
debug name (copied on creation). Lifetime is separate. Use
`vrx_buffer_create` for persistent owned buffers. GPU memory supports vertex,
index or read-only graphics storage usage. Upload and readback memory use
copy-source and copy-destination usage respectively and cannot be drawn.
`vrx_t2_sdlgpu_import_buffer` borrows an existing GPU buffer. Supply its true
size and usage and retain it until every referencing submission completes.
VRX never frees imports. Use imports for prefilled static geometry. Frame uploads target
three registry-owned GPU buffers, each partitioned by frame slot and
created for one SDL usage. Their private identities occupy three of the
32 slots. Transient lifetime is reserved for graph planning.

```c
vrx_buffer_handle_t vertices;
vrx_buffer_desc_t desc = { 60, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, "triangle" };
if (!vrx_t2_sdlgpu_import_buffer(&backend, native_vertices, &desc, &vertices))
    return false;
vrx_geometry_t mesh = {
    .vertices = { vertices, 0, 60 }, .vertex_stride = 20, .count = 3
};
```

Serialize creation, import and `vrx_buffer_release` with producer work and
frame operations. Release invalidates a handle for new recordings immediately.
Successful recording pins referenced storage for the frame, including across
stream clears and recompilation. An already recorded draw can still compile
and submit. A released, pinned slot becomes available at submission or
cancellation. Each submitted frame retains its own allocation references until
its fence completes, independently of slot reuse. Release an import through
the same API to unregister it. External GPU work is outside this accounting.

## Frame representations

- **T0** declares passes, their dependencies and the resources they read or
  write. Today the contract is implicit. Uploads precede their consumers,
  pass IDs increase, the first pass clears and later passes load the same
  color attachment. There is no graph or T0 object yet.
- **T1** records logical indexed and array draws in worker buckets. Keys name
  state and ordering, payloads refer to geometry and frame data. Worker
  completion order has no rendering meaning.
- **T2** contains ordered executable copies, pass boundaries, bindings,
  uniforms and draws. The backend validates this snapshot and owns swapchain
  acquisition, command submission, fences and slot reuse.

## Frame allocation

See “Current upload path” in `docs/architecture.md` for the demo memory layout.

`vrx_frame_limits_t` sets byte capacities per slot. Each must be a positive
multiple of 256. Each GPU capacity times `VRX_FRAMES_IN_FLIGHT` must fit
in 32 bits. Set a positive `max_uploads` including one request per emitted
indexed draw. Budget alignment and tail padding in both source and destination.

| Arena | Capacity field | Alignment and reuse |
|---|---|---|
| Mapped staging | `staging_bytes` | One fenced transfer buffer per slot, offsets local to the mapping |
| Vertex input | `vertex_bytes` | Separate linear partition per slot, four-byte minimum |
| Index input | `index_bytes` | Separate linear partition per slot, four-byte minimum even for 16-bit indices |
| Graphics storage | `storage_bytes` | Separate linear partition per slot, four-byte minimum, 64 for matrices and 16 for instance records |

```c
vrx_frame_limits_t limits = {
    .staging_bytes = 4096, .vertex_bytes = 1024, .index_bytes = 512,
    .storage_bytes = 2560, .max_uploads = 128
};
if (!vrx_t2_sdlgpu_init(&backend, device, window, &limits))
    return false;
/* After backend and stream begin */
vrx_gring_slice_t v, i, m;
if (!vrx_gring_alloc(&backend.ring, VRX_BUFFER_VERTEX, sizeof(vertices), 4, &v) ||
    !vrx_gring_alloc(&backend.ring, VRX_BUFFER_INDEX, sizeof(indices), 2, &i) ||
    !vrx_transforms_alloc(&backend.transforms, 1, &m))
    return false;
memcpy(v.cpu_ptr, vertices, sizeof(vertices));
memcpy(i.cpu_ptr, indices, sizeof(indices));
memcpy(m.cpu_ptr, matrix, VRX_TRANSFORM_BYTES);
vrx_gcmd_indexed_t draw = {
    .geometry = {.vertices = v.destination, .indices = i.destination,
                 .vertex_stride = sizeof(vertices[0]), .index_format = VRX_INDEX_U16,
                 .count = sizeof(indices) / sizeof(indices[0])},
    .transforms = m.destination, .instance_count = 1
};
```

Choose exactly one GPU usage. Supply a positive byte count and power-of-two
alignment through 256. The mapped base must meet the effective alignment,
at least four. A short critical section reserves the staging span, the
independently aligned destination and an ordered request together. Exhaustion
or invalid input consumes nothing. Write exactly `destination.byte_size`
bytes at `cpu_ptr`. Each copy rounds its length up to four bytes. VRX
zeroes that tail on reservation. Alignment gaps are never transferred.
Neither gaps nor padding are accessible through draw slices. Offsets in
destination slices are absolute in the selected GPU buffer. They cannot
be used to locate bytes in staging.

## Frame lifecycle

1. Call `vrx_t2_sdlgpu_begin`. It waits for the selected frame slot's
   fence, retires completed references and maps that slot's upload buffer.
   Call `vrx_stream_begin(&stream, backend.resources)` to reset and attach
   each stream to this recording generation.
2. Allocate and initialize geometry, storage and transforms as above.
   Producers may allocate concurrently. Matrix reservations also mark the
   corresponding storage slots for validation.
3. Submit draws with `vrx_stream_submit_indexed` or `vrx_stream_submit_array`.
   Give each worker its own stream bucket. Join all producers before sorting
   or consuming payloads. Reserving bytes does not publish later writes.
4. For state-first work sort with `vrx_stream_rsort`. For a known legal
   sequence use `vrx_stream_sort_ranked` (see ordering below). Then call
   `vrx_t2cmd_compile(&list, &stream, &backend.ring, &backend.transforms, VRX_COMPILE_OPTIMIZED)`
   while staging is mapped. The compiler validates producer ranges, gathers
   instance indices in storage, freezes all requests, then emits a copy pass
   before rendering if any uploads exist. It may batch adjacent compatible
   indexed commands explicitly marked `VRX_GCMD_INDEXED_BATCHABLE`.
   Initialize a `vrx_t2cmd_list_t` once and reuse it across frames. Compilation
   validates the sorted snapshot and replaces the list contents. Sort again
   after submitting more draws. Even an empty stream must be sorted.
   Successful compilation closes allocation. Do not write through retained
   pointers. Recompilation discards the old compiler allocations and invalidates
   prior lists, even at identical sizes. A failed compile rolls back compiler
   reservations. Free the list when finished.
5. Call `vrx_t2_sdlgpu_submit` with the compiled list, then begin a fresh stream
   in the next frame. Submission validates the list before unmapping staging
   memory. It checks the frame generation, frozen plan revision, exact ordered
   coverage of each source and destination, and draw ranges. It replays copies and draws
   and fences the submission. The caller retains the list. Do not retain
   slice pointers after execution, or reference a dynamic slice in a later
   frame or in external GPU submissions.

Validation failure leaves staging mapped for correction. After joining
producers, `vrx_t2_sdlgpu_cancel` unmaps, drops recording pins and keeps the
same slot for a new generation. Acquisition failure also drops recording pins.
A missing swapchain texture skips replay and releases the pins immediately.
The backend still submits and fences the empty command buffer. A partial
replay retains pins through its fence. A failed submission blocks new frames
and requires device idle at finalization. Finalization cancels active recording
and waits for outstanding work before releasing owned storage. If waiting
fails, finalization returns false and retains resources for a retry.

## Draw contract

Both draw payloads carry a `vrx_geometry_t` by value. Each buffer slice
specifies a handle, byte offset and positive byte size. The complete slice
must fit the buffer and dynamic ranges must be covered by current
reservations of the correct usage. Vertex offsets and nonzero strides are multiples of four.
For array draws leave the index slice and format zero and provide at least
`count * vertex_stride` bytes. Indexed draws need at least one complete
vertex and `count` aligned indices of format `VRX_INDEX_U16` or
`VRX_INDEX_U32`. The caller must match the pipeline stride and ensure
index values address complete vertices within the slice. First vertex,
index and instance are zero. Counts and instance counts must be positive.

For indexed draws set `transforms` to `transform.destination` from a
`vrx_transforms_alloc` reservation. Subranges must contain enough consecutive
64-byte matrix slots for all instances. The compiler checks frame identity,
alignment, range and allocation coverage, then gathers absolute matrix indices.
Initialize every referenced matrix. Mark only order-independent draws with
`VRX_GCMD_INDEXED_BATCHABLE`. Adjacent marked draws can batch when pass,
pipeline, material and complete geometry match. Array draws retain one
inline model matrix.

Indexed vertex shaders read the transform table from vertex storage slot 0 and
the gathered, 16-byte-stride instance-index list from slot 1. Vertex uniform
slot 0 contains the base index into that list; `gl_InstanceIndex` selects each
transform index, which then selects the matrix. Array vertex shaders continue
to receive one model matrix through vertex uniform slot 0.
Compiler-generated instance lists use generic storage and are not matrices.

## Performance boundaries

Public API Doxygen comments label three execution phases. **Hot path** functions
run while individual producers record a frame and must remain allocation-free;
recording checks handle identity and marks a shared bit on first use of a
static slot. Full range checks, sorting and GPU work stay at frame boundaries.
**Frame-boundary hot path** functions run once per frame after producers join or
when the backend rotates slots. **Setup and teardown paths** allocate or release
reusable resources and are never part of steady-state recording.

For standalone use, initialize a `vrx_transforms_t` with an initialized ring,
begin each frame with `vrx_transforms_begin`, and release it with
`vrx_transforms_fini` followed by `vrx_gring_allocator_fini`. Do not
reset the ring independently.
Standalone allocation tests can use a ring without a backend. All draw
compilation, including array-only work, needs a registry and its active ring
so the compiler can check identities and bounds.
The registry records one byte per possible 64-byte matrix slot. Begin/reset,
validation, and finalization must not race with allocations or writes.

Sort keys select pass, pipeline, material, and depth. Pass changes begin a new
render pass preserving the swapchain contents. Each indexed pipeline must
declare two vertex storage buffers and a 4-byte vertex uniform; each array
pipeline must accept a model matrix at vertex uniform slot 0. Each material's
fragment samplers start at slot 0 and must match its pipeline. State-first keys cannot
encode transparency or painter order across pipelines or materials.

## Ordering and reference execution

Use `vrx_stream_sort_ranked` for an already specified legal order across
state changes. Supply a unique ascending rank per pass in the low 24 bits
(e.g. far to near for transparency, logical sequence for painter order).
Duplicate ranks fail compilation. This is a whole-stream input contract.
The caller still determines the order. The default radix and comparison
sorts use the full key and are only suitable when that ordering is legal.

Pass `VRX_COMPILE_OPTIMIZED` or `VRX_COMPILE_REFERENCE` to
`vrx_t2cmd_compile`. Both respect the chosen order. Reference emits one
draw per input and one copy per reservation. Optimized emission scans
adjacent requests in order within the single pre-render upload interval.
It joins only forward-contiguous, four-byte-aligned source and destination
ranges with identical resource identities. It never sorts writes or bridges
a gap, overlap or pass boundary. The backend checks each physical copy
against whole requests in sequence, independently of batching policy.
The baseline also executes individual logical writes in a CPU reference
and checks their destination bytes against the replayed transfers. Never
reuse a compiled list after recompiling. Benchmark each mode from fresh inputs.

## Measurements

Read `list.stats` after a successful compile. Counts describe the T2 plan,
even if presentation is skipped. Batches count runs combining multiple
draws. Changes count emitted bindings, including rebinds and storage slots.
Every successful ring reservation requests one logical copy, including
generated instance tables. Useful bytes exclude padding and gaps. Transferred
bytes sum physical uploads including initialized tails. Peak bytes
cover occupied recording payloads, bucket and sort entries (including
scratch), staging high water, upload records, indexed useful ranges,
transform coverage, batch records and T2 bytes. This excludes unused capacity, allocator overhead, stack and driver
memory. Sort time includes gathering. Compile time includes validation,
batch formation and encoding, excludes sorting. Batch time is a subset.
All durations are elapsed nanoseconds.

CPU frame time covers begin through submit including waits (through compile
in CPU tests). GPU time is measured independently with device timestamps
in the Vulkan demo test. CPU-only runs report GPU time as unavailable.
No fence or presentation wait is used as a GPU duration.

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
backend storage. Keep a backend at a stable address and finish using attached
streams before finalizing it.

## Tests

From the repository root, with SDL3 development files and pkg-config installed,
run the stream, backend dispatch, resource lifetime, upload, coalescing
and baseline suites together. The integration tests use public VRX headers
and `tests/vrx_test_gpu.c` for SDL allocation and fence operations. The
private coalescing unit test also supplies overlapping write sequences
that linear reservations cannot produce. The runner links
`vendor/vrx/src/*.c`, `vendor/vrx/src/resources/*.c` and
`vendor/vrx/src/compiler/*.c`.
The script builds them with GNU C11, `-O2 -Wall -Wextra -Werror` and pthreads.

```sh
bash tests/vrx_baseline.sh > /tmp/vrx-before.csv
# Repeat after the change on the same machine and build configuration.
bash tests/vrx_baseline.sh > /tmp/vrx-after.csv
diff -u /tmp/vrx-before.csv /tmp/vrx-after.csv
```

Compare rows by scene, worker count and mode. Each row reports the trial
with median CPU time among five measured frames after one warm-up. CPU
time includes backend and stream begin, recording and worker creation/join.
Independent replay checks and cancellation are outside the timed interval.
Single-worker cases run inline. The runner compares expanded
instances, geometry, state, ordering and uploaded bytes against explicit
expected results. Random materials use fixed inputs. Raw timings vary
between runs. A correctness mismatch fails the run. Compare the
original CPU snapshot in `docs/vrx-baseline.csv` with the registry results
in `docs/vrx-milestone-2.csv` and the upload results in `docs/vrx-milestone-3.csv`.
The mixed workload checks 8 MiB of vertices, 2 MiB of indices and 6 MiB
of storage against three independent destination ranges.

For full integration run both Bake rebuilds after header changes. The
GPU option runs the CPU suites again, compares two independent 800 × 600
offscreen targets, then measures twelve normal swapchain frames.

```sh
bake rebuild
bake rebuild -r
bash tests/vrx_baseline.sh --gpu
```

The optional Linux GPU test requires a display, Vulkan development headers,
a Vulkan loader supporting `VK_ADD_LAYER_PATH` and a timestamp-capable
graphics queue. SDL GPU exposes no timestamp queries in the tested build.
The script builds a temporary explicit Vulkan layer for this bounded,
single-device demo. It measures top to bottom of each render command buffer
(including uploads), reads the query pool after completion and pairs
`gpu_frame` with `frame` by number. It fails on missing samples. The layer
assumes serial recording and one primary render command buffer per frame.
It is never installed or linked into VRX. For image checks without the probe,
run `bake run apps/demo1 -- --verify`. The backend accepts a borrowed
`offscreen_target` in the swapchain format for this test. Submission still
validates, records and fences the frame, skipping swapchain acquisition.
