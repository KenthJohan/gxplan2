# VRX SDL GPU backend

Create an SDL GPU device, claim a window and initialize the backend with
the per-slot capacities and request limit described below. The application
owns the device, window, pipeline and material tables, sampler bindings and
optional offscreen target. Keep those tables immutable and their contents alive through completion.

## Resource identity and ownership

The six distinct handle types in `vrx_resource.h` carry a slot and generation
in an opaque ID. Only buffers have a registry today. Pipeline and material
bindings use compact indices into caller-owned tables.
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
compilation and recompilation. An already recorded draw can still compile
and submit. A released, pinned slot becomes available at submission or
cancellation. Each submitted frame retains its own allocation references until
its fence completes, independently of slot reuse. Release an import through
the same API to unregister it. External GPU work is outside this accounting.

## Frame representations

- **T0** supplies an explicit logical pass sequence with attachment operations
  and ordered phases. All uploads precede rendering. Dependency graphs are future work.
- **T1** contains typed packets in worker-local arenas. Each carries logical
  ordering information and binding indices alongside a copied draw payload.
  A pinned indexed packet stores matrix offset and length. Its unique frame
  storage identity comes from the sealed generation.
- **T2** contains ordered executable copies, pass boundaries, bindings,
  uniforms and draws. The backend validates this snapshot and owns swapchain
  acquisition, command submission, fences and slot reuse.

## Frame allocation

See the [current upload path](../../docs/architecture.md#current-upload-path) for the demo memory layout.

`vrx_frame_limits_t` sets byte capacities per slot. Each must be a positive
multiple of 256. Each GPU capacity times `VRX_FRAMES_IN_FLIGHT` must fit
in 32 bits. Set a positive `max_uploads` including one request per emitted
indexed draw (including each split). Budget alignment and tail padding in both source and destination.

| Arena | Capacity field | Alignment and reuse |
|---|---|---|
| Mapped staging | `staging_bytes` | One fenced transfer buffer per slot, shared or partitioned as below |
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
```

When staging covers the sum of all three GPU budgets, each destination
has its own matching source partition in vertex, index, storage order.
The offset within the partition equals the slot-relative GPU offset.
This removes source fragmentation from alternating usages without any
second payload copy. Smaller staging budgets use a shared linear source.
Both layouts have independent destination heads and the same fence owner.

Choose exactly one GPU usage. Supply a positive byte count and power-of-two
alignment through 256. The mapped base must meet the effective alignment,
at least four. A short critical section reserves the staging span, the
independently aligned destination and an ordered request together. Exhaustion
or invalid input consumes nothing. Write exactly `destination.byte_size`
bytes at `cpu_ptr`. Each copy rounds its length up to four bytes. VRX
initializes the final partial word before handing the slice to its writer. Alignment gaps are never transferred.
Neither gaps nor padding are accessible through draw slices. Offsets in
destination slices are absolute in the selected GPU buffer. They cannot
be used to locate bytes in staging.

For equal writes, `vrx_gring_alloc_block` reserves all elements in one
transaction. The result gives the first slice and the byte stride between
elements in both address spaces. Add `i * stride` to the pointer and the
destination offset for element `i`. Each element keeps its own useful length,
zero tail, alignment and logical request. There is no trailing stride gap.
Assign disjoint elements to workers after reservation for deterministic
placement. Independent block reservations are ordered by lock acquisition.

After sealing, the compiler reserves a single contiguous suffix for all
generated instance tables. Both heads align to 16 bytes once. Each indexed
batch, including a split, still owns one request and an exact multiple of
16 bytes. Array draws consume neither. Source and destination offsets advance
by the same lengths in declared order. Only the coordinator advances heads.
Exhaustion rejects the entire suffix before any writer starts.

Once the writers have joined, optimized copy planning consumes that
reservation as one physical span. It may extend the last producer copy
only if both address ranges are contiguous. The span excludes initial
alignment gaps. Reference compilation and submission validation still
walk all logical requests, including each table in the suffix.

## Frame lifecycle

At setup, initialize a reusable frame and command list. Each worker has
exclusive use of one encoder. The arena budget covers copied draw payloads.
VRX reserves packet headers separately. The following example assumes the
backend above has valid tables at pipeline and material index zero. It uses
a vertex array, 16-bit indices and a 4 × 4 matrix supplied by the caller.
The caller handles cleanup on failure.

```c
vrx_frame_t frame;
vrx_t2cmd_list_t list;
vrx_t2cmd_list_init(&list);
if (!vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 64, 8192}))
    return false;
const vrx_phase_desc_t phases[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_STRICT}};
const vrx_pass_desc_t pass = {
    .id = 7, .color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0,0,0,1}},
    .phases = phases, .phase_count = 2
};
const vrx_frame_desc_t desc = {&pass, 1};
if (!vrx_t2_sdlgpu_begin(&backend) ||
    !vrx_frame_begin(&frame, backend.resources, &backend.transforms, &desc))
    return false;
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
vrx_encoder_t worker = vrx_frame_encoder(&frame, 0);
if (!vrx_encoder_indexed(worker, (vrx_draw_t){.pass = 7, .sequence = 42}, &draw))
    return false;
/* Join all producers before compiling. */
if (!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED) ||
    !vrx_t2_sdlgpu_submit(&backend, &list))
    return false;
```

1. Backend begin waits for the selected slot, retires completed references
   and maps staging. Frame begin copies the declarations and claims this
   generation once. Keep the backend at a stable address until you have
   finished recording, compiling and submitting. Each frame owns its workers.
   An encoder expires on sealing, cancellation or frame teardown.
2. Get each worker's encoder for this generation. Allocate and initialize
   slices and record with `vrx_encoder_indexed` or `vrx_encoder_array`.
   Join all workers before compilation. Reservations alone do not publish writes.
3. Compilation seals the packets and producer reservations, gathers packet
   references in worker arena order and validates each draw against the sealed
   snapshot before partitioning and ordering. Sequence, boundary and effect
   checks use phase order. Binding state is checked against emitted T2. Phase plans
   have independent scratch and results. The compiler reserves tables in declared
   pass and phase order, gathers records into those ranges, freezes the requests,
   plans physical copies and finally emits T2. Even a draw-free frame runs declared attachment operations.
   Recording and allocation stay closed after failure. Compiler reservations
   roll back on failure. Retry with the same sealed inputs or cancel and begin
   again to change them. Recompilation replaces generated data and invalidates
   prior plans even at identical sizes. Treat mapped spans and T2 as read-only.
4. Submission validates generation, revision, exact upload coverage, attachments
   and bindings before unmapping. The backend replays and fences the work.
   Opcodes and encoded operands are private to the compiler and backend. Never retain
   mapped pointers or use dynamic slices in other generations. Release the list
   with `vrx_t2cmd_list_free` and the frame with `vrx_frame_fini` at teardown.

Submission validation failure leaves staging mapped for retry or cancellation. After joining
producers, `vrx_t2_sdlgpu_cancel` unmaps, drops recording pins and keeps the
same slot for a new generation. Acquisition failure also drops recording pins.
A missing swapchain texture skips replay and releases the pins immediately.
The backend still submits and fences the empty command buffer. A partial
replay retains pins through its fence. A failed submission blocks new frames
and requires device idle at finalization. Finalization cancels active recording
and waits for outstanding work before releasing owned storage. If waiting
fails, finalization returns false and retains resources for a retry.

### Parallel compilation

After producer join, applications with a persistent pool can call
`vrx_frame_compile_parallel(frame, list, mode, &executor)`. The original
`vrx_frame_compile` always runs inline. Worker count is independent of encoder
count. The caller owns the pool and keeps the executor immutable for the
call. Its synchronous dispatch runs each numbered job exactly once, in any
order, and joins **every** job before returning the combined success result.
A dispatcher unable to launch work must join everything started and report
failure. Publish inputs before launch and results before return. Never retain
a job or its context, reenter the frame, or race producer or registry changes.

VRX decides per stage whether to dispatch. Contiguous slices of gathered
references share a single pinned snapshot and matrix coverage proof.
Each phase exclusively owns both ordering spans and its batch vector.
Only the calling thread assigns requests in declared order. Instance jobs
write disjoint ranges of the assigned tables. All writers finish before
freezing, emitting or rolling back. Large draw streams may also dispatch
two joined emission stages. A cut inherits the preceding draw's pipeline,
layout, material slots, geometry and array uniform within the same pass.
Each range first counts its exact bytes. The coordinator prefixes the sizes
and reserves the list once. Workers encode into disjoint bounded ranges.
The list becomes valid only after all writes agree with their sizes and join.
Material and sampler tables must support concurrent immutable reads. Failure leaves the same sealed producer
state as serial compilation. Both modes preserve serial command and table bytes.

The current policy caps each dispatch at eight jobs. One worker runs inline.
Validation and instance generation need 16,384 packets. Ordering and batching
need 8,192 and 49,152 packets respectively **outside** the largest stripe
of phases assigned by declaration index modulo job count. A single phase
can still split validation and table writes. Parallel emission requires at
least four workers and 16,384 **planned draws** after batching and splitting.
Smaller lists use one sequential pass with checked incremental growth.
These are tuning choices for
the [phase](../../docs/benchmarks/parallelism.md#dispatch-thresholds) and [emission](../../docs/benchmarks/emission.md#parallel-emission) workloads. Use the
serial call if pool latency or contention makes those choices unsuitable.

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
64-byte matrix slots for all instances. The encoder authenticates the
storage handle. The compiler checks alignment, range and allocation coverage
before gathering absolute matrix indices.
Within one sealed snapshot the compiler can reuse a validated geometry
only when both complete slices, stride, format, count and draw type match.
Instance limits, permissions and matrix spans are always per draw. A single
useful storage interval consisting entirely of allocated matrix slots can
prove coverage in bulk. Mixed storage and disjoint uploads require exact
per-slice checks. Initialize every referenced matrix.

Array draws retain one inline model matrix
and execute individually. Array shaders receive that matrix in vertex uniform
slot 0. Indexed shaders bind frame storage in vertex slots 0 (matrices) and 1
(instance records). Vertex uniform 0 supplies the uint32 base record. Fetch
record `base + gl_InstanceIndex`. Each record has four uint32 words.

| Indexed shader contract | Record words in order |
|---|---|
| Default | Absolute matrix index, zero, zero, zero |
| `VRX_GCMD_INDEXED_LOGICAL_IDS` | Absolute matrix index, logical sequence, instance within input, zero |

Use a pipeline that consumes the declared layout. The logical ID layout
preserves the original zero-based local ID even across splits. Sequence IDs
are unique within a phase. Set `VRX_GCMD_INDEXED_BATCHABLE` only when the
shader uses the hardware instance ID solely to address records and combining
or splitting preserves all observable behavior. Shaders that observe the raw
ID must leave it clear. Side effects always keep their original draw.

Within an interval of validated indexed packets with one geometry, one
instance each, identical batchable flags and zero depth, adjacent state keys
suffice for batching. VRX tries a frame-wide proof first. Mixed frames can
prove eligibility per phase or per logical interval when cuts are present.
A failed proof uses full packet comparisons. Effects stay isolated and no
batch crosses an interval end. All proofs expire at recompilation.

The optimized compiler combines two or more adjacent permitted inputs within
one interval when pipeline, material, geometry (including both full ranges),
layout and shader semantics agree. It preserves packet and local instance
order. A singleton stays direct. The SDL backend defaults to the full uint32
instance-count domain. A smaller positive `max_instances_per_draw` can be set
before begin. The compiler splits permitted work at that limit, including
within one input when necessary. Both modes reject oversized indivisible
draws. Reference mode never combines inputs.

Material indices identify immutable sets of texture and sampler pairs.
Supply the material table before compilation. Changing a material binds
only changed contiguous slot runs. Matching matrix uniforms and full buffer
bindings persist across draws and phase boundaries. A new physical pass,
pipeline or shader layout invalidates all cached bindings. SDL validates
the resulting state, ranges and coverage independently before unmapping.

## Performance boundaries

Public API Doxygen comments label three execution phases. **Hot path** functions
run while individual producers record a frame and must remain allocation-free.
Recording checks each full identity against a dense table of live handles
and marks a shared bit on first use of a static slot. Release clears the live
identity immediately. A pinned allocation keeps its original identity until
submission or cancellation. The encoder writes the typed payload directly
into the worker arena after successful checks. Full range checks, sorting
and GPU work stay at frame boundaries.
**Frame-boundary hot path** functions run once per frame after producers join or
when the backend rotates slots. **Setup and teardown paths** allocate or release
reusable resources and are never part of steady-state recording. Frame begin and compilation grow
reusable declaration, scheduling and command storage on new peaks.

For standalone use, initialize a `vrx_transforms_t` with an initialized ring,
begin each frame with `vrx_transforms_begin`, and release it with
`vrx_transforms_fini` followed by `vrx_gring_allocator_fini`. Do not
reset the ring independently.
Standalone allocation tests can use a ring without a backend. All draw
compilation, including array-only work, needs a registry and its active ring
so the compiler can check identities and bounds.
The registry records one byte per possible 64-byte matrix slot. Begin/reset,
validation, and finalization must not race with allocations or writes.

Each indexed pipeline declares two vertex storage buffers and a 4-byte
vertex uniform. Array pipelines accept a model matrix at vertex uniform slot 0.
Material samplers start at fragment slot 0 and must match the pipeline.

## Ordering and reference execution

Declare 1–256 passes in execution order with distinct IDs 0–255. Each
declares one frame color target (swapchain or borrowed offscreen), load
(clear, preserve or discard), store (store or discard) and RGBA clear value.
Preservation requires a preceding stored result. Each logical pass currently
opens one physical pass, even with no draws. Phases share that pass.
Phase numbers are zero-based within a pass, with up to 65,536 phases per
frame. Pipeline and material indices must fit 16 bits and name valid table
entries at submission. Invalid IDs fail instead of truncating.

Supply a unique unsigned 32-bit logical sequence per phase, independent of
thread selection and completion. Depth is unsigned 32-bit, increasing away
from the camera. The compiler rejects duplicate sequences and breaks all
ties by sequence. Reordering requires a declared policy.

| Phase | Order within each interval |
|---|---|
| `VRX_PHASE_STRICT` (zero) | Logical sequence, including UI painter order |
| `VRX_PHASE_FRONT_TO_BACK` | Increasing depth |
| `VRX_PHASE_BACK_TO_FRONT` | Decreasing depth across all pipelines and materials for conventional alpha |
| `VRX_PHASE_OPAQUE` | Pipeline then material then increasing depth |
| `VRX_PHASE_UNORDERED` | Any order permitted, currently groups pipeline and material |

The compiler gathers sequence and binding keys in worker order. It counts
phases during that walk and validates the original references before any
scatter. Strictly increasing IDs already prove uniqueness. For a dense
range (including a common power-of-two stride), each ID must claim a
distinct slot. Other inputs use stable radix and adjacent duplicate checks.
An interval always starts in logical order, even if its first packet moves
during state or depth sorting. These choices do not change the required order.

Set `VRX_BOUNDARY_BEFORE` to begin an independent interval at that logical
sequence. Mark observable draw effects with `VRX_SIDE_EFFECT`. Such draws
stay at their logical positions and execute individually. Sorting and
batching cannot cross these boundaries. These declarations constrain CPU
ordering only and introduce no GPU memory barrier.

Pass `VRX_COMPILE_OPTIMIZED` or `VRX_COMPILE_REFERENCE` to
`vrx_frame_compile`. Both use the same phase scheduler. Reference emits individual
draws (subject to the same device limit) and one copy per element in
reservation order. Within the pre-render interval, optimized compilation
groups partitioned writes by destination with stable reservation order
inside each buffer. Shared staging keeps reservation order.
It joins only forward-contiguous, four-byte-aligned source and destination
ranges with identical resource identities. It never reverses writes within a buffer or bridges
a gap, overlap or pass boundary. The backend checks each physical copy
against whole requests in the frozen order. Instance validation
uses the original generated request indices in both modes.
The baseline also executes individual logical writes in a CPU reference
and checks their destination bytes against the replayed transfers. Never
reuse a compiled list after recompiling. Benchmark each mode from fresh inputs.

## Measurements

Read `list.stats` after a successful compile. Counts describe the T2 plan,
even if presentation is skipped. Batches count runs combining multiple
draws. Changes count emitted bindings, including rebinds and storage slots.
Each slice requests one logical copy, including each element of a block
and each generated instance table. Useful bytes exclude padding and gaps. Transferred
bytes sum physical uploads including initialized tails. Peak bytes
cover occupied T1 packets, compiler references and scratch, phase ranges,
staging high water per active partition, upload records, any frozen
order indices, useful ranges, transform coverage, phase
plans, batch records, physical copy plans and T2 bytes. They exclude unused capacity, setup descriptors, stack,
allocator overhead and driver memory. `t1_bytes` includes each packet header
and its payload. Compile time includes gathering, phase partitioning, local
ordering (including key generation), validation, batching and encoding.
The ten stage counters are exclusive elapsed nanoseconds within `compile_ns`.
Parallel stage times include dispatch and join. They measure wall time.
Ordering includes local compatibility proofs. Allocation stays serial.
The harness checks the sum against compilation and the outer `serial_ns` on
every trial. `other_ns` is the remainder of that serial interval, including
sealing, indexing useful ranges, bookkeeping and timer overhead. Stage
medians taken independently need not sum to the median trial.

| Counter | Timed work |
|---|---|
| `gather_ns`, `partition_ns`, `sort_ns` | Gather references, state keys, layout facts and phase counts, then assign spans and order locally. Sorting includes uniqueness checks |
| `resolve_ns`, `validate_ns` | Snapshot pinned buffer descriptors and device capabilities, then check draw ranges, layouts and counts in worker order before phase partitioning |
| `batch_ns`, `allocate_ns`, `instance_ns` | Form phase plans, assign generated storage, then fill records |
| `copy_ns`, `emit_ns` | Freeze and plan physical copies, then encode all commands including material slot changes, any sizing, prefix sums, reservation, dispatch and joins |

The CSV divides total packet and command bytes by input draws, emitted draws
and combined batches separately. A zero denominator yields `NA`. The latter
two ratios differ when the frame includes individual draws. Sampler changes
count texture/sampler pairs written, including each slot in a range.

For benchmark builds only, `VRX_BENCH_NO_COMPILER_TIMERS` compiles out
the compiler clock reads. The ten stage durations and `compile_ns` stay
zero in the struct and are unavailable (`NA`, including the derived
remainder) in the CSV. Command accounting, backend and harness clocks,
outer serial and CPU intervals and replay checks remain active in both
builds. Normal builds retain all measurements.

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

Encoder calls copy the typed payload and fail on exhaustion, invalid
metadata, stale identities or a sealed generation. Do not mutate VRX storage.

## Tests

From the repository root, with SDL3 development files and pkg-config installed,
run the recording, compiler, phase planning, backend dispatch, resource lifetime, upload, coalescing
and baseline suites together. The demo and resource tests consume public headers.
Tests inspecting command bytes include the private T2 contract directly.
`tests/vrx_test_gpu.c` supplies SDL allocation and fence operations. The
private coalescing unit test also supplies overlapping write sequences
that linear reservations cannot produce. The runner links
`vendor/vrx/src/*.c`, `vendor/vrx/src/recording/*.c`, `vendor/vrx/src/resources/*.c`,
`vendor/vrx/src/compiler/*.c` and `vendor/vrx/src/backend/sdlgpu/*.c`.
The script builds them with GNU C11, `-O2 -Wall -Wextra -Werror` and pthreads.

```sh
bash tests/vrx_baseline.sh > /tmp/vrx-before.csv
# Repeat after the change on the same machine and build configuration.
bash tests/vrx_baseline.sh > /tmp/vrx-after.csv
diff -u /tmp/vrx-before.csv /tmp/vrx-after.csv
```

Compare rows by scene, worker count and mode. Each row reports the trial
with median CPU time among five measured frames after one warm-up. The two-draw
pair cases use 101 trials to measure the smallest possible merge. CPU
time includes backend and frame begin, recording and worker creation/join.
Independent replay checks and cancellation are outside the timed interval.
Single-worker cases run inline. The runner compares expanded
instances, geometry, state, ordering and uploaded bytes against explicit
expected results. Random materials use fixed inputs. Raw timings vary
between runs. A correctness mismatch fails the run. Compare the
original CPU snapshot in `docs/vrx-baseline.csv` with the registry results
in `docs/vrx-milestone-2.csv`, the upload results in `docs/vrx-milestone-3.csv`
phase ordering in `docs/vrx-milestone-4.csv` and phase planning in
`docs/vrx-milestone-5.csv`.
The mixed workload checks 8 MiB of vertices, 2 MiB of indices and 6 MiB
of storage against three independent destination ranges. The uploads,
fragmented and interleaved cases each replay 8,192 five-byte writes,
checking initialized tails and untouched destination gaps.

For persistent-worker comparisons run twice and keep both CSVs. The
summary script uses Python 3.10 or later.

```sh
bash tests/vrx_baseline.sh --extended > /tmp/vrx-run-1.csv
bash tests/vrx_baseline.sh --extended > /tmp/vrx-run-2.csv
python3 tests/vrx_percentiles.py /tmp/vrx-run-{1,2}.csv
```

Extended mode runs 1, 2, 4 and 8 persistent threads, even in the one-worker
case. It retains 101 timed observations per group after one warm-up.
`startup_ns` repeats the group's single creation-to-ready duration outside
the frame interval. `record_ns` measures the longest worker draw loop including
matrix writes. For draw-free cases it covers the inline producer.
`sync_ns` is dispatch through completion minus that longest loop, including
wake-up skew and timer overhead. In the default series it also includes
thread creation and joins for multi-worker scenes. `serial_ns` measures the
whole ordering and compile call, including dispatched jobs in parallel runs. Frame setup and the bulk transform
reservation remain in `cpu_ns`. See the benchmark history in `docs/benchmarks.md`
for workload definitions, historical boundaries and tail measurements.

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

### Milestone 6 controls

Use fresh output directories to retain each experiment. Run on an idle
machine and keep the same compiler, driver and workload definitions.

```sh
bash tests/vrx_baseline.sh --controls /tmp/vrx-cpu
bash tests/vrx_baseline.sh --gpu-controls /tmp/vrx-gpu
# Recheck saved CPU pairs and regenerate the summary on stdout.
python3 tests/vrx_percentiles.py --paired /tmp/vrx-cpu/{on-1,off-1,on-2,off-2}.csv
```

Both commands write `percentiles.csv` in the specified directory. GPU
samples are in `samples.csv` and CPU trials in the four files above.
These focused commands run separately from the eight CPU suites.

The CPU runner alternates normal and compiler-clock-free binaries twice
with the same inputs, flags and independent oracle. The CSV identifies
the compiler timers as `on` or `off`. Each run covers the original extended
groups, unique geometry and random materials at all four worker counts,
and sorted, empty and one-draw cases at one worker. Sorted uses one
worker to keep the gathered sequence sorted. Empty skips dispatch.
The summary checks sample IDs, timing bounds and matching counts and
footprints across all trials and builds. Use outer serial deltas to
estimate probe cost and normal builds to rank stages. Retain both runs.

The GPU controls use the same test-only Vulkan layer and demo shaders
with an offscreen target. They compare reference and optimized readbacks
before measuring optimized command buffers. Each run includes a clear
with no copy, 1, 4, 16, 32 and 64 MiB uploads, the three small-write
patterns and 4,096 unique, batched and four-phase inputs. Keep GPU
command-buffer times separate from CPU begin-through-submit times.
See [benchmark history](../../docs/benchmarks/controls.md#milestone-6a-controls)
for sampling, hardware access and interpretation.

### Flecs extraction experiments

[The 6H app](../../apps/flecs_demo1/README.md) uses public frame, executor
and SDL APIs. It owns the ECS world and entity-to-slot mapping. A grouped
input uses logical sequence plus local ID only for consecutive application
slots. VRX still exposes both original fields. CPU caches do not extend
the lifetime of a frame reservation. The library and demo1 require no Flecs.

### Integrated regression evaluation

Use the [6G.6 reproduction sequence](../../docs/benchmarks/integrated.md#method-and-reproduction)
to collect the paired controls. The [unique comparison](../../tests/vrx_unique.sh)
builds the archived pre-replay revision and the working tree separately,
then compares persistent CPU observations in ABBA order. The
[regression checker](../../tests/vrx_regression.py) compares stage distributions
only after matching physical work against the archived scaling and upload runs.

### GPU scaling

Run the offscreen scaling series with the same Linux requirements as the
GPU controls, plus Bake, glslc and GNU linker wrapping.

```sh
bash tests/vrx_baseline.sh --gpu-scaling /tmp/vrx-scaling
```

Use one inline encoder and compiler, one opaque pass and three fenced slots.
Keep preparation of dynamic geometry and transforms separate from the
packet recording loop. Time the entire compile call, backend validation,
SDL replay, fence-returning submission and slot reuse wait separately.
The CPU frame interval includes all of these plus setup and accounting.
The test borrows the submitted fence for observation only. The backend
owns all retirement and release operations.

In latency mode measure begin through the current submission's fence wait,
including that final wait. In throughput mode run continuously, measuring
both submission intervals and time between consecutive Vulkan bottom
timestamps after warm-up. Use the latter for completed frames per second.
This includes idle gaps. Keep it separate from per-buffer GPU execution.
Only Vulkan timestamps measure device time. Count native indexed draws,
instances and copy regions independently of the compiler. Reject missing
pairs, inconsistent counts and overlapping CPU stages. Verify centers and
full reference images outside the timed windows. See the [scaling results](../../docs/benchmarks/scaling.md#milestone-6g1-gpu-scaling-and-measurement-boundaries).

### Upload experiments

The fixed-count series requests separate, equal-sized storage writes with
reference compilation to hold the physical copy count constant. The clear
pass stays identical at zero copies. Count actual Vulkan buffer regions
and transferred bytes independently of T2. Run the small-write and mixed
scenes in optimized mode after checking reference replay. Mixed frames use
dynamic vertices, 16-bit indices, matrices and generated instance records.
GPU downloads and sentinel initialization are outside measured frames.

Both builds measure the producer. GNU linker probes in the timing build
measure backend validation, replay, submission and the slot fence wait. Compilation includes copy planning. CPU begin through submit
includes waiting for earlier work. Never add device time to CPU time.

Run from the repository root with the same Vulkan and display requirements
as the GPU controls. Select fresh directories for each run.

```sh
bash tests/vrx_baseline.sh --uploads /tmp/vrx-direct
for variant in shared bulk grouped repack conditional; do
    VRX_UPLOAD_EXPERIMENT="$variant" bash tests/vrx_baseline.sh --uploads "/tmp/vrx-$variant"
done
bash tests/vrx_baseline.sh --upload-workers > /tmp/vrx-workers-1.csv
bash tests/vrx_baseline.sh --upload-workers > /tmp/vrx-workers-2.csv
python3 -B tests/vrx_upload_samples.py /tmp/vrx-workers-{1,2}.csv
```

Each GPU directory contains `samples.csv` and `percentiles.csv`. Runs 1 and
3 disable the backend probes. Runs 2 and 4 enable them. The default tests
destination partitions. `bulk` reserves equal small writes by destination.
`shared` keeps a single cursor. `grouped` changes the producer grouping.
`repack` and `conditional` measure experimental post-join placement in
unused staging space, including its CPU cost and scratch. These last two
are single-compile benchmark policies only. The worker tests use SDL doubles,
persistent threads, compiler clocks disabled and thread-local spin counters.
See the [6B comparison](../../docs/benchmarks/allocation.md#milestone-6b-upload-allocation-and-fragmentation)
for the budgets, sampling rules and decisions.

### Upload strategies and staging budgets

```sh
bash tests/vrx_baseline.sh --gpu-staging /tmp/vrx-staging
```

This Bake experiment uses the scaling runner's device, image and fence
contracts. A dedicated Vulkan timestamp pair brackets the pre-render
buffer transfer interval. The whole-buffer pair measures a different
interval. Do not infer copy time from a fence or subtract a clear.
No-copy frames have no measured transfer duration or bandwidth.
The first geometry upload is setup work. Keep imported buffers alive
through backend finalization. Readback checks run outside timing.

Budget and post-join placement experiments are private to the test.
They use known producer counts, immutable destination budgets and a
single compilation per generation. Compare equal-capacity source layouts
only before reservations, after slot retirement. Count a rejected
partition plan separately even if the frame completes with shared staging.
The runner writes `samples.csv.gz`, `percentiles.csv` and `setup.csv`.
See [upload measurements and limits](../../docs/benchmarks/staging.md#milestone-6g2-upload-strategies-and-staging-budgets).

### Validation and recording experiments

On a joined frame, compare three permutations of the same packet pointers.
Only the order of visiting packets changes. Use separate runs for shared and
distinct slices of the same two registrations. Measure recording on persistent
workers with compiler clocks disabled. Separate packet traffic, identity
checks and shared pin publication from matrix filling and compilation.
Timing never changes which draws the production encoder accepts.

```sh
bash tests/vrx_baseline.sh --efficiency /tmp/vrx-efficiency
python3 -B tests/vrx_efficiency.py /tmp/vrx-efficiency/{traversal,record}-{1,2}.csv
```

The runner saves two runs and `percentiles.csv`. Each group discards one
warm-up and keeps 101 samples. Traversal rotates sequential, shuffled and
material-sorted views of one immutable stream. Recording rotates raw writes
to test storage, frame identity checks, static checks with pinning and the
full indexed encoder on 1, 2, 4 and 8 persistent workers. Each kernel reports
the longest worker loop and dispatch through completion. These separate
measurements do not add up to encoder time. Use `--controls` for end-to-end
comparisons including matrix writes, compilation and the independent replay
check outside timing. See the [6C results](../../docs/benchmarks/validation.md#milestone-6c-validation-and-recording-efficiency).

### Ordering experiments

The ordering harness varies logical ID spacing, worker order, phase count
and opaque state independently. Every strategy must validate sequentially,
check uniqueness across the whole phase and preserve logical ties within
every interval. Geometry may refine batch compatibility only after the
declared ordering constraints have been satisfied. Frame-local sequence
numbers carry no persistent object identity. Measure any extra identity or
bin maintenance in the experiment that needs it.

Compare complete compile calls on identical inputs. Include scratch
initialization, metadata, batching, table writes and command emission.
Check expanded instance records against an independently sorted sequence
outside timing. Compare standard T2 streams byte for byte between builds.

```sh
bash tests/vrx_baseline.sh --ordering > /tmp/ordering.csv
python3 -B tests/vrx_ordering.py /tmp/ordering.csv
bash tests/vrx_baseline.sh --overdraw /tmp/vrx-depth
```

The CPU matrix uses four arenas, 100,000 indexed inputs and one or four
opaque phases. Each group checks reference replay, warms one optimized
frame and saves 101 optimized calls. Pass multiple files to the summary
to check matching commands and footprints. For the standard byte comparison,
capture `list.buffer[0..head)` at trial zero before cancellation, using the
same process and scene order for both builds.

The depth probe requires SDL 3.4 or newer with Vulkan options, precise
occlusion queries and GNU linker wrapping. It attaches a depth target only
to the test pass and demo pipelines. Each run compares state-first ordering
with eight declared depth bands, verifies identical offscreen images and
divides actual passing samples by covered pixels. See the [6D measurements](../../docs/benchmarks/ordering.md#milestone-6d-gathering-sorting-and-opaque-binning).

### Allocation and emission experiments

The emission series compares full compile calls on a sealed recording.
It measures elapsed wall time and process CPU across all persistent threads.
Keep process clock reads outside the wall interval. Compare normal builds
with compiler and dispatch timers disabled. Include all binding decisions,
sizing, reservation, table metadata, writer synchronization and pass changes
inside compilation. Compare both T2 and staging bytes after timing.
The [benchmark history](../../docs/benchmarks/emission.md#milestone-6f-allocation-planning-and-t2-emission) records the variants.

```sh
bash tests/vrx_baseline.sh --emission /tmp/vrx-emission
python3 -B tests/vrx_parallel.py /tmp/vrx-emission/emission-{on,off}.csv.gz
```

The runner rotates inline compilation (`serial`), automatic earlier stages
with inline emission (`front`), the same earlier stages with forced parallel
emission for two or more draws (`forced`), and the public policy (`auto`).
It tests 2, 4 and 8 persistent workers. Each group discards one warm-up and
saves 101 trials. `cpu_ns` retains the historical outer compile wall interval.
`process_ns` uses the process CPU clock around that interval. `assembly_ns`
sums allocation, instance generation and emission in each trial. Copy planning
is separate. `sizing_ns` and `writing_ns` measure the two dispatch barriers
including worker execution inside `emit_ns`. They are zero without those jobs.
The off build disables compiler and pool timers. The summary marks disabled
intervals unavailable. `capacity_B` includes unused list space retained from
reference warm-up. `peak_B` counts only occupied bytes as above.

### Parallel experiments

```sh
bash tests/vrx_baseline.sh --controls /tmp/vrx-serial
bash tests/vrx_baseline.sh --parallel-controls /tmp/vrx-workers
python3 -B tests/vrx_percentiles.py --paired /tmp/vrx-{serial,workers}/{on-1,off-1,on-2,off-2}.csv
bash tests/vrx_baseline.sh --parallel /tmp/vrx-jobs
python3 -B tests/vrx_parallel.py /tmp/vrx-jobs/{mix,spread,scale,sweep}.csv
```

The paired CPU controls reuse the persistent recording pool for compilation
when requested. The historical `serial_ns` column still covers the outer call.
The separate jobs runner rotates strategies on one sealed recording and
reports compile-only `cpu_ns` including selection. It poisons generated bytes
before each call and checks the full staging and T2 images against serial
output after timing. Its serial and reference warm-ups check independent
logical order, records and bindings. The ordinary planning suite additionally
delays workers and forces failures. See the [6E results](../../docs/benchmarks/parallelism.md#milestone-6e-parallel-phase-compilation)
for the workload definitions, overhead accounting and tails.

### Backend replay measurements

Run `bash tests/vrx_baseline.sh --gpu-replay /tmp/replay` with the staging
benchmark prerequisites. The direct SDL comparison replaces only recording
after full validation. Both paths use the same frame slot, uploads, submit
and fence ownership. Strict single-instance draws keep the state sweep
unbatched. Pipeline changes invalidate all bindings. The separate
`VRX_BENCH_VALIDATION` build clocks successful commands including decoding,
grouping uniform pushes with bindings and pass boundaries separately from
uploads. Ordinary builds omit the inner probes.

Run `VRX_REPLAY_AUDIT=1 bash tests/vrx_baseline.sh --gpu-replay /tmp/bindings`
separately to compare Vulkan pipeline, descriptor set, vertex and index
bindings. Exclude these instrumented frames from timing comparisons.

### Scheduling under contention

Run the Linux experiments from the repository root with a Flecs checkout
at `../flecs` or set `FLECS_DIR` to its root. Only the standalone simulation
links Flecs. The GPU series needs the same prerequisites as GPU scaling.

```sh
bash tests/vrx_baseline.sh --scheduling /tmp/scheduling
bash tests/vrx_baseline.sh --gpu-scheduling /tmp/gpu-scheduling
```

Compare sealed compile calls separately from continuous offscreen frames.
Run each series alone and with an independent eight-thread Flecs process
updating velocity, position and a matrix for 100k entities every tick.
Keep simulation data out of rendering. Use the same reference checks with
and without contention. The compiler experiment includes executor delays
and emission policy estimation in wall time. Report process CPU separately
from elapsed time and exclude the simulation process from compiler CPU.
Set VRX_INTEGRATED=1 for the alternating 16,384-packet four-worker
crossover or the inline and 2/4/8-worker GPU comparison. Bracket busy GPU
runs with standalone windows calibrated from idle and busy elapsed time.
The public dispatch policy remains unchanged. See the
[scheduling results](../../docs/benchmarks/contention.md#milestone-6g3b-parallel-scheduling-and-flecs-contention).

### Mixed scenes and rendering policies

Run the Linux GPU experiments on the same physical device as the replay
and depth controls. Use fresh output directories.

```sh
bash tests/vrx_baseline.sh --gpu-policies /tmp/policies
bash tests/vrx_baseline.sh --depth-policies /tmp/depth
```

Cross both size orders with all four cyclic binding rotations. In strict unique
grids, change only direct SDL recording. Keep the three packed uploads,
uniform per draw, T1, compilation, validation and fence ownership. With a
fixed vertex or index binding at the slot's first mesh, select the mesh by
base vertex or first index respectively. This experiment assumes packed
equal strides and a shader that does not observe the vertex ID. VRX still
binds the declared slices and uses zero draw offsets. Check native binding
counts and effective addresses in separate untimed processes.

For mixed frames compare ordinary VRX with full compatibility checks after
the same ordering and proof work. A third arm (frame) skips local proofs
during ordering and retains the frame proof. Keep batching enabled throughout. Verify
expanded matrix order, interval boundaries, eligibility, native counts and
offscreen output against individual reference draws. Keep compiler stage
times inside the full frame interval. See the [policy measurements](../../docs/benchmarks/policies.md#milestone-6g4-mixed-scenes-and-rendering-policies).

The depth series repeats the eight-band comparison at three resolutions
with the demo fragment shader and a dependent arithmetic workload. Compare
images within each resolution and shader. Use precise occlusion queries to count
depth-passing samples. These attachments and shader variants belong only
to the benchmark.

### Resource lifetime and memory stress

Set VRX_INTEGRATED=1 to repeat the identical 100k peak block eight
times in each process instead of varying size.

Run `bash tests/vrx_baseline.sh --gpu-memory /tmp/vrx-memory` on Linux
with the replay prerequisites and Vulkan EXT_memory_budget. The probe
samples after submission and after device idle with the backend alive.
Each slot retains its full staging allocation. Count occupied partition
spans separately from the exclusive high offset and from capacity. Last
writes describe demand, even when completed slots have no live payload.

The SDL backend disables cycling on both transfer mapping and destination
uploads. A slot fence protects the whole transfer object and the matching
ranges of three shared GPU buffers. Cycling a destination could replace
the backing store for every slot and discard earlier partial writes.
Registry pins protect persistent allocations independently. See the
[frame and buffer lifecycles](../../docs/architecture.md#current-frame-lifecycle).

The [memory report](../../docs/benchmarks/memory.md) describes the
`samples.csv.gz`, `teardown.csv`, `cycling.csv` and `churn.csv` outputs.
The ordinary resource suite also checks delayed recompilation and slot
retirement with SDL doubles. Only the measurement build inspects private
worker sizes.
