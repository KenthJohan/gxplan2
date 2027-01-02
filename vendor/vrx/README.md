# VRX renderer and backend contracts

One [Bake project](project.json) builds `libvrx.a` with two modules.
[Work](WORK.md) compiles finite programs against caller-supplied storage and
capabilities. Rendering compiles typed packets for SDL GPU and Vulkan.
Include `<vrx/vrx_work.h>` for Work alone or `<vrx.h>` for both interfaces.

[Recording](src/rendering/recording/declarations.c) joins worker inputs.
[Render constraints](src/rendering/constraints/projection.c) supply facts
to Work's [graph driver](src/work/graph/compile.h) and stage its results.
The [compiler](src/rendering/compiler/lower.c) lowers the accepted schedule
and uses Work's [fixed-order grouping](src/work/scheduling/prefix.h).
Rendering never includes the portable compiler's private headers.

[Graph rules](#dependencies-and-liveness) · [Reusable plans](#reusable-execution-plans) ·
[Draw contract](#draw-contract) · [Measurements](#measurements) ·
[Tests](#tests)

## Backend selection and capabilities

Include `<vrx.h>` for portable recording, compilation, resources and frame
execution. Include `<vrx/vrx_sdlgpu.h>` at SDL setup and import sites.
The backend factory selects the device independently of compile mode,
encoder count and executor. Use `<vrx/vrx_vulkan.h>` for native Vulkan. There is no implicit backend substitution.

| Contract | Owner |
|---|---|
| Frame, T2 storage, compiler settings and managed registrations | Shared renderer |
| Staging slots, validation, pin transfer, cancellation and retirement | Shared backend lifecycle for managed and explicit callers |
| Device, presentation, mapping, initialization copies, native bindings, replay and completion proof | Selected backend, subject to borrowing rules below |

Every backend must provide array and indexed draws, U16 and U32 indices,
both record layouts, the declared attachment operations, three independently
reusable slots and the requested target. Query `vrx_renderer_capabilities`
or `vrx_backend_capabilities` for supported target types and the hardware
or API instance ceiling. Zero managed draw limit selects that ceiling.
An explicit limit must be positive and cannot exceed it. Unsupported targets
or limits fail at setup or explicit begin before mapping. The backend reports
the unsupported capability through its error channel (`SDL_GetError()` for
both backends). An indivisible oversized draw fails compilation. No mode or worker
setting relaxes these checks.

The backend borrows explicit pipeline and material tables. Set
`*vrx_sdlgpu_views(&backend)` or `*vrx_vulkan_views(&backend)` before begin. Keep views immutable through
submission and native objects alive through completion. Compact indices are
local to those tables or to pinned managed registrations. A material slot
matches only when both texture and sampler identities match. Native caches
must include layout and resource lifetime, never just a reusable index.

## Native Vulkan

Use `vrx_vulkan_create` with a resizable `SDL_WINDOW_VULKAN` window or a
positive offscreen extent. With no window VRX creates an RGBA8 UNORM image
with color attachment and transfer source usage. A supplied image/view pair
borrows the same format, extent and usage on a supplied device. Each rendered frame
discards prior contents and ends in transfer source layout. Serialize outside
access on the same queue and finish external work before destruction.
`vrx_vulkan_context` exposes borrowed device handles and the offscreen target.
Window targets use FIFO, one graphics/present queue and a stable format.
Frames without a live use of the frame color skip acquisition and presentation,
including graphs rendering only transient images. When frame color is required,
a minimized window, zero drawable size or out-of-date acquisition skips that target.
Resize or suboptimal presentation schedules recreation. A failed
present after submission retains all submitted bindings. Present semaphores belong to images,
acquire semaphores to window and frame slot pairs. Recreation and finalization drain the queue.
If an acquired image cannot be submitted, teardown consumes its semaphore
before draining. Retry failed teardown with the same renderer.

New devices require Vulkan 1.3 with dynamic rendering. Set `debug` to request
Khronos validation. Offscreen callers can lend a device with this feature
enabled and queue zero of its graphics family. The caller owns validation
on borrowed devices. Keep the device, imported buffers, sampled views and
samplers alive through completion. Host buffers use coherent mapped memory.
Prefer cached host memory for transfer sources because submission validation
reads the mapped instance records before replay.
The entire three-slot storage buffer must fit maxStorageBufferRange.

The [owned device](src/rendering/backend/vulkan/device.c) does not enable
`VK_EXT_device_generated_commands`. [Compatible indexed runs](#compatible-indexed-runs)
use ordinary indirect commands. They keep pipeline and geometry bindings
fixed within a run. The [generated-command controls](../../benchmarks/vrx/gpu/generated/README.md#103-verify-execution)
create separate devices and pipelines. The [support and execution probes](../../benchmarks/vrx/gpu/generated/README.md)
grant no additional capability to VRX on owned or borrowed devices.

Public factories use regular staging for all writes. [Private placement tests](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#native-placement)
require mirrored partitions. They vary producer and generated-record routes
independently. The planner keeps CPU-read inputs and generated records
in regular staging through validation. It permits local staging or direct
coherent stores only for write-only producers. The [uncached read controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/placement.md#where-the-bytes-go)
bypass this choice for generated records. Bulk routes copy validated data
afterwards. Only whole-frame bulk staging also repacks geometry. Local
staging needs another full mapping per slot. Unsupported memory types or
an insufficient three-slot budget fail setup.

Opening a frame resolves the writer base of each producer arena once
for that slot. Reservations address the arena relative to its logical
source origin, which is zero for a shared mapping.

Offsets in T2 describe the logical transfer ranges. Replay splits a range
where its physical source changes. Already written destinations require
no device copy. Host copies cover only validated ranges, including owned
tail words. Host writes finish before queue submission. No CPU access to
that slot resumes until completion. Cancellation abandons the current
contents and publishes no work. Each new generation must initialize its
own referenced ranges. Track direct bytes and additional host copies
separately from T2 totals and native transfer commands.

Register triangle-list pipelines with `vrx_vulkan_pipeline` using SPIR-V
entry point main, one vertex binding, and the same shader interfaces as SDL.
Set 0 bindings 0 and 1 address the two indexed storage tables. Set 1 binding
0 is a dynamic vertex uniform. Set 2 has one combined image sampler per
fragment slot starting at binding 0 (up to 16). Supply shader-readable
images in `VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL`. The application matches shader
interfaces to its declarations. Submission checks stride, draw kind and
sampler count before unmapping. Material registration copies the pairs.
Each slot owns its uniform storage and descriptor sets until its fence signals.
Descriptor reuse is confined to a single immutable submission.

For explicit use, `vrx_vulkan_init` takes the same target and device settings,
explicit limits and an optional draw ceiling. The caller owns frame, compiler
settings and T2. Use `vrx_vulkan_build_pipeline` for the borrowed table and
destroy those pipelines with vkDestroyPipeline after completion and before
destroying their device. Borrow a device when retaining assets past backend
teardown. Use `vrx_vulkan_backend_import_buffer` or `vrx_vulkan_import_buffer`
for already initialized, graphics-readable buffers.

## Public API migration

Rebuild every caller against the new headers. The C symbol
`vrx_frame_compile` now requires a fourth argument, including in linker
probes and function pointers. Old objects can link with the wrong signature.

| Previous API | Replacement |
|---|---|
| `vrx_plan_acquire` | `vrx_plan_frame_acquire` retains one choice. Pair it with `vrx_plan_frame_release`. Keep `vrx_plan_release` for the revision owner. |
| `vrx_graph_begin`, `vrx_plan_begin` | Check `vrx_renderer_begin_graph` or `vrx_renderer_begin_plan` for success, then call `vrx_renderer_encoder` with the worker index. |
| `vrx_graph_present(e, color)` | Record `vrx_graph_root(e, VRX_ROOT_PRESENT, color)`, join and call `vrx_renderer_end(r)`. Cancel on recording failure. See [graph compilation](#graph-compilation). |
| `vrx_graph_cancel(e)` | Join producers and call `vrx_renderer_cancel(r)` on the owner. |
| Three-argument `vrx_frame_compile`, `vrx_frame_compile_parallel` | Pass a fourth argument to `vrx_frame_compile`, either `NULL` or a borrowed executor. |
| `vrx_t2cmd_list_init`, `vrx_t2cmd_list_clear`, `vrx_t2cmd_list_free` | Start with `vrx_t2cmd_list_t list = {0}`. Each compile resets the list and reuses capacity. `vrx_t2cmd_list_fini(&list)` releases storage and clears the object. |

## Managed renderer

Both renderers own the recording arenas, command list, registry, mappings and
fences. For SDL GPU, pass a window to `vrx_sdlgpu_create`. A null device
selects a new SDL device (default SPIR-V) and claims the window. A supplied
device requires an already claimed window. VRX releases the claim and destroys
the device only in the first case, including on partial initialization.
Keep each window alive until successful target release or renderer destruction. Keep borrowed devices and offscreen targets alive through successful
`vrx_renderer_destroy`. Join workers first. Destruction cancels open work,
waits for submissions and frees remaining registrations. A failed wait retains
the renderer for another destroy attempt. Never use an encoder after destruction.

Zero fields select defaults independently. Each of three slots has 2 MiB staging,
512 KiB vertex, 256 KiB index, 1280 KiB storage and 8192 logical uploads.
One worker has 4096 packets and 512 KiB of payload. Override `renderer.limits` and
`renderer.encoders` to fit the workload. Compiler scratch and T2 grow to peak demand.
There are 29 persistent buffer slots and 256 each for pipelines and materials.
Check all results. SDL errors describe setup, allocation and frame failures.
An encoder rejects stale bindings, invalid metadata and exhausted packet or
payload capacity without consuming a packet. Call `vrx_encoder_error()` on
the recording thread for the reason.

Use `vrx_renderer_buffer` between frames for persistent GPU storage. Optional
initial data spans exactly the descriptor size. VRX zero-pads the final transfer
word, submits a setup copy and waits before publishing the handle. Only the
original length is drawable. A failed wait or unfenced submission retains
storage for teardown and blocks further frames. Native imports remain borrowed.
Use `vrx_sdlgpu_pipeline` with SDL create info and `vrx_sdlgpu_import_buffer` for borrowed buffers.
`vrx_sdlgpu_material` copies
the binding array, borrowing textures and samplers. Keep all borrowed native
objects alive through completion, including after unregistering their handles.
Serialize registration and release with workers and frame operations.

```c
vrx_renderer_t *r = vrx_sdlgpu_create(&(vrx_sdlgpu_desc_t){.window = window});
if (!r)
    return false;
/* Set up geometry, pipeline and material once. Destroy r on exit. */
if (!vrx_renderer_begin(r, &desc))
    return false;
vrx_encoder_t worker = vrx_renderer_encoder(r, 0);
vrx_render_draw_t draw = {.pipeline = pipeline, .material = material};
if (!vrx_render_array(worker, draw, &particles)) {
    vrx_renderer_cancel(r);
    return false;
}
return vrx_renderer_end(r);
```

Begin acquires a slot and copies the explicit schedule or opens worker-local
graph arenas. Invalid begin declarations cancel the new mapping. Reserve arrays with `vrx_renderer_alloc`. Join producers before end or cancel. End runs
`vrx_renderer_compile` then `vrx_renderer_submit` and cancels any remaining
mapping on failure. Calling those steps separately permits retry of sealed
inputs and inspection of compilation statistics. Both use the configured
mode and optional synchronous executor. Read `vrx_renderer_stats` after success.
The explicit low-level API below also supports caller-owned recording and T2
storage, borrowed immutable binding tables and a native target. Its raw
indices cannot be used with managed encoders.

### Recording across windows

Open a windowed renderer and obtain its first handle with
`vrx_renderer_default_target`. Between frames, register further windows using
`vrx_sdlgpu_register_window` or `vrx_vulkan_register_window`. Each renderer
reserves one slot for its original window and has 15 more slots. SDL claims each additional
window, even on a borrowed device. Vulkan requires a compatible presentation
queue. Windows must share the original swapchain format. Keep SDL swapchain
parameters fixed. Share geometry, materials and compatible pipelines on the device.

Set `vrx_pass_desc_t.target` once per explicit pass. This replaces the old
`color.target` field and its only explicit value, `VRX_FRAME_COLOR`. Plan
inspection reports the physical index in `vrx_plan_pass_t.target` separately.
A zero-initialized explicit target
selects the original target, including offscreen rendering. A named handle
requires its live managed renderer. Declaration order sets pass order.
`draw.pass` selects the declaration, including when producers interleave windows.
This keeps target identity out of draw packets and gives clear-only passes
the same routing. The compiler orders each phase independently. A later
load can only read the same target's last store in this frame.

```c
vrx_target_handle_t b;
if (!vrx_sdlgpu_register_window(r, second_window, &b))
    return false;
const vrx_phase_desc_t strict = {VRX_PHASE_STRICT};
const vrx_pass_desc_t passes[] = {
    {.id = 7, .target = vrx_renderer_default_target(r), .phases = &strict, .phase_count = 1},
    {.id = 3, .target = b, .phases = &strict, .phase_count = 1}
};
if (!vrx_renderer_begin(r, &(vrx_frame_desc_t){passes, 2}))
    return false;
/* Record with draw.pass = 7 or 3 on any worker, join, then end once. */
```

Submission checks each destination, attachment action and draw boundary
against the copied schedule before unmapping. Schedules using additional
windows also check geometry, material, pipeline and array transforms against
frozen draws. Acquire and present each used window once. When only some
windows are drawable, execute the shared uploads and their available passes
and report `VRX_FRAME_SUBMITTED`. If none are available, fence an empty
submission. A hard acquisition or presentation error reports failure even
when another target executes. Graphs and reusable plans keep their single
frame color and all-or-nothing execution.

Call `vrx_renderer_release_target` between frames on the window thread.
It drains outstanding device work before releasing the swapchain and any
owned claim. A failed drain keeps the handle live for retry. A released
handle cannot select a replacement window. Releasing the original window
leaves other handles usable and disables the implicit destination. No other
window inherits it. Destroying the renderer releases remaining targets.

## Resource identity and ownership

The distinct handle types in `vrx_resource.h` carry a slot and generation
in an opaque ID. Managed recording validates full pipeline and material identities before
storing compact indices. Pins follow the same lifetime as buffer pins.
Zero never identifies a registration. In a pass descriptor it requests the
original destination. The low eight bits of a handle select a slot. The remaining 56 bits
are a nonzero process-wide generation, shared by frame begins, plan
revisions and resource registrations. Exhaustion fails new requests permanently before wraparound.
Copy handles by value. Never construct IDs from slot numbers.

A `vrx_buffer_desc_t` describes bytes, usage, memory class and an optional
debug name (copied on creation). Lifetime is separate. Use
`vrx_buffer_create` for persistent owned buffers. GPU memory supports vertex,
index or graphics storage usage. Add `VRX_BUFFER_COMPUTE` for compute storage,
or use it alone. Add `VRX_BUFFER_INDIRECT` for command fetch. Frame storage supports graphics, indirect and compute. Upload and readback memory use
copy-source and copy-destination usage respectively and cannot be drawn.
`vrx_sdlgpu_backend_import_buffer` borrows an existing GPU buffer. Supply its true
size and usage and retain it until every referencing submission completes.
VRX never frees imports. Use imports for prefilled static geometry. Frame uploads target
three registry-owned GPU buffers, each partitioned by frame slot and
created for one arena. Their private identities occupy three of the
32 slots. Graph transients have their own slot namespace and fence lifetime.

```c
vrx_buffer_handle_t vertices;
vrx_buffer_desc_t desc = { 60, VRX_BUFFER_VERTEX, VRX_MEMORY_GPU, "triangle" };
if (!vrx_sdlgpu_backend_import_buffer(&backend, native_vertices, &desc, &vertices))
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

### CPU revision ownership

[Element revisions](src/rendering/recording/elements.c), their pages and
[execution plans](src/rendering/compiler/execution.c) start with one reference.
Keep an existing owner live throughout acquisition. Serialize publication
and transfer to readers separately. The [private counter](src/core/refcount.h)
uses relaxed compare-exchange to retain and rejects `UINT32_MAX` without
changing the count. Only the acquire-release decrement from one to zero
authorizes destruction. Each owner releases its own contents, including
those acquired before a failed construction. Registry pins and frame
fences govern GPU storage independently.

## Persistent render descriptions

The [incremental Flecs example](../../examples/flecs_incremental/) uses
two systems to draw saved poses and live tiles side by side. Each live
entity carries its own element handle. The title separates the destination slots
written by the last published edit from the bytes uploaded for both views.

An optional [element table](include/vrx/vrx_elements.h) stores source asset
keys and instance layouts in stable application-selected destination slots.
Use revisioned, nonzero geometry, material and pipeline keys. Resolve them
to the view's mesh, sample versions and current managed handles or borrowed
bindings at recording time. A Flecs entity owns a handle independently of
its ID, table and row. Keep that handle on migration. On removal erase the
occupant, then insert with a new generation even at the same slot.

Create an edit, insert descriptions and publish. Retain the immutable
revision for each reader before replacing the owner. Edit a published
revision by copying its page directory. Each directory holds one reference
per populated page. The writer checks uniqueness with an acquire load
and copies the records on the first write to a shared page. Replace every
affected description when an asset key or layout changes. The sorted
changed runs include removals and describe writes since the immediate
parent. A scheduler skipping revisions must
accumulate runs or rebuild. Drop an unpublished edit to cancel it. Serialize
publication and handle mapping changes. Release each view after its workers
finish copying selections into T1. Release acquired revisions independently
of submission, cancellation and slot rotation.

Keep asset definitions available to readers of older revisions. A table
does not register or pin GPU resources. Existing recording pins, submitted
fences and generation-scoped output keys govern physical lifetime. Rebuild
visibility, transforms, depth, ordering, bindings and commands for every
view. Apply the reusable plan compatibility rules independently.
Changing layout, access bounds beyond the declared envelope or scheduling
requires a new plan. Replacing compatible descriptions does not.

## Temporal selection experiment

Selection is optional and belongs to the application before plan begin. Choose a compiled
producer and root set, then record fresh commands. Required views and effects
must run. An export can expire only if no required reader or effect needs
it. Every declared [generated prefix](#compute-generated-indexed-draws)
needs its overflow root even without a draw. Omitting its producer requires
a definition without that prefix and no obligation to publish its flag.
Priority cannot change phase order.

The [private coordinator](tests/support/temporal.h) adds no renderer state
or public API. It accepts one update per job per frame and reserves room
for one submission before selection. Skippable contributions expire each
frame. Deferred updates keep the newest input and earliest outstanding
deadline, including on retry. Resolve readers against the same
completed version or an earlier producer in the current schedule.
Publish successful versions of the current epoch in increasing source order
only after a fence or device idle proves completion. Protect storage through
completion even after partial submission. Pre-submission cancellation needs
no fence. Transient output keys alone cannot retain a version across frames.

See [deadlines, retries and retirement](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/temporal.md#required-work-and-retirement),
the [two-view workload](../../benchmarks/vrx/gpu/temporal/README.md#two-views-sharing-a-deferred-minimap)
and the [target design](../../docs/architecture.md#target-temporal-scheduling).
The [bottleneck](../../benchmarks/vrx/gpu/bottleneck/README.md) and
[strategy](../../benchmarks/vrx/gpu/strategy/README.md) controls run all updates.
[Admission](../../benchmarks/vrx/gpu/admission/README.md) prices current-frame
declarations before recording.

## Frame representations

- **T0** supplies either an explicit pass sequence or a graph of versioned work.
  Producer uploads and generated tables precede rendering in both paths.
- **T1** contains typed packets in worker-local arenas. Each carries logical
  ordering information and binding indices alongside a copied draw payload.
  A pinned indexed packet stores instance owner, byte offset and length. Its unique frame
  storage identity comes from the sealed generation. Inside each sealed
  arena direct indexed packets have the unique minimum size. The compiler
  may use their fixed stride if the total bytes equal that minimum times
  packet count. All ordering, owner and per-record checks still apply.
- **T2** contains ordered executable copies, dispatches, pass boundaries, bindings,
  uniforms and draws. The backend validates this snapshot and owns swapchain
  acquisition, command submission, fences and slot reuse.

## Logical work and resources

Use `vrx_logical_build` to validate and expand portable declarations before
recording. Optionally pass the result to `vrx_graph_build` for dependency
analysis and scheduling.
See Graph compilation below for execution.
The application chooses nonzero IDs unique within each namespace (including
phases across passes). A work ID identifies one operation, regardless of
whether it eventually issues zero, one or many commands. Declaration order
has no meaning. The phase list in a pass and group list in a phase specify
required order. Each render group belongs to exactly one phase. Split groups
where an intervening operation needs a result, at an ordering cut or around a
draw with observable effects. Explicit edges constrain work across groups.
Presentation, export and readback select version IDs. An observable group
is itself a root. The expanded group includes both declared requirements
and those implied by compute, indirect fetch and image storage.

Keep the description and all referenced arrays immutable until
`vrx_logical_free`. Free it before releasing any borrowed views or
expiring a referenced upload plan. The expanded accesses belong to the result. Give each
version its own extent and optionally a backing allocation. Different
versions can overlap on one allocation. An initialized import promises the
entire declared extent is ready, has backing and is immutable as that
version. Other versions require explicit writes. Reads always select a
version, including attachment loads declared before their writers. No
latest-version rule applies. A store after clear or load preserves the
selected view. Discard gives no such initialization guarantee.

Declare one pass per view when visibility, ordering or outputs differ.
Finish publishing shared data in the application before extraction. Both
views may select one initialized input while simulation writes disjoint
next-tick data. Join extraction workers before compilation. Keep CPU data
alive through its last reader and borrowed GPU objects through fence
completion. Descriptions acquire no pins. Never pass ECS pointers or entity
IDs as backing identities.

Ranges are half-open in allocation coordinates. A whole-version access
expands to the version extent. Draws derive vertex, index, instance and
sampled reads from their slices and material slots. Supply one portable
view per borrowed sampler slot for logical use. Assign one
`vrx_texture_identity` per image lifetime, shared across all its views,
with actual mip, layer and aspect ranges. Explicit tables borrow the
array. Managed material registration copies it and
`vrx_renderer_material_views` borrows that copy until handle release.
Native pair equality still governs rebinding. Declare every additional
shader read and possible write, even on paths that may do no work.
Isolate a draw marked `VRX_SIDE_EFFECT` and declare its storage writes
or an observable external effect. That draw makes the group observable.
Shader behavior is a caller contract.

Each access specifies a stage, role and read or write intent. Separate
the old-version read from the new-version write for read-modify-write.
A potential write establishes no valid bytes. A complete write guarantees
the declared range. A compute prefix output guarantees a count and a
distinct overflow flag even on empty input. For an indexed prefix,
initialize the entire command or command run including its guard.
Count is min(requested, capacity).
Overflow is one exactly when requested exceeds capacity and is an
observable result. Declare a readback or export root for the flag.
Only the first count records are valid. No reader may
rely on the remaining contents. Read the count and declare the guarded
record read in the same work. Record order, scratch and required capabilities
are independent of any physical command stream.

For analysis after compilation, `vrx_upload_version` or
`vrx_renderer_upload_version` describes one frozen reservation by its
original log index and an application-selected version ID. For execution,
use joined producer versions as described under Graph compilation.
The result records slot, generation, revision,
source, useful destination and initialized length including the zero tail.
Alignment gaps belong to no write. The generated suffix has a separate
origin and one reservation per indexed table. Neither grouping transfers,
splitting them between mappings nor publishing directly changes this log.
All frame writes in one description must share one active generation.
Frozen writes must refer to its current revision.
These frozen descriptions expire on recompilation, submission or cancellation.
Submission independently checks the exact frozen coverage and stored records
on the active slot before replay.

## Dependencies and liveness

`vrx_graph_build` takes an immutable result from `vrx_logical_build`. It
borrows that result through `vrx_graph_free`. Free both before any input
expires. Either build can fail. Read `vrx_logical_error()` on the calling
thread for the reason, work labels and IDs and relevant version IDs.
An undeclared version, missing binding selection or out-of-extent read fails
during expansion. Additional shader accesses remain the caller's responsibility.

Analysis validates every declared read, including dead branches. Color
attachment loads require a produced version even if their group is dead.
An imported color load reports the work ID and input version. A produced
version permits disjoint writers. Each byte or mip, layer and aspect must
have exactly one guaranteed source wherever read. For partial buffers,
follow `previous` through just the gaps between guaranteed writes. A potential write
participates in hazards but supplies no coverage. A bounded write supplies
only its matching guarded reader. Initialized imports and current frozen
writes are available at entry. No binding, declaration position or numeric
ID implies a newer version.

Presentation, export and readback consume the **whole** selected version
at exit. Observable work is also live. Follow read-after-write dependencies
backwards to retain just the necessary producers. Explicit edges and the
ordered groups across a pass's phases constrain order, including across
culled groups. Ordering alone never makes a group live. Cycles in declared
order or data flow fail even when unreachable.
For a cycle diagnostic, start at the first blocked declaration and
follow the most recently linked blocked predecessor until one repeats.
Report the closing edge with its work names and IDs. Keep this walk
identical for inspection, frame compilation and reusable plans. Sorting
or combining parallel edges before this walk can change the reported pair.

Use the same backing identity for every version sharing an allocation.
A nonzero `slot` supplies an abstract identity in place of a handle. It
can represent one buffer or one image across versions. A version with
neither a slot nor a handle has independent storage until assigned. Rebuild analysis
when the assignment changes. For overlapping live writes to different
versions the graph requires a proven order from dependencies, explicit
sequencing, explicit version ancestry or terminal output ownership. Otherwise the writes are ambiguous.
Each overwrite waits for the earlier writer and all readers of the portion
it replaces, including readers of entry values. A group may consume the old
version and replace it in one operation. It must preserve that internal
order. Incompatible terminal results and cyclic reuse fail. Read pairs and
disjoint regions impose no hazards.

The schedule lists live groups once each with their pass and phase IDs.
The smallest ready work ID wins each tie. Groups are scheduling boundaries,
so another operation can intervene between groups of a pass. Dependencies
are unique live work pairs sorted by predecessor then successor ID with
combined reasons. Test reasons as bits independently. A pair carrying both
order and a producer read retains the producer when its reader is live.
If the reader is culled, the order still connects surviving groups across
it. Combining reasons never replaces the ranges or stages of the accesses.

Inspection, fresh frames and plan setup enter
[`vrx_build_render_projections`](src/rendering/constraints/projection.c).
It calls [`work_graph_compile`](src/work/graph/compile.h) once with dense
32-bit group indices and all requested root sets.
Work validates the structure once, restores it between choices and orders
each live projection once. [Renderer rules](src/rendering/constraints/dependencies.c)
supply phase and producer edges, seed effects and output writers and
require proven hazards. A blocked live order rejects the build.
Inspection borrows the queue for lifetime positions after acceptance
and releases it before the next choice. Reduce pairs only on public dependencies.
Keep parallel arcs in insertion order for diagnostics and root rollback.
Each choice starts with the full graph's order and its own roots.
Only producer edges propagate liveness. Only explicit order, including
pass sequencing, bridges omitted work. Derive storage edges on that live
projection. The renderer [resolves conflicts](src/rendering/constraints/dependencies.c)
until every direction is proven or a pass makes no progress. Reader
protections can supply new paths for a pending pair. This scan only adds
constraints. It never schedules a trial or chooses between unproven
directions. A dead read of P ordered before Q cannot order P before Q
unless the path from P to the reader also carries order.
The [matched projections and costs](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#graph-projections)
explain why the compiler retains range analysis and typed packet storage.

Empty schedules are valid. Analysis allocates CPU scratch and result storage
only. Each build ends the lifetime of its scratch on success or failure.
Earlier results and their borrowed groups remain readable across another
build until explicitly freed. Analysis issues no commands and changes no
frame state.

## Reusable execution plans

At setup, call `vrx_plan_compile` with a [graph definition](include/vrx/vrx_plan.h).
The compiler borrows the arrays and names only for that call. A successful
plan owns immutable declarations, one schedule per enumerated root set
(including an explicitly empty set), dependency reasons, access stages and ranges, copy boundaries
and physical pass spans. Each span starts at a one-based live step and
covers `group_count` consecutive renders. Read work IDs, ordering policies
and intermediate versions from those groups in `graph->schedule`. The
pass owns the first load and clear value and the final store. A failure in any choice
rejects the definition. See `vrx_logical_error()`. The `sync` array pairs
each live dependency with conservative source and destination stage masks.
Each hazard includes all reads or writes on its corresponding side.
Order-only edges carry zero masks. Native synchronization remains on the
shared execution path for both recording modes.

Work calls the renderer's [`stage_projection`](src/rendering/constraints/projection.c)
once per accepted choice. For a plan the renderer builds the inspection
graph and compact steps from the same order. If compact allocation fails,
the renderer frees the current graph and Work discards all earlier pairs.
The [plan compiler](src/rendering/compiler/execution.c) takes ownership only after
all choices succeed, then derives synchronization and physical passes.
If that processing fails, the plan releases every pair. A prior published
revision remains usable throughout.

During frame compilation, [`vrx_recording_join_inputs`](src/rendering/recording/declarations.c)
resolves worker inputs before packet validation. After partitioning,
[`vrx_lower_graph_schedule`](src/rendering/compiler/lower.c) borrows a plan's
retained steps or calls `vrx_build_compact_schedule` for a fresh frame.
The fresh path skips public pairs and region lifetimes and frees its steps
after lowering.

Use the logical work, phase, pass and edge contracts. Each version names
a nonzero abstract storage slot. Clear all handles and frame-write fields.
Equal slots share coordinates and storage. Distinct slots must remain
logically independent. Only the transient allocator may share physical
capacity between disjoint slots. Entry values use `VRX_IMPORTED_INITIALIZED`, including inputs
to be supplied by a joined upload. Produced values can inherit uncovered
bytes from a previous version of the same slot. Use at most one external color slot,
one whole color attachment per render group and no imported color
loads, even in dead work. An image root must select the final stored color of its slot.

Declare the union of permitted draw reads for each group. Leave its draw
array empty. A live group keeps every declared input producer, even with
zero draws. A clear or load followed by store guarantees initialization.
Discard and potential writes cannot supply a read. Observable work survives
every root choice. Concrete vertex, index, instance and sample selections
belong only to each frame's recorded draws. Dispatch pipelines and group
counts also belong to the frame. Declare compute storage in binding order,
including any matching in-place reads after the writes.

Declare a buffer rule per typed input version. Use zero layout ID and
the vertex stride or index width for geometry, and the pipeline layout
for vertex-stage instance reads. Raw copy and compute buffers may omit the
rule when their lengths are fixed. Use fragment-stage sampled reads for
borrowed image subresources. Render storage writes, explicit scratch
and standalone count words remain analysis-only. Plans support indexed
prefixes and GPU-counted runs as described under Compatible indexed runs.
Copy and compute operands use word-aligned byte ranges. Export and readback
roots for execution select produced versions.

The buffer rule can also name an active byte length. A zero parameter
means fixed size. A nonzero parameter selects a positive prefix up to the declared byte bound. Whole-version operands follow that
length. Both ends of a parameterized copy must share the same parameter
and maximum length. In-place compute inputs use the output offset, length
and parameter. Explicit subranges
stay fixed and must fit the current prefix. Replacements preserve layout
and length parameters. A frame must preserve coverage, disjointness and
all ordering proofs. Allocation size and device limits are separate checks.

`vrx_plan_frame_acquire` selects a zero-based choice and retains the revision
for one frame. Release each frame once with `vrx_plan_frame_release`.
To replace a plan, compile a new one, publish it for subsequent frames
and drop the old owner with `vrx_plan_release`. Serialize publication and
acquisition. Existing frames retain the old metadata until their last
release. No frame handles, command bytes, generated tables, worker arenas
or compiler scratch belong to a plan.

For recording, use `vrx_renderer_begin_plan(renderer, plan, choice, target)` or
`vrx_frame_begin_plan` after low-level backend begin. Begin retains its own
selection in the recording until the next successful begin or frame teardown.
It pairs that revision with the new mapped generation, including on a reused
slot. The application can release its reference after begin. Sealed retries
keep the selection. Only the submitted physical bindings need fence lifetime.

Supply the frame target for the external color slot. Name each non-transient input without
a predecessor exactly once using the graph array, mesh, vertex, index,
buffer or texture functions. Include inputs to dead groups. Replacements
inherit their backing automatically. A frame upload satisfies an initialized
import. Its original request determines its useful extent and owner. Match
the declared layout, initialization and image subresources. Buffer offsets
may translate together within one slot. Equal slots must select the same
backing with the same translation. Separate slots cannot overlap. Disjoint
frame reservations can share an arena. Active byte lengths come from these
bindings, including the current size of each parameterized array.

Append any number of `vrx_graph_draw_array` or `vrx_graph_draw_indexed`
packets to declared groups without inline color actions. Each read must fit
a declared range for its version and role. A side effect requires a single
draw in an observable group. Supply one `vrx_plan_dispatch` per compute
operation. The plan fixes its operands, all copies, effects, pass membership,
attachments and roots. Changing these requires a new definition.
Join all encoders and use the usual compile and submit calls or
`vrx_renderer_end`. Check the outcome in renderer statistics. On recording
failure read `vrx_encoder_error()` and cancel the generation.

The join validates all bindings and fixed subranges before using the chosen
schedule. Restricting whole accesses to a prefix preserves established
coverage because every replacement has the same length parameter and every
fixed write must still fit. A common translation preserves relative offsets
across overwrites. No new overlap or dependency is allowed. A failed check
leaves the plan unchanged. No draw list or root change runs graph analysis.

Setup indexes slot and length representatives and each render group's
reads by version and role. At binding, sort actual buffer ranges by backing
and offset in joined scratch. Within an overlapping run the furthest end
must belong to the same slot. Compare image subresources within each
backing. The join proves whole-buffer selections. Explicit subranges
and all material views still require containment in one declared read,
even in culled groups. Binding allocates no heap storage.

### Single-queue lifetimes

Standalone inspection and reusable schedules report inclusive intervals
per source version and region. Zero means entry, steps are one-based in
live order and `live_count + 1` means exit. Count writes even if there is
no reader. Split on different last readers, preserving mip, layer and
aspect intersections. Attribute inherited bytes to the version supplying
them, including at exit. Unused entry bytes and culled accesses contribute
nothing. These are bounds at the declared extents. They confer no storage
capacity, alias permission or fence completion.

### Transient ownership and pooling

List up to 224 graph-owned slots in `vrx_graph_definition_t.transients`.
They use the remaining eight-bit handle indices after the 32 registry entries.
All versions of one such slot are produced. Buffer versions of the same slot
share a zero-based, word-aligned extent and length parameter. Buffers
support copies, compute and at most one geometry role.
Instance tables still require frame uploads. Textures are single-sample
whole color attachments, one mip and layer, RGBA8 or BGRA8 UNORM matching
the pipeline (native Vulkan uses the backend format). Sampling continues
to use borrowed material views. Present only the external color slot.

The plan owns a use interval per slot and choice. It covers every source
region, replacement and reader, rounds out to physical pass boundaries
and includes exit for exports and readbacks. Zero first step means culled.
Omit frame bindings for these slots. Optionally call `vrx_plan_resize` once
per slot to select a positive active byte length (parameterized buffers)
or pixel extent up to the declared bounds. Otherwise use the maximum.
Fixed operands must fit, including in dead branches. No resize rebuilds
the schedule. Each slot gets a distinct generation-scoped identity even
when two logical resources reuse one allocation.

Pooling uses compatible whole allocations only when the previous last
step strictly precedes the next first step. Buffer usage must match and
capacity must suffice. Image format and dimensions must match. SDL uses
ordered passes without cycling. Vulkan uses queue memory dependencies for
buffer reuse and an alias dependency before transitioning a new image from
undefined. Native images requiring dedicated allocation are unsupported.
In compiled passes, target zero selects frame color. Positive targets
are one-based transient indices. Set `disable_pooling` to allocate
independent storage each frame.
No other frame can borrow a submitted slot until its wait succeeds.
Cancellation and abandoned recordings publish nothing. Partially executed
or unfenced work retains ownership through completion or device idle.

Capture `vrx_plan_output` during recording. Query it through the native
output function only after successful submission. Only exported or readback
slots publish objects. Finish all external use before the next begin on
that frame slot or teardown. Serialize on the same queue. Vulkan image
outputs end in transfer source layout. External readback remains caller work.

Compiling a transient plan reports peak simultaneous logical bytes, distinct
bound capacity, newly allocated bytes, retained capacity across slots, hits
and misses. Peak live bytes count each simultaneous slot once using active
lengths and four bytes per pixel. Bound capacity includes unused buffer tails.
These figures exclude opaque driver overhead and allocation granularity.
Each binding either creates capacity (miss), or uses existing capacity
from this frame or the retired slot (hit). Count extra native image aliases
separately. A hit can still require creating an image and view.

For example, to replace caller-owned storage for produced buffer slot 2
and color slot 4, include the following in the definition before setup.
The buffer has a declared maximum of 65536 bytes and a nonzero length
parameter. An export root selects the last stored version in slot 4.

```c
const vrx_transient_t owned[] = {
    {.slot = 2},
    {.slot = 4, .width = 1280, .height = 720}
};
definition.transients = owned;
definition.transient_count = 2;
vrx_execution_plan_t *plan = vrx_plan_compile(&definition);
```

For a 640 × 360 frame, after a successful plan begin on encoder `e`,
record `vrx_plan_resize(e, 2, 32768, 0)` and
`vrx_plan_resize(e, 4, 640, 360)`. Check both returns. Capture
`vrx_output_t result = vrx_plan_output(e, 4)`. After successful submission,
`vrx_vulkan_output(result).image` or `vrx_sdlgpu_output(result).image`
borrows that frame's native image. Empty, skipped and failed submissions
return no object.

## Graph compilation

The [Flecs render graph example](../../examples/flecs_render_graph/) compiles
one plan at setup and records a draw that reads compute-generated vertices
before it supplies the dispatch dimensions. Selecting either stored color
for presentation demonstrates which work and entry uploads survive. It uses the managed public API.
Its indexed draw selects 16-byte application records containing world
position and a scaled rotation axis. The mesh supplies projection as
a vertex attribute. Compute reads the same records and the projection
at the start of the velocity input. This keeps both projection reads
inside declared ranges. A generated 16-byte reference still addresses
each instance independently of the payload size.

Start a fresh graph or bind a plan choice. Both managed begins report
success just like `vrx_renderer_begin`. The target is a color view, or
zero for target-free work. A failed begin leaves any earlier active frame
alone. Get an exclusive encoder per worker after success. The following
single-worker examples assume a clear that produces a stored color and
the [in-place counter plan](tests/support/compute_window.h). The plan
reads imported buffer version 3 and updates it in compute group 2. Choice
1 keeps this effect without a presentation root.

```c
bool clear_frame(vrx_renderer_t *r, vrx_texture_view_t target)
{
    if (!vrx_renderer_begin_graph(r, target))
        return false;
    vrx_encoder_t e = vrx_renderer_encoder(r, 0);
    vrx_graph_render_t clear = {
        .id = 1, .color = {.load = VRX_CLEAR, .store = VRX_STORE,
                           .output = 2, .clear = {0, 0, 0, 1}}
    };
    if (!vrx_graph_render(e, &clear) || !vrx_graph_root(e, VRX_ROOT_PRESENT, 2)) {
        vrx_renderer_cancel(r);
        return false;
    }
    return vrx_renderer_end(r);
}

bool increment_frame(vrx_renderer_t *r, vrx_execution_plan_t *plan,
                     vrx_texture_view_t target, vrx_buffer_slice_t counter,
                     vrx_compute_handle_t pipeline)
{
    if (!vrx_renderer_begin_plan(r, plan, 1, target))
        return false;
    vrx_encoder_t e = vrx_renderer_encoder(r, 0);
    vrx_dispatch_t increment = {pipeline, {1, 1, 1}};
    if (!vrx_graph_buffer(e, 3, counter, VRX_IMPORTED_INITIALIZED) ||
        !vrx_plan_dispatch(e, 2, increment)) {
        vrx_renderer_cancel(r);
        return false;
    }
    return vrx_renderer_end(r);
}
```

Record roots on a fresh graph. A plan already fixes them for its selected
choice. Join all producers before cancel or end. To inspect or retry,
call `vrx_renderer_compile(r)` then `vrx_renderer_submit(r)` separately.
A compilation or validation failure leaves the mapping available for retry
or `vrx_renderer_cancel(r)`. End handles this cancellation automatically.
Read `vrx_renderer_stats(r).outcome` to distinguish submitted, empty,
skipped and failed frames. Cancellation drops pins without rotating.
Only the owner can finish the frame. An expired encoder cannot record
roots or draws into a new generation.

Low-level callers use `vrx_frame_begin_graph` or `vrx_frame_begin_plan`
after backend begin, obtain workers with `vrx_frame_encoder`, then follow
the [frame lifecycle](#frame-lifecycle).

Each accepted render, copy or dispatch fixes its ID and kind. An inline color
action defines a standalone strict group. For multiple draws or clears use
`vrx_graph_render` once and omit the draws' color actions. `vrx_graph_pass`
copies ordered phases and group IDs. Unlisted groups use their work ID as
both pass and phase ID, unique alongside explicit names. Order across groups
of a phase requires increasing sequence. A `VRX_BOUNDARY_BEFORE` draw must
start its group in sequence order. A `VRX_SIDE_EFFECT` draw must be the only
draw of an observable group. Use `vrx_graph_edge` for additional
order and mark independent effects observable. Keep diagnostic names alive
through retries. The remaining inputs are copied. Access expansion reuses the joined work and version indices. The join indexes unique
nonzero names across workers (up to 65,536 operations), resolves forward
references, and validates every group before culling. Duplicate definitions,
conflicting sequences, missing inputs, uncovered reads and invalid bindings
fail even on dead branches. No registration order implies a dependency.

Each worker writes private graph metadata without heap allocation. Begin
reserves a private arena for selections and variable metadata. Its capacity
is the larger of the worker payload budget and the space for one selection
per allowed draw plus 16 KiB for operations, phases and sampled names.
Unused selection space is available to other metadata. Name complete frame arrays
with `vrx_graph_alloc`, initialize them, then join writers. Only the join
publishes the original request, useful slice, count, layout and instance
owner for that generation. Name initialized resident geometry with
`vrx_graph_mesh`, active vertex ranges with `vrx_graph_vertices`, buffer
operands with `vrx_graph_buffer` and initialized sampled views with
`vrx_graph_texture`. Each color output defines a distinct version of the
same target. `vrx_graph_replace` names a new version inheriting the extent
and layout of an earlier array. Select versions explicitly across overwrites.
Draw subranges use elements. For a raw resident buffer or byte-addressed
vertex allocation (stride one), supply the vertex pitch in the draw bindings.
An open-ended selection binds the remaining bytes, including any owned
trailing bytes, and draws only complete vertices. Typed inputs already
supply their pitch. Copy and dispatch subranges use relative bytes.
Zero lengths select the remaining range. New draw inputs pin their managed
bindings and named resident arrays pin their allocations at recording.
The joined recording supports recompilation without any application tables.

Frame-local compilation, plans and `vrx_graph_build` share validation,
dependency analysis, liveness and deterministic scheduling. Inspection and
plans materialize sorted dependency pairs and lifetimes. Frame-local
compilation takes the ordered live group indices
and a flag on each copy with an outgoing order edge to live work. This
includes order preserved through culled groups. An edge ending in dead
work alone does not split a copy interval. Lowering consumes this temporary
schedule before releasing the logical groups.

A draw selects vertex, index, sampled, instance and optional argument versions once. VRX
derives concrete reads from the recorded selections, pipeline layout and
material views. The standalone logical API remains available for analysis.
Generated tables belong to one compiled revision and cannot be graph inputs.

Frame-local renders use the single frame color target.
Name that image with one nonzero texture identity at mip and layer
zero, one level and layer, color only. Each attachment output is a produced
version of that view. A load must select the exact version still stored
on the target. An imported load, another target, sampling the target,
unsupported live operations, additional shader accesses or capabilities
fail compilation. Image roots select the final stored frame color.
Observable groups can run without an output root. A live clear needs no
draws. If any work survives, all joined producer uploads remain at entry,
including reservations used only by culled branches. Only surviving draws
generate instance tables. A fully culled graph emits zero bytes, drops its uploads and ends
the mapping without acquiring a target, submitting or rotating the slot.
Recording pins survive retries. Only bindings referenced by validated
commands transfer to the submission fence. Check recording returns and cancel after rejection. Use `vrx_encoder_error()`
for draw and allocation errors. Inspect `vrx_logical_error()` for graph
compilation diagnostics, including work and version IDs.

### Physical render passes

Both compile modes group adjacent live renders after scheduling. A group
can continue a pass only when it loads the immediately preceding stored
version and neither group is observable. A clear, discard load, effect,
copy or dispatch cuts the chain. Discarded results cannot supply a load.
One whole color view per pass, independent sample bindings and read-only
draw inputs leave only ordered attachment accesses within a pass.
Execution supports no resolves, render storage writes or in-pass barriers.
Keep the original dependencies and lifetime steps, even for empty groups.
Plans decide spans once per root choice. Fresh graphs use the same rule.
Build with `-DVRX_SEPARATE_PASSES` for the one-pass-per-group control.

Each group remains a separate ordering and batching phase. T2 names the
first work at pass begin and each subsequent work at a group marker.
Bindings and matrices can survive a marker. Submission checks the frozen
pass boundaries and attachment actions, every work ID, draw count and
fully consumed indexed input boundary before unmap. Explicit passes
keep their declared boundaries.

### Scheduled copies

Record one `vrx_graph_copy` per buffer region with one transfer read
and one complete transfer write. The resolved byte lengths must match.
For execution, use four-byte aligned offsets and lengths, nonoverlapping
source and destination and GPU buffers. A transfer write range is the
explicit writable extent. It never rounds out to neighboring bytes.
Include padding only when initialized at the source and owned exclusively
by the write. A producer reservation's automatic zero tail belongs only
to its initial upload. A device copy may select its useful bytes.

For an in-place partial result set the produced buffer version's
`previous` to an earlier version of the same backed extent. Its disjoint
complete writes replace just those ranges. Every read and export of the
remaining bytes selects the previous producers, recursively. Without
`previous`, unwritten bytes have no producer. A reader of an intermediate
result delays any overlapping replacement. Version ancestry orders live
overlapping writers without retaining a fully superseded producer.

Use joined frame inputs or registered GPU buffers. Frame operands must
lie in useful producer ranges of this generation. A produced frame result
can replace those bytes, never compiler tables or alignment gaps. Recording pins
persistent operands as each buffer version is named. Imports
must support the actual native transfer uses (Vulkan transfer source
and/or destination usage bits). Give each allocation a single identity
and synchronize outside use. Export and readback roots may select
produced buffers. Readback itself remains application work.

The original log publishes entry values and the disjoint generated suffix
before scheduled work. Only this prefix can use direct host publication.
Every scheduled copy uses a device transfer, including on mapped storage.
Reference emits each live copy separately. Optimized execution joins
adjacent independent regions only with matching buffers, consecutive
offsets at both ends and no intervening dispatch, render or order boundary.
Submission checks the frozen ranges and positions independently.
A copy-only graph bypasses target acquisition and fences both operands.
An empty schedule issues no commands.

### Compute and synchronization

Register SPIR-V between frames with `vrx_backend_compute_pipeline` or
`vrx_renderer_compute_pipeline`. Supply a single compute entry point
`main` with literal LocalSize. A WorkgroupSize built-in must be a constant
vector with the same three values. Match the declared storage counts, uniform
layout and accesses in the shader. The application owns this interface
and the guarantee that every declared output byte is written. Query
`caps.compute` for the queue's group counts, local sizes, invocation
limit and maximum storage bytes per allocation. A zero invocation limit
means unavailable. SDL GPU uses the conservative Vulkan limits on its
SPIR-V path. Native Vulkan checks the selected graphics queue and limits.

Record `vrx_graph_dispatch` with three positive group counts.
Analysis also accepts abstract compute work. Live execution requires
one to four bindings, at least one writable. List the exact compute
storage accesses in binding order, first reads (set 0), then complete
writes (set 1), numbered from zero in each set. For an in-place update
select the old version in `prior` at that write index. VRX derives a read
of the identical range. Keep writable allocations distinct
from all other bindings in that dispatch. Both sets address buffers from
byte zero.
Set 2 binding 0 is a std140 block of two uvec4 values giving absolute
offsets and lengths in 32-bit words in binding order. Access only those
words. Each slice must be four-byte aligned, backed and within the useful
producer ranges for frame storage. Imported buffers need the declared
native usages. For a bounded dispatch follow the indexed prefix contract below.
Indirect dispatch, images and scratch remain analysis-only.

Keep compute pipelines live until compilation pins them. The compiler
freezes one sequence of render groups, dispatches and copy requests
independent of application memory. A dispatch ends any copy merge.
Submission checks T2 against that sequence before replay. Released
registrations remain valid for sealed retries and retire after the last
referencing fence. Each dispatch has its own SDL compute pass without
cycling. Vulkan orders transfer and shader writes with subsequent copies,
dispatches and graphics fetches, and waits for prior readers before
replacement. Both backends use one queue. Compute-only and copy-only
frames acquire no image.

## Frame allocation

See the [current upload path](../../docs/architecture.md#current-upload-path) for the low-level GPU smoke test layout.

`vrx_frame_limits_t` sets byte capacities per slot. Each must be a positive
multiple of 256. Each GPU capacity times `VRX_FRAMES_IN_FLIGHT` must fit
in 32 bits. Set a positive `max_uploads` including one request per emitted
indexed draw (including each split). Budget alignment and tail padding in both source and destination.

| Arena | Capacity field | Alignment and reuse |
|---|---|---|
| Mapped staging | `staging_bytes` | One fenced transfer buffer per slot, shared or partitioned as below |
| Vertex input | `vertex_bytes` | Separate linear partition per slot, four-byte minimum |
| Index input | `index_bytes` | Separate linear partition per slot, four-byte minimum even for 16-bit indices |
| Graphics storage | `storage_bytes` | Separate linear partition per slot, four-byte minimum, application alignment for payloads and 16 for generated records |

```c
vrx_frame_limits_t limits = {
    .staging_bytes = 4096, .vertex_bytes = 1024, .index_bytes = 512,
    .storage_bytes = 2560, .max_uploads = 128
};
vrx_backend_t backend;
if (!vrx_sdlgpu_init(&backend, device, window, &limits))
    return false;
*vrx_sdlgpu_views(&backend) = (vrx_sdlgpu_views_t){
    .pipelines = pipelines, .pipeline_count = pipeline_count,
    .materials = materials, .material_count = material_count
};
```

When staging covers the sum of all three GPU budgets, each destination
has its own matching source partition in vertex, index, storage order.
The offset within the partition equals the slot-relative GPU offset.
This removes source fragmentation from alternating usages without any
second payload copy. Smaller staging budgets use a shared linear source.
Both layouts have independent destination heads and the same fence owner.

[Private quotas](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/upload-budgets.md#scheduled-quotas)
require aligned producer high-water bounds before the first claim, including gaps
and transfer tails. Enforce both the source quota and the original destination
limit without changing slot strides. An infeasible manifest preserves the
shared cursor. Allocation failure is an error. Unknown demand at the next
begin restores the original layout.

The selected plan describes permitted reads, including dead declarations.
It cannot predict actual reservations or record counts. After scheduling,
only live indexed batches claim the aligned storage suffix. Failure leaves
the joined producer prefix sealed for retry or cancellation. Never relocate
an issued pointer or use the remaining capacity of another partition.

Pass a pointer to a read-only `vrx_allocation_t` to `vrx_renderer_alloc` or `vrx_gring_alloc`.
One array has a positive element count and one `vrx_layout_t` with
application ID, positive byte stride and power-of-two base alignment through
256. The single useful range is exactly count times stride, including any
padding within records. Initialize all those bytes. Alignment applies to
the array origin. Instance stride must also preserve the declared alignment.

| Kind | GPU partition | Layout ID |
|---|---|---|
| `VRX_ALLOC_VERTEX` | Vertex | Zero |
| `VRX_ALLOC_INDEX` | Index | Zero |
| `VRX_ALLOC_STORAGE` | Storage | Zero |
| `VRX_ALLOC_INSTANCE` | Storage | Nonzero application identity |

The mapped base must meet the effective alignment, at least four. A short
critical section claims both aligned spans, the original request and any
instance ownership entry together. Overflow, exhaustion and invalid input
consume nothing. Write `destination.byte_size` bytes at `cpu_ptr`. VRX
initializes the last partial transfer word before returning. The transfer
rounds up to four bytes. Gaps never transfer. Draws cannot use gaps or
tails. GPU byte offsets include the slot base and cannot locate CPU bytes.
For instance data, retain the returned nonzero `instance_owner` alongside
the destination. This one-based index names an original instance reservation
in this generation. Other kinds return zero. For a block, add the element
index to the first instance owner as well as the request index.

For independent writes, `vrx_gring_alloc_block` reserves multiple equal
arrays atomically. Each has one request, useful length and tail. Add
`i * block.stride` to the first pointer and destination offset and add
`i` to the request index. The block step includes inter-array alignment
gaps. The last write has no trailing gap. Workers can initialize disjoint
arrays concurrently. Independent claims follow lock acquisition order.

After sealing, the compiler reserves a single contiguous suffix for all
generated instance tables. Both heads align to 16 bytes once. Each indexed
batch, including a split, still owns one request and an exact multiple of
16 bytes. Array draws consume neither. Source and destination offsets advance
by the same lengths in scheduled order. Only the coordinator advances heads.
Exhaustion rejects the entire suffix before any writer starts.

Once the writers have joined, optimized copy planning consumes the
allocator's final reservation as one physical span using its exact count
and byte length. It scans earlier claims request by request. It may extend the last producer copy
only if both address ranges are contiguous. The span excludes initial
alignment gaps. Reference compilation and submission validation still
walk all logical requests, including each table in the suffix.

## Frame lifecycle

For low-level execution, initialize a reusable frame and command list. Each worker has
exclusive use of one encoder. The arena budget covers copied draw payloads.
VRX reserves packet headers separately. The following example assumes the
backend above has valid tables at pipeline and material index zero. It uses
a vertex array, 16-bit indices and a 4 × 4 matrix supplied by the caller.
The caller handles cleanup on failure.

```c
vrx_frame_t frame;
vrx_t2cmd_list_t list = {0};
if (!vrx_frame_init(&frame, &(vrx_encoder_desc_t){1, 64, 8192}))
    return false;
const vrx_phase_desc_t phases[] = {{VRX_PHASE_OPAQUE}, {VRX_PHASE_STRICT}};
const vrx_pass_desc_t pass = {
    .id = 7, .color = {.load = VRX_CLEAR, .store = VRX_STORE, .clear = {0,0,0,1}},
    .phases = phases, .phase_count = 2
};
const vrx_frame_desc_t desc = {&pass, 1};
if (!vrx_backend_begin(&backend) ||
    !vrx_frame_begin(&frame, backend.resources, &backend.ring, &desc))
    return false;
const vrx_layout_t models = {1, sizeof(float[16]), 64}; /* Same declaration as pipeline 0. */
vrx_gring_slice_t v, i, m;
if (!vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_VERTEX, sizeof(vertices) / sizeof(vertices[0]), {0, sizeof(vertices[0]), 4}}, &v) ||
    !vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INDEX, sizeof(indices) / sizeof(indices[0]), {0, sizeof(indices[0]), 2}}, &i) ||
    !vrx_gring_alloc(&backend.ring, &(vrx_allocation_t){VRX_ALLOC_INSTANCE, 1, models}, &m))
    return false;
memcpy(v.cpu_ptr, vertices, sizeof(vertices));
memcpy(i.cpu_ptr, indices, sizeof(indices));
memcpy(m.cpu_ptr, matrix, models.stride);
vrx_gcmd_indexed_t draw = {
    .geometry = {.vertices = v.destination, .indices = i.destination,
                 .vertex_stride = sizeof(vertices[0]), .index_format = VRX_INDEX_U16,
                 .count = sizeof(indices) / sizeof(indices[0])},
    .instances = m.destination, .instance_owner = m.instance_owner, .instance_count = 1
};
vrx_encoder_t worker = vrx_frame_encoder(&frame, 0);
if (!vrx_encoder_indexed(worker, (vrx_draw_t){.pass = 7, .sequence = 42}, &draw))
    return false;
/* Join all producers before compiling. */
if (!vrx_frame_compile(&frame, &list, VRX_COMPILE_OPTIMIZED, NULL) ||
    !vrx_backend_submit(&backend, &list))
    return false;
```

1. Backend begin waits for the selected slot, retires completed references
   and maps staging. Frame begin copies explicit declarations or opens
   graph recording and claims this generation once. Keep the backend at a stable address until you have
   finished recording, compiling and submitting. Each frame owns its workers.
   An encoder expires on sealing, cancellation or frame teardown.
2. Get each worker's encoder for this generation. Allocate and initialize
   slices and record with `vrx_encoder_indexed` or `vrx_encoder_array`.
   Join all workers before compilation. Reservations alone do not publish writes.
3. Compilation seals the packets and producer reservations, gathers packet
   references in worker arena order and validates each draw against the sealed
   snapshot before partitioning and ordering. Sequence, boundary and effect
   checks use phase order. Binding state is checked against emitted T2. Phase plans
   have independent scratch and results. The compiler reserves tables in scheduled
   pass and phase order, snapshots ordered indexed inputs, gathers records into
   those ranges, freezes the requests,
   plans physical copies and finally emits T2. Draw-free passes execute their live attachment operations.
   Recording and allocation stay closed after failure. Compiler reservations
   roll back on failure. Retry with the same sealed inputs or cancel and begin
   again to change them. Recompilation replaces generated data and invalidates
   prior plans even at identical sizes. Treat mapped spans and T2 as read-only.
4. Submission validates generation, revision, exact upload coverage, attachments
   and bindings before unmapping. The backend replays and fences the work.
   Opcodes and encoded operands are private to the compiler and backend. Never retain
   mapped pointers or use dynamic slices in other generations. Release the list
   with `vrx_t2cmd_list_fini` and the frame with `vrx_frame_fini` at teardown.

Submission validation failure leaves staging mapped for retry or cancellation. After joining
producers, `vrx_backend_cancel` unmaps, drops recording pins and keeps the
same slot for a new generation. A failed acquisition with no submission drops recording pins.
If every required window is unavailable, skip the entire list, including uploads,
exports and observable effects. It releases pins immediately and reports
`VRX_FRAME_SKIPPED` in `backend.outcome` or renderer stats. Graph submit
and end return false for this case. Explicit frames retain their successful
empty submission convention. A culled graph reports `VRX_FRAME_EMPTY`.
`VRX_FRAME_SUBMITTED` means replay succeeded, with completion still pending.
A skip submits and fences an empty command buffer. A failure gives no
assurance that partial work did not execute. A partial
replay retains pins through its fence. A failed submission blocks new frames
and requires device idle at finalization. `vrx_backend_fini` cancels active recording
and waits for outstanding work before releasing owned storage. If waiting
fails, finalization returns false and retains resources for a retry.

### Parallel compilation

After producer join, call `vrx_frame_compile(frame, list, mode, executor)`.
Use `NULL` for inline compilation. A supplied executor requires a positive
worker count and a dispatch function, even for one worker or a small frame.
Invalid options clear the destination and fail before sealing. One worker
runs inline. Worker count is independent of encoder count. Keep the executor
immutable and its pool alive for the call, or for the renderer lifetime
when set in `vrx_renderer_desc_t`. Synchronous dispatch runs each job once, in any
order, and joins **every** job before returning the combined success result.
A dispatcher unable to launch work must join everything started and report
failure. Publish inputs before launch and results before return. Never retain
a job or its context, reenter the frame, or race producer or registry changes.

VRX decides per stage whether to dispatch. Contiguous slices of gathered
references share a single pinned snapshot and typed producer log.
Each phase exclusively owns both ordering spans and its batch vector.
Only the calling thread assigns requests in scheduled order. Instance jobs
write disjoint ranges of the assigned tables. All writers finish before
freezing, emitting or rolling back. Large draw streams may also dispatch
two joined emission stages. A cut inherits the preceding draw's pipeline,
layout, material slots, geometry and array uniform within the same pass.
Each range first counts its exact bytes. The coordinator prefixes the sizes
and reserves the list once. Workers encode into disjoint bounded ranges.
The list becomes valid only after all writes agree with their sizes and join.
Pipeline, material and sampler tables must support concurrent immutable reads. Failure leaves the same sealed producer
state as serial compilation. Both modes preserve serial command and table bytes.

The current policy caps each dispatch at eight jobs. One worker runs inline.
Validation and instance generation need 16,384 packets. Ordering and batching
need 8,192 and 49,152 packets respectively **outside** the largest stripe
of phases assigned by physical index modulo job count. A single phase
can still split validation and table writes. Parallel emission requires at
least four workers and 16,384 **planned draws** after batching and splitting.
Smaller lists use one sequential pass with checked incremental growth.
These are tuning choices for
the [phase](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/parallelism.md#dispatch-thresholds) and [emission](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/emission.md#parallel-emission) workloads. Pass
`NULL` if pool latency or contention makes those choices unsuitable.

## CPU-generated indexed indirect draws

A frame-local graph indexed draw can select one `vrx_indexed_arguments_t` in
a named storage upload, or in a produced indirect buffer copied from that
upload. Set `arguments` and the relative `argument_offset`. Reserve 20 bytes
per command, aligned to four bytes. Declare GPU allocations and imports
with `VRX_BUFFER_INDIRECT` for argument reads. Frame storage supports that
role. Vulkan uses `VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT` and SDL GPU uses
`SDL_GPU_BUFFERUSAGE_INDIRECT`. CPU generation uses one indexed command per call.
Check `max_indirect_draws` for availability. Zero rejects indirect commands
before unmap and leaves direct submission available.
Each indirect selection adds 40 bytes to the 64-byte indexed payload
on x86-64. Budget these in the worker's `payload_bytes` before recording.

Each physical draw consumes one complete record. The first two words
equal the selected index and instance counts. First index, signed vertex
offset and first instance are zero. Packed slices carry geometry offsets,
and the same base uniform selects the per-view index records. Preserve
shader-visible IDs. Set explicit runs, without batch permission. Splits,
unproven CPU sources, indirect array draws and unaligned or unsupported
ranges are rejected. Zero argument version and offset select direct replay.

The expanded group requires `VRX_REQUIRE_INDIRECT` for each indirect
read. The graph orders that exact 20-byte range against writes and later overwrites.
Compilation freezes provenance independently of T2 operands. Submission
checks the actual address and all five mapped words against the expected
draw and its bindings before unmap, including on sealed retry. Copies
must cover the entire record in one region directly from a named frame
storage upload. The normal fence owns all actual buffers. No CPU readback
is needed to submit. Explicit frames keep direct draws.

## Compute-generated indexed draws

An execution plan can declare one indexed command per bounded compute
producer. Set the prefix's positive `index_count`, whole typed `instances`
version, capacity and 16-byte stride. The `count` version holds one complete
20-byte indexed argument. Its second word guards the records. The compute
bindings after exactly one read input are the command, overflow word and index
records in that order. Supply distinct writable buffers and fixed output
sizes. Include overflow in every root choice. Bind the input, outputs and
dispatch per frame. Use compute plus indirect usage for the command and
compute plus graphics storage for the 16-byte aligned records.

Declare whole indirect and guarded vertex storage reads of the corresponding
command and records. Multiple draws can share a prefix when each uses
the same guarded record range, command and candidate table.
Select that command at relative offset zero on a
non-batchable draw of the whole named payload. Set `instance_range` to
zero for that whole version. The selected index count
must match. The capacity fits both the candidate range and device limit.
The compiler freezes the bound ranges and payload selection. Submission
checks these and the scheduled dispatch before unmap. Counts reported
by compilation are upper bounds. One call still executes at zero visibility.

As with other compute pipelines the application guarantees shader semantics.
Write all five words and overflow on every invocation of the operation,
including empty results. Keep slice-relative geometry and zero base values.
Emit only the first min(visible, capacity) selections in required order with
absolute payload offsets, logical sequence and local IDs or zero according
to the pipeline, and a zero reserved word. Do not fetch the unused tail.
Verify device contents after completion. No GPU words are mapped at submit.
Keep allocations alive until the last reader or writer retires.

### Compatible indexed runs

One plan prefix may instead specify a positive `command_capacity` and an
execution mode. A run is one ordered, indivisible packet with one pipeline,
material, geometry binding, payload, record base and effect boundary. Never
merge independent packets. `index_count` covers the **bound index slice**.
Each tightly packed indexed command selects a subrange by first index and
count with zero vertex offset. Use local indices into the bound vertex
slice. Nonzero first instance selects the next contiguous record relative
to the pushed base. Use SPIR-V InstanceIndex for that address and the
record for application IDs. Do not rely on DrawIndex or a per-call reset.
The producer guarantees these contents and stable order.

| Output | Layout in uint32 words |
|---|---|
| count | Generated command count, valid record count, then five words per command slot |
| overflow | Command overflow, instance overflow, independently observable |
| records | As above, guarded by word one of count |

Fully initialize both counts, all command slots and both flags on every
update. Clamp each count independently to its declared capacity. Zero
unused slots. Only reference records inside the initialized prefix.
`VRX_INDIRECT_INDIVIDUAL` and `VRX_INDIRECT_FIXED` consume every slot,
including empty commands and zero padding. `VRX_INDIRECT_COUNTED` consumes the compact
prefix using word zero as a device count. The entire argument allocation
is one indirect read including the count, so fetches share dependencies,
validation and fence ownership. T2 and compiler statistics count one
logical run. Native calls and executed commands are separate measures.

Check `indirect_first_instance` for all runs, `max_indirect_draws` for
group width and `indirect_count` for device counts. Owned Vulkan devices
enable supported features. Borrowed native devices keep the single path
because enabled features are unknown. SDL Vulkan uses a conservative
65,535 command ceiling and may expand fixed calls internally. Borrowers
must attest to first-instance support. SDL has no device count operation.
Unsupported requests fail before replay. Applications can retain the
original zero-base single path independently.

The application chooses visibility, data residency and command generation
before recording. Keep a single instanced draw for one contiguous selection
where possible. A compact prefix with a zero tail can use fixed fetch to
measure compaction separately from count consumption. The compiler preserves
the chosen boundaries and mode. It has no scene occupancy threshold.
The [strategy comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/integrated-9.md#selection-by-workload) and
[producer dependencies](../../docs/architecture.md#visibility-producers-in-the-application)
describe the experiments. Both scans are application shaders. Neither
introduces an allocation or dispatch on the direct path.

## Incremental GPU table updates

Use `vrx_graph_update_table` on encoder zero of a dynamic graph. Reserve
one physical table per outstanding revision. Initial data represents
revision zero. Supply the entire current record array and the last
modification revision of each record. Include transform-only changes.
Use strictly increasing nonzero 64-bit revisions below UINT64_MAX.
Recreate the allocation with a new occupancy map for removal and reuse.
A table without initial data or with unknown contents needs a full rebuild.

Only an allocation with no outstanding slot references can be patched.
The registry associates submitted updates with that allocation and permits
reuse only after all corresponding waits succeed. Skips, cancellation and
failed validation never commit an edit. Partial submissions and independent
writes invalidate history. Observable copies or one observable dispatch
publish the entire change even if the view uses fewer records. Do not mix
other writes into an update. Discard a failed recording.

A page is a consecutive record range starting at a multiple of the page
size. Merge adjacent dirty pages. Size one produces exact runs. A supplied
scatter pipeline instead consumes one packed storage input of uint32 slot
then record words, one in-place table output and 64 lanes per group.
Guard by input word count. Slots occur once each. The caller owns shader
semantics. No change emits only an import. No path requires a persistent
CPU graph or allocates worker scratch.

## Resident GPU tables

A table is a persistent storage allocation with one immutable application
layout and one copied uint32 occupant generation per record. Zero denotes a
vacancy. Use separate tables for independent revisions. Geometry records
select packed vertex and index ranges, materials select pipeline and sampled
bindings, objects name geometry, material and transform occupants, and
transforms can be column-major mat4 values. Applications choose layout IDs
and strides. References are slots and generations within a table. Geometry
still uses vertex and index bindings and materials use native registrations.

One portable layout convention for packed scenes follows. Fields are
32-bit words. Store keys as slot followed by generation. Readers must
resolve keys against the same published revision before issuing work.

| Table | Stride | Fields in order |
|---|---:|---|
| Geometry | 16 | First vertex, vertex count, first index, index count |
| Material | 16 | Pipeline key, material binding key |
| Object | 32 | Geometry key, material key, transform key, flags, zero |
| Transform | 64 | Four columns of four floats |


Create with `vrx_renderer_table` between frames. Initial data covers every
record. With no data, produce all selected bytes before reading. Name the
allocation with `vrx_graph_table` as initialized or produced. Use
`vrx_graph_replace` for subsequent versions. Each indexed selection from
that table supplies a nonzero `generation` shared by the selected run.
Split runs at changes of occupant generation. A different occupant requires
a new generation and publication. Releasing the buffer retires its metadata
and device allocation together after the last submission fence. CPU
element descriptions are independent and optional.

The join verifies occupant generations and the pipeline layout even for
dead draws. Slot 0 addresses the selected payload allocation from byte
zero. Slot 1 addresses the per-view ordered records in frame storage.
Batches require identical payload backing. Submission compares the actual
payload binding and each offset with the frozen typed selection before
unmapping. Frame allocations keep their original reservation proofs.
Cancellation drops pins, sealed retries keep them, and a skipped graph
publishes no writes.

## Draw contract

Both draw payloads carry a `vrx_geometry_t` by value. Each buffer slice
specifies a handle, byte offset and positive byte size. The complete slice
must fit the buffer and dynamic ranges must be covered by current
reservations of the correct usage. Vertex offsets and nonzero strides are multiples of four.
For array draws leave the index slice and format zero and provide at least
`count * vertex_stride` bytes. Indexed draws need at least one complete
vertex and `count` aligned indices of format `VRX_INDEX_U16` or
`VRX_INDEX_U32`. The caller must match the pipeline stride and ensure
index values address complete vertices within the slice. Production replay
binds the index slice. First vertex and base vertex are zero. Index values and
vertex IDs are local to the bound vertex slice. Direct and single-command
draws use first index and first instance zero. Only compatible indexed
runs may select subranges using first index and first instance. Their
shaders must preserve application IDs across the entire run. The batching
permission below covers record-preserving splits and combinations only.
Recorded counts and capacities must be positive. Generated instance
counts and device draw counts may be zero. Unused run slots are all zero. See the [T2 audit](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/contracts.md#private-t2-decisions).

Set `instances` to a buffer slice within one current instance reservation.
Copy its one-based `instance_owner` unchanged even for a subrange.
For a block, add the element index to the first owner. An owner is local to
the allocation generation and is meaningful only with its storage slice.
The encoder authenticates the storage handle. The compiler checks the
complete slice against the original request and pipeline before culling
or batching. Adjacent reservations remain distinct after physical merging.
Ordinary storage never qualifies. The slice starts on a record boundary
and contains whole records for at least `instance_count` instances. Graph
draws inherit stride and owner from their named array and read exactly
the selected elements. A selected copy or compute result may replace those
bytes without changing the allocation layout or generation.
For both kinds of graph recording the compiler freezes each emitted draw's
geometry, counts, pipeline and material independently of T2. For each
emitted array draw it also copies the recorded model matrix in draw order.
Submission checks the effective bindings, including inherited ranges and
all 64 matrix bytes, before unmapping. A push sets the matrix for subsequent
array draws until another push, pipeline bind or pass boundary. An omitted
push is valid only when the inherited matrix matches the current draw
byte for byte. Explicit frames still require a matrix but keep no graph
draw snapshots.
A valid slice selected for another draw cannot replace the expected slice.
For each live graph render group the compiler freezes the cumulative number
of indexed inputs through that group from the ordered packets. Empty and
array-only groups carry the preceding count forward. At group end submission
must have consumed exactly that many complete inputs, with none partly
consumed, as well as the expected number of draws. This keeps the read on
the selected side of a scheduled overwrite even when the address stays valid.

Declare the same nonzero ID, byte stride and alignment on every indexed
pipeline that consumes the array. SDL takes this layout at registration
and stores it beside the native handle in `vrx_sdlgpu_pipeline_t`.
Vulkan uses the `instances` field on its description and borrowed entry.
Use an all-zero layout for array pipelines. The ID names the application's
shader interpretation. VRX compares all three fields independently of
logical ID flags. Stride is positive and preserves alignment. Record
boundaries are relative to the reservation origin, including when the slot
base is not divisible by the stride. Initialize every selected record.
For CPU records submission checks each actual byte address against
the original owner and bound pipeline while the writer mapping is live.
For generated records submission checks the payload and full permitted
ranges. Only the producer can guarantee the addresses written on device.

One cached range proof covers one owner, pipeline and effective payload
binding. A new binding invalidates the proof even if the offset stays the
same. Every record still needs a complete, aligned, selected address.
For CPU draws the frozen selection fixes the owner, first byte, count,
ID mode and sequence independently of the mapped table. Each address
must equal the first byte plus the input-local index times the bound
stride. Restart the index only at an input boundary. At each physical
draw, check the exact table destination and size and read from its
own staging source. A valid address elsewhere in the owner, a nonzero
unused word or a changed ID fails while the frame is still mapped.
Only a successful full validation publishes the pins and commands for
replay. A repeated walk of that same mapping is a profiling control.

Array draws retain one inline model matrix
and execute individually. Array shaders receive that matrix in vertex uniform
slot 0. Indexed shaders bind storage in vertex slots 0 (frame or resident application payloads) and 1
(instance records). Vertex uniform 0 supplies the uint32 base record. Fetch
record `base + gl_InstanceIndex`. Each record has four uint32 words.

| Indexed shader contract | Record words in order |
|---|---|
| Default | Absolute payload byte offset, zero, zero, zero |
| `VRX_GCMD_INDEXED_LOGICAL_IDS` | Absolute payload byte offset, logical sequence, instance within input, zero |

Use a pipeline that consumes the declared layout. The logical ID layout
preserves the original zero-based local ID even across splits. In a
generated run the logical input is the ordered stream. Its local IDs
can continue across command boundaries. Sequence IDs
are unique within a phase. Set `VRX_GCMD_INDEXED_BATCHABLE` only when the
shader uses the hardware instance ID solely to address records and combining
or splitting preserves all observable behavior. Shaders that observe the raw
ID must leave it clear. Side effects always keep their original draw.

[Indexed batch classes](src/rendering/compiler/class.h) compare pipeline and material,
then flags including shader ID mode, payload binding and geometry. Frame
owners share a binding. A resident owner matches only itself. Compare both
full buffer slices, stride, index format and count. Input instance addresses
are gathered data. Class equality alone grants neither movement nor batching.

For validated direct indexed packets with one instance, zero depth and
identical batchable flags, payload binding and geometry, adjacent state
keys suffice. The interval can still contain different pipelines and
materials. The frame-wide proof requires frame payloads. Mixed frames
can prove eligibility per phase or per logical interval when cuts are
present.
A failed proof uses full packet comparisons. Effects stay isolated and no
batch crosses an interval end. All proofs expire at recompilation.

[Work](WORK.md#fixed-order-grouping) schedules each ordered interval.
[Rendering](src/rendering/compiler/batch.h) supplies the cached state or full
class comparison, divisibility, isolation and instance limit. Work
chooses joins and splits, including partial packets, in both modes.
[Emission](src/rendering/compiler/batch.c) preserves packet and local instance
order, charges only host tables and accumulates the phase byte budget.
An array or generated draw occupies one isolated batch with no host table.
The optimized compiler combines adjacent permitted inputs of the same
class within one interval.
A singleton stays direct. SDL exposes the full uint32
instance-count domain. A smaller positive `max_instances_per_draw` can be set
before begin. The compiler splits permitted work at that limit, including
within one input when necessary. Both modes reject oversized indivisible
draws. Reference mode never combines inputs.

Low-level material indices identify immutable sets of texture and sampler pairs.
Supply the material table before begin. Changing a material binds
only changed contiguous slot runs. Matching matrix uniforms and full buffer
bindings persist across draws and phase boundaries. A new physical pass,
pipeline or shader layout invalidates all cached bindings. The shared validator checks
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

The private [array helpers](src/core/array.h) reserve space for one more
element by doubling from an initial 8 or 16, or reserve an exact count
including any end offset. Both reuse spare capacity. A failed reservation
leaves the array's pointer, capacity, count and live elements unchanged.
After success the owner uses the returned pointer and rebuilds any views.
If a later reservation fails, compilation keeps earlier capacity, clears
the command list and restores the sealed producer prefix for retry.

The renderer package builds as GNU C11. For both graph paths the
recording owns one reusable join block. The
[layout helper](src/core/layout.h) checks each column's alignment, size
and end offset before any growth. Alignment may not exceed that of
`max_align_t`. A join grows the block at most once,
clears only the active bytes and binds every view from the resulting base.
Views expire on the next join, even at unchanged capacity. A failed
resize leaves the previous allocation intact for a sealed retry.
Each declared work index has one [joined input](src/rendering/recording/declarations.h),
including empty renders and groups later culled. The declaration's kind
selects the render list, scheduled copy or scheduled dispatch. Use the
original declaration index even when recording and execution orders differ.
Only the separate frozen operations and draw records survive into submission.
Fresh graphs store work and version names together. Plan scratch holds
the larger of two full version index arrays and the largest single
group's operand list. Only schedules with transients need the final
column of one input per version.

Standalone allocation tests can initialize a ring with `vrx_gring_allocator_init`,
start a generation with `vrx_gring_begin` and release with
`vrx_gring_allocator_fini`. Compilation needs a registry and its active
ring. The plan retains one layout and original request index per instance
array. Join writers before lookup, reset or finalization.

Each indexed pipeline declares two vertex storage buffers and a 4-byte
vertex uniform. Array pipelines accept a model matrix at vertex uniform slot 0.
Material samplers start at fragment slot 0 and must match the pipeline.

## Ordering and reference execution

For explicit frames declare 1–256 passes in execution order with distinct IDs 0–255. Each
declares one [color target](include/vrx/vrx_pass.h) (swapchain or offscreen), load
(clear, preserve or discard), store (store or discard) and RGBA clear value.
Preservation requires a preceding stored result on that target. Each explicit pass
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
sequence. The boundary separates the two sets of draws even when sorting
changes the first draw of the second set. Keep the cut between intervals.
The originally marked draw can then batch with a compatible predecessor
in its own interval. Mark observable draw effects with `VRX_SIDE_EFFECT`. Such draws
stay at their logical positions and execute individually. Sorting and
batching cannot cross these boundaries. These declarations constrain CPU
ordering only and introduce no GPU memory barrier.

Pass `VRX_COMPILE_OPTIMIZED` or `VRX_COMPILE_REFERENCE` to
`vrx_frame_compile`. Both use the same phase scheduler. Reference emits individual
draws (subject to the same device limit) and one copy per element in
reservation order. It also emits each scheduled copy
in dependency order. Within the pre-render interval, optimized compilation
groups partitioned writes by destination with stable reservation order
inside each buffer. Shared staging keeps reservation order.
It joins only forward-contiguous, four-byte-aligned source and destination
ranges with identical resource identities. It never reverses writes within a buffer or bridges
a gap, overlap or pass boundary. The backend checks each T2 upload
against whole requests in the frozen order. Instance validation
uses the original generated request indices in both modes. It checks every
record in the actual writer mapping, including reserved fields, layout and
typed instance ownership, even when generation checks run. The frozen
plan retains ordered input selections independently of generated bytes and
application memory. One 16-byte CPU entry per live indexed packet stores
the owner, logical ID mode, count, first offset and sequence. A separate
walk of ordered packets builds these entries during table allocation.
Submission advances a local counter across draw boundaries within a group.
The group boundary is independent of T2, batch cuts and
generated table sizes. Explicit frames retain one frame-wide check. Each record
must select the exact intended byte offset,
sequence and local ID, including across splits. Unused words must be zero.
Recompilation replaces the selections with the generated suffix. Cancellation
invalidates both. See the [two-view substitution tests](tests/integration.c).
The baseline also executes individual logical writes in a CPU reference
and checks their destination bytes against the replayed transfers. Never
reuse a compiled list after recompiling. Benchmark each mode from fresh inputs.

## Measurements

Read `list.stats` after a successful compile. Counts describe the T2 plan,
even if presentation is skipped. `declared_groups` counts all logical operations
before culling. `live_groups` counts the final schedule, one per render group
(including clears), device copy or dispatch regardless of merging, pass or
draw count. Both are zero for explicit frames and failed compiles. A fully
culled graph retains its declared count. Skipping acquisition retains both
counts but executes no work. `render_groups` counts live graph renders.
`render_passes`, `attachment_loads` and `attachment_stores` count physical
passes and their preserve actions, including explicit passes. Clears and
discards do not count as loads. These counts imply no device byte traffic.
Batches count runs combining multiple
draws. `dispatches` counts live compute commands. Changes count emitted
bindings, including rebinds and compute storage slots.
The `uploads` counters separate joined producer requests and useful bytes
from published entry bytes (including tails) and generated tables.
Fully culled graphs still report the joined reservations and their occupied
capacity, with zero entry bytes and zero records. Occupied staging counts
alignment holes within active partitions, excluding unused partition space.
Scheduled device copies are separate from all these counters.
Each live scheduled transfer and each slice request one logical copy, including each element of a block
and each generated instance table. Useful bytes exclude padding and gaps. Transferred
bytes sum T2 uploads including initialized tails and scheduled device copies. Peak bytes
cover occupied T1 packets, compiler references and scratch, phase ranges,
staging high water per active partition, upload records, any frozen
order indices, useful ranges, instance ownership entries, frozen selections, phase
plans, batch records, physical copy plans and T2 bytes. Graph frames count
the occupied graph arena, joined arrays and name indices, live physical declarations,
and the frozen sequence including original copy ranges, dispatch bindings and
per-draw geometry and array matrices. Setup plan storage is separate.
Temporary logical and graph analysis allocations are excluded, along with unused capacity, setup descriptors, stack,
allocator overhead and driver memory. The [graph experiment](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph.md#measurement-boundary)
tracks concurrent analysis storage separately, including unused capacity.
The [execution comparison](../../benchmarks/README.md#integrated-graph-execution)
measures private schedule publication within partition time and reports
reusable compiler capacities after a peak.
The [reuse probes](../../benchmarks/vrx/gpu/graph/README.md#plan-reuse)
count definition compilation, structural dependency construction, schedule
selection per root set and frame instantiation at separate call sites.
Count attempts, including rejected bindings. A compatible frame instantiates
once per compile attempt without building a schedule. Explicit replacement
starts a new revision. Measure setup storage separately from frame scratch
and persistent compiler capacity. Inspection stays outside timed frames.
`t1_bytes` includes each packet header
and its payload. Graph selection storage contributes to peak bytes separately.
Compile time includes joining, gathering, phase partitioning, local
ordering (including key generation), validation, batching and encoding.
The ten stage counters are exclusive elapsed nanoseconds within `compile_ns`.
Parallel stage times include dispatch and join. They measure wall time.
Ordering includes local compatibility proofs. Allocation stays serial.
The harness checks the sum against compilation and the outer `serial_ns` on
every trial. `other_ns` is the remainder of that serial interval, including
sealing, indexing useful ranges, bookkeeping and timer overhead. Stage
medians taken independently need not sum to the median trial.

The [recording comparison](../../benchmarks/external/README.md#recording-paths)
splits partition time using benchmark-only clocks. Fresh logical expansion
and compact dependency scheduling are separate calls. A reused frame
instantiates once and borrows the schedule. Both paths still join selections,
validate packets, order group spans and freeze draw state. In the single
offscreen pass control, graph work ID 1 identifies the group. Compare the
target, load, clear and store with the explicit pass and preserve the original
opcode and work ID for submission validation.

| Counter | Timed work |
|---|---|
| `gather_ns`, `partition_ns`, `sort_ns` | Gather references, state keys, layout facts and phase counts, then assign spans and order locally. Graph partition time includes frame-local analysis or plan binding checks, then live scheduling. Sorting includes uniqueness checks |
| `resolve_ns`, `validate_ns` | Snapshot pinned descriptors and device capabilities. For graphs join worker names and resolve version selections. Then check packet ranges, layouts and counts in worker order before phase partitioning |
| `batch_ns`, `allocate_ns`, `instance_ns` | Form phase plans, assign storage and freeze ordered selections, graph geometry, array matrices and group counts, then fill records |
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

The selected device supplies one monotonic nanosecond clock for the frame,
compiler stages and validation probes. Measure enclosing intervals in the
same clock domain (SDL uses `SDL_GetTicksNS`).
CPU frame time covers begin through submit including waits (through compile
in CPU tests). GPU time is measured independently with device timestamps
in the Vulkan demo test. CPU-only runs report GPU time as unavailable.
No fence or presentation wait is used as a GPU duration.

## API documentation

Generate the HTML reference for both modules from the repository root
with Doxygen and Python 3.9 or later. The [Markdown filter](doc_links.py)
keeps links to sources and reports relative to the generated HTML.

```sh
doxygen vendor/vrx/Doxyfile
```

The entry point is `docs/vrx-doxygen/html/index.html`.

Encoder calls copy the typed payload and fail on exhaustion, invalid
metadata, stale identities or a sealed generation. Do not mutate VRX storage.

## Tests

Run [tests/run.sh](tests/run.sh) from the repository root with Bash,
a GNU C11 compiler and pthreads. The runner treats warnings as errors.
Build the library with `bake rebuild vendor/vrx`. Direct source builds use
`-Ivendor/vrx/include`. The [Work checks](WORK.md#build-and-test) also
exercise the installed archive and an isolated C11 build.

### Graph and plan checks

```sh
VRX_TRACE_PROJECTIONS=1 bash vendor/vrx/tests/run.sh --portable
bash vendor/vrx/tests/run.sh
```

The first command runs with a test device and no native SDKs. Compare the
[projection traces](tests/support/projection.h) across revisions for
each root choice. Require identical live work IDs in order, pass, phase,
declaration index, copy cut and sorted pairs with combined reasons, or
the exact rejection diagnostic. The [projection controls](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/specialization.md#graph-projections)
include a cycle whose witness changes if parallel edges are merged early.

| Tests | Checks to preserve |
|---|---|
| [Logical](tests/logical.c), [graph](tests/graph.c) and [plans](tests/plans.c) | Public headers, coverage through inherited gaps, liveness, storage hazards, shuffled schedules and [consumer-first recording](tests/support/variable_work.h). Match public and compact schedules, including failures. Compare A, B, empty, A with fresh builds. Reject conflicting fourth roots and reacquire the saved revision. |
| [Arrays and joins](tests/arrays.c) | Inject allocation failure during graph growth, bridging, transient binding and draw-list construction. Undo a blocked trial and restore the structural order after parallel edges. Check overflow, preserved data and capacity, rollback, relocation on sealed retry, wrong operation kinds, the 65,536-group limit and reuse for empty frames. |
| [Work allocation failures](tests/work/allocations.c) | Fail every positive request in a compile with ten storage decisions. Require empty failure results, an intact earlier plan and a successful retry. |
| [Reference counts](tests/refcount.c) and [temporal selection](tests/temporal.c) | Saturation, rollback, cancelled edits and concurrent destruction. Shuffle requests, exceed independent budgets, enforce deadlines and deliver completions out of order. |

The second command adds the SDL test device and requires SDL3 development
files and pkg-config. It runs without a display, GPU or Flecs. The
[reuse test](tests/reuse.c) checks one call to `vrx_build_render_projections`
and one declaration pass per plan build. It checks root seeding, hazard
resolution and region lifetimes once per choice, in order. Frame reuse
calls `vrx_instantiate` without rebuilding the graph. The test covers up
to 10k draws, changing instance counts and a read across an overwrite.
It fails the second compact allocation after its inspection graph has
staged and exercises the previous plan in both compilation modes.

| Additional suites | Checks to preserve |
|---|---|
| [Dynamic lists](tests/dynamic.c), [elements](tests/elements.c) and [managed frames](tests/renderer.c) | Four workers versus fresh recording through growth, shrinkage, empty lists and replacement. Check ranges and overwrites, independent revisions, stale handles and generations, rejected frames, cancellation and delayed completion across all slots. |
| [Stream](tests/stream.c), [integration](tests/integration.c) and [replay](tests/replay.c) | Reject overlapping claims, over-budget suffixes, dead duplicate sequences and wrong bindings. Verify slot strides, quota reset, joined views, generated table replacement, empty submissions, ordered geometry, expanded instances and bytes in both modes. |
| [Planning](tests/planning.c), [copies](tests/copies.c) and [compute](tests/compute.c) | Check empty groups, partial inputs, splits, cuts across dead groups, executor rejection before sealing, joined failure, rollback and byte-identical retry. Reject corrupt ranges, pass order, missing dispatches and incorrect bindings. Retain both copy endpoints on failed waits. Check limits, retries and pipeline retirement. |
| [Transients](tests/transients.c) and [SDL doubles](tests/support/) | Check input columns after operand scratch, cancelled and failed bindings, skipped work, unfenced submission, allocation and fence ownership and delayed slot retirement. |

### Headless command checks

Both targets need SDL3, pkg-config and GNU binutils.
The second also needs Vulkan headers. Neither requires a GPU, display
or timing threshold. Vulkan recording uses test doubles without a loader
or driver and ends before queue submission.

```sh
bash vendor/vrx/tests/run.sh --equivalence
bash vendor/vrx/tests/run.sh --vulkan-commands
```

1. Decode actual T2 commands, selections, shader IDs, bindings, tables,
   effects and cuts. Check [feasible traces](../../docs/work-equivalence.md#observation-boundary)
   across explicit frames, fresh graphs and reused plans in both modes
   and multiple worker layouts. Count structural failures once at setup.
   [Corrupt](tests/equivalence/faults.c) mapped records, offsets, owners,
   sequences, local IDs, reserved words, draw bases and ID modes. Require
   rejection before publication, restore and validate again before replay.
2. Check [command bounds](../../docs/work-equivalence.md#compiler-command-counts)
   and [counters](#measurements) independently of legality. Count each
   draw fragment and scheduled copy. At capacity two allow one excess
   optimized draw only for a separated repeat in unordered A B A, A B C A,
   split-middle and moving-cut cases. Check reference calls per input sequence at the device capacity.
3. For [Vulkan recording](../../docs/work-equivalence.md#vulkan-command-recording)
   the [observer](tests/vulkan_commands/observe.c) checks native
   passes, effective bindings, draw arguments, copy ranges and
   [dependencies](tests/vulkan_commands/dependencies.c) separately.
   Three indexed slots require three individual calls, one fixed call
   or one counted call according to the enabled capabilities.
4. Compare [orders, cuts, draws and binds](tests/exchange/compare.awk)
   for production, [exchange](tests/exchange/trials.c) and
   [selection](tests/exchange/select.h). Private trials may move entries
   only inside optimized unordered intervals. Cuts stay fixed, effects
   stay isolated and ties keep production order. Trial counts and bytes
   are local. Only emission accumulates the phase budget. Check independent
   field changes, capacity one, allocation failure and [retry](tests/exchange/packets.c).
   At capacity two, [free A B A](../../docs/work-equivalence.md#orders-and-commands)
   reaches two draws under either search. Only selection reaches three
   on free A B C A. Strict and reference controls keep the original orders.
5. Compare [index addressing at replay](#index-addressing-at-replay) on
   both backends. These assertions run separately from the policy reports.

Set `VRX_TEST_REPORTS` to a fresh absolute directory per target. Compare
each report with its own backend and policy control. For example, to
recheck the [shared scheduler](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/work-batches.md#matched-outcomes)
against the retained reports, run in Bash.

```bash
set -eo pipefail
out=$(mktemp -d)
for target in equivalence vulkan-commands; do
    VRX_TEST_REPORTS="$out/$target" bash vendor/vrx/tests/run.sh "--$target" > "$out/$target.log"
    for policy in production exchange select; do
        gzip -dc "docs/data/vrx-22/native/$target-$policy.log.gz" | cmp - "$out/$target/$policy.log"
    done
done
```

The private grouping and compact recording builds are in the
[archive](../../docs/benchmarks.md#restore-the-archive).
The [span checks](tests/prefix/packets.c) compare
packet offsets, lengths, exact cuts and retries without instance tables.
Run them alone with `bash vendor/vrx/tests/run.sh --prefix`. Use
`bash vendor/vrx/tests/run.sh --models` for CPU-only
[contiguity and view edits](../../docs/work-equivalence.md#contiguity-and-view-edits).
See the [original prefix mappings](../../docs/work-equivalence.md#work-on-typed-packets)
and [native trials](../../docs/work-equivalence.md#work-scheduling-on-unordered-draws)
for reproduction with the retired patches.

#### Index addressing at replay

The [addressing fixtures](tests/addressing/draws.c) compile each graph once.
Both replay paths use full submission validation and the same T2 and staging
bytes. Production binds the slice. A [private trial](src/rendering/backend/first_index.h)
binds byte zero for direct draws and sets the native first index to the
validated byte offset divided by the element width. Single indirect draws
and indexed runs bind the slice and keep their original arguments.

One [T2 binding](src/rendering/compiler/emit.c#L162) can serve direct →
indirect → direct. The trial keeps the selected slice separate from the
native binding. It starts each pass unbound and compares the buffer, width
and required byte offset at each indexed draw.

| Three draws in one pass | T2 index binds | Native slice binds | Native first-index binds |
|---|---:|---:|---:|
| Direct → indirect → direct on one nonzero slice | 1 | 1 | 3 |
| Direct draws at elements 0, 3 and 7 of one buffer | 3 | 3 | 1 |
| Change width, then change buffer at fixed width | 3 | 3 | 3 |

The [SDL GPU](tests/addressing/sdlgpu.c) and [Vulkan](tests/addressing/vulkan.c)
observers check each draw before checking counts. For the mixed case all
three draws must fetch bytes `[14, 20)` with 16-bit indices or `[28, 40)`
with 32-bit indices. Resolve the local vertex IDs, zero base vertex and
first instance, both instance records and payload selections from the
recorded arguments, bindings and uploads. Check logical IDs and the
index-only layout in both compile modes. Reject corrupt bindings, counts,
record bases, indirect offsets and mapped argument words before replay.
The [Vulkan run checks](tests/vulkan_commands/fixtures.c) also verify
individual, fixed and counted fetches on a nonzero slice under both paths.
These checks end at API recording. They do not execute device shaders.

The separate [device comparison](../../docs/benchmarks/first-index.md)
verified full images and effective addresses on both backends. First
index improved frame delivery for 10,000 packed resident meshes. Changing
the buffer or width on every draw prevented binding reuse. Given the
variable asteroid results and extra binds on mixed draws, production
keeps slice binding. The trial remains private to tests and benchmarks.

### Device execution

Run `bash vendor/vrx/tests/run.sh --gpu` for both native paths. This adds
`glslc`, Vulkan headers and loader, the Khronos validation layer, a display
with a resizable surface, SDL GPU with SPIR-V and a linker supporting
GNU `--wrap`. Use `--offscreen` for the two image builds without presentation.
Run with merging enabled and with `-DVRX_SEPARATE_PASSES`. Verify full
images, buffers, shader IDs, loads, sampler changes, batching, synchronization
and slot reuse against independent controls. Keep timing runs separate.

| Fixtures | Device observations |
|---|---|
| [Graphs](tests/support/graph_images.h) and [layouts](tests/support/instance_images.h) | Clears, two loads, empty and culled groups, inherited transforms and 16, 48, 64 and 80-byte records. Reject deleted, repeated or reordered groups, wrong bodies, missing pushes and swapped instance records before unmap. Restore commands and match full images and buffers. |
| [Copies](tests/support/copy_images.h) and [compute](tests/support/compute_images.h) | Intermediate pixels and values, preserved gaps, copy-only submissions, same-buffer dependencies and dispatch chains around a draw. Reject body and matrix swaps across overwrites and missing updates while mapped. Compare restored submissions with controls. |
| [Elements](tests/support/element_images.h) and [transients](tests/support/transient_images.h) | Keep both older readers alive across replacement and slot reuse. Check depth, camera changes, persistent-only image faults and incompatible layouts. Submit three frames before reading five buffers and two exports. Check pooling, culled binds and attachment substitutions. |
| [Tables](tests/support/table_images.h) and [visibility](tests/support/visibility_images.h) | Resident versus repacked inputs, pinned payload swaps, failed waits and skipped writes. Check uploaded and copied arguments, overwrites, direct and indirect commands, logical IDs, every defined word and full images for two frusta, empty draws and overflow across all slots. |
| [Temporal](tests/support/temporal_images.h) and [window](tests/support/compute_window.h) | Compare both views and an unconditional marker with repacking through resize, cuts, cancellation, failure, delayed publication and reuse. Force image loss and compare exports, increments and slot ownership. Exercise memory selection, borrowing and injected failures with synchronization validation. |

Run `bash vendor/vrx/tests/run.sh --windows` to compare complete presented
images on SDL GPU and Vulkan in both compile modes. The [window test](tests/windows.c)
needs SDL3, Vulkan with validation, `glslc`, X11 development files and an
X11 window manager that supports minimizing and restoring windows. Keep both
test windows visible on a standard RGB display. The test compares interleaved
draws with independently ordered frames and expected pixels, changes the live
window set and injects failed acquisition and release.

On devices with coherent host-visible device-local memory, run
`bash vendor/vrx/tests/run.sh --placement` for the additional offscreen
tests. These compile the generation checks and exercise every private
placement in both modes. The fixture checks versioned host and generated
ranges against the same expected layout, injects invalid instance ownership
during generation, mutates records and T2 ranges before submission, and
checks retry, cancellation after a partial write, a failed fence wait,
shader IDs, complete images and byte-for-byte storage readback across
three slots. The fixture rejects unsupported memory types, shared sources
for direct placement and insufficient additional staging. VRX-owned GPU
buffers support both transfer directions.

The [integrated comparison](../../benchmarks/external/README.md#integrated-controls)
uses the public frame contract with a borrowed SDL offscreen target and a
VRX-owned Vulkan offscreen target. Direct SDL, Vulkan and bgfx controls
own independent command streams and resource lifetimes. The [direct Vulkan reference](../../benchmarks/external/README.md#direct-vulkan-reference)
remains independent of both VRX backends.
