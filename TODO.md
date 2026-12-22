# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

VRX may reorder, combine or remove work only when it preserves the declared outputs and side effects. Recording order may vary across workers. The compiler must derive a legal execution order before optimizing it.

**Next → [7H.2 Unified frame allocation and layout ownership](#7h2-unified-frame-allocation-and-layout-ownership).**

| Scope | Progress | Evidence |
|---|---|---|
| 1–6K | Complete | [Completed milestones](TODO-DONE.md) |
| 6L | Complete | [Verification](TODO-DONE.md#6l-gpu-execution-efficiency-and-upload-placement) · [Device comparisons](docs/benchmarks/placement.md) |
| 7 | [Dependency-driven scheduling and the render graph](TODO-DONE.md#7-add-dependency-driven-scheduling-and-the-render-graph) complete | [Integrated execution](docs/benchmarks/execution.md) |
| 7G | [Flecs render graph example](TODO-DONE.md#7g-flecs-render-graph-example) complete | [Paused images and root selection](docs/benchmarks/asteroids.md) |
| 7H | [Generic instance data and unified frame allocation](#7h-generic-instance-data-and-unified-frame-allocation) · [7H.1](TODO-DONE.md#7h1-isolate-the-command-validation-regression) verified · [7H.2](#7h2-unified-frame-allocation-and-layout-ownership) ready | [Validation history](docs/benchmarks/command-validation.md) · [Current indexed draw contract](vendor/vrx/README.md#draw-contract) |
| 8–8B | [8.1](#81-execution-plans-and-lifetime-analysis) follows 7H · [Persistent descriptions](#8b-persistent-render-descriptions-and-incremental-ecs-updates) pending [8](#8-optimize-physical-passes-and-transient-memory) | [Target architecture](docs/architecture.md#target-system-architecture) |
| 8C | [Temporal scheduling](#8c-evaluate-temporal-scheduling-and-frame-budgets) pending 8B | [Version selection and ownership](docs/architecture.md#target-temporal-scheduling) |
| 9 | GPU-driven rendering pending the 8B update baselines | [GPU-driven comparisons](#9-add-gpu-driven-rendering-incrementally) |
| 10–11 | GPU execution research pending the Milestone 9 baseline | [Design references](docs/research.md#gpu-generated-work) |

## Architecture and module boundaries

See the [target layout](docs/architecture.md#target-layout), [system architecture](docs/architecture.md#target-system-architecture), [module dependencies](docs/architecture.md#target-module-dependencies) and [compilation pipeline](docs/architecture.md#target-compilation-pipeline). Compare changes against the current [recording and ordering path](docs/architecture.md#current-recording-and-ordering), [upload path](docs/architecture.md#current-upload-path) and the [frame](docs/architecture.md#current-frame-lifecycle) and [buffer](docs/architecture.md#current-buffer-lifecycle) lifecycles.

Paths below are relative to `vendor/vrx/src/`. Move code as each responsibility changes and keep every milestone buildable.

| Module | Responsibility |
|---|---|
| `recording/` | Logical declarations, encoder arenas and typed command packets |
| `compiler/` | Pass scheduling, phase ordering, batching, physical pass planning, copy coalescing and T2 emission |
| `resources/` | Registry, allocation, upload requests and retirement |
| `graph/` | Resource versions, dependencies, live work and lifetime analysis |
| `backend/` | Shared capabilities, validation and retirement with separate native synchronization and GPU execution |

Keep this section and the shared verification checklist in the active roadmap when archiving milestones.

## 7H. Generic instance data and unified frame allocation

Follow [7G](TODO-DONE.md#7g-flecs-render-graph-example) (`6372011`) before [8.1](#81-execution-plans-and-lifetime-analysis). Applications and shaders define indexed instance data. VRX owns allocation, addressing, layout compatibility and validation of each draw's selected records. Keep the inline matrix for non-indexed array draws unchanged. Migrate callers with each contract change and run the [applicable shared checks](#implementation-and-verification-checklist) for each subsection.

**Milestone 7H is done when** all four subsections are verified, one allocation API handles all four kinds, and indexed rendering accepts application layouts without a fixed matrix requirement. Both backends must reproduce the reference outputs and reject invalid or substituted instance references before replay.

[7H.1 Isolate the command validation regression](TODO-DONE.md#7h1-isolate-the-command-validation-regression) verified. Use the [frozen matrix control](docs/benchmarks/command-validation.md#frozen-graph-control) for correctness in both modes.

For 7H.2 and 7H.3, pair optimized explicit frames on SDL GPU and Vulkan at 10k resident inputs with 64-byte matrices. Test unique meshes (10k draws) and one shared mesh (one batched draw). Within each workload, match images, physical draws, bindings, upload regions, bytes and placement. Repeat in both orders with both [counter settings](#permanent-external-comparisons). Measure compiler validation and whole submission validation separately with diagnostic walks disabled. [Vary validator code placement](docs/benchmarks/command-validation.md#independent-repeat) before attributing small differences to individual checks.

### 7H.2 Unified frame allocation and layout ownership

Requires 7H.1. Use the existing matrix payload and shader addressing as the integration control.

- [ ] Update the [allocation](vendor/vrx/README.md#frame-allocation) and [draw contracts](vendor/vrx/README.md#draw-contract), public types and [diagrams](docs/architecture.md#current-upload-path) first. Fold `vrx_renderer_transforms` into `vrx_renderer_alloc`. Define kind, count, byte stride and alignment for vertex, index, storage and instance arrays independently of physical buffer usage.
- [ ] Return one contiguous slice and one upload request per array. Preserve [bulk reservations](vendor/vrx/tests/uploads.c) of independent writes with per-element requests, useful lengths, zero tails and untouched gaps. Check arithmetic and capacity before committing either head or any request. Test concurrent writers and repeat the [small-write controls](#follow-ups-from-6l).
- [ ] Replace `vrx_transforms_t` and the matrix bitmap with typed ownership in the [frame allocator](vendor/vrx/src/resources/frame_allocator.c). Preserve reservation boundaries and generation identity in the [original log](vendor/vrx/src/resources/upload.h) through upload coalescing.
- [ ] Require an application-defined layout ID, stride and alignment contract on instance reservations and indexed pipelines, including managed and borrowed [SDL](vendor/vrx/include/vrx/vrx_sdlgpu.h) and [Vulkan](vendor/vrx/include/vrx/vrx_vulkan.h) tables. Keep logical-ID flags independent of payload layout.
- [ ] Replace indexed `transforms` with an instance slice. Check it against the reservation and pipeline for explicit frames and all graph packets, including culled groups. Declare the exact instance reads and preserve [copy](vendor/vrx/tests/support/copy_images.h) and [compute](vendor/vrx/tests/support/compute_images.h) updates to those bytes through the selected versions.
- [ ] Compare typed ownership with the [7H.1 matrix bitmap](docs/benchmarks/command-validation.md#matched-work) before changing matrix indices or shader addressing. Run the pinned 7G control alongside 7H.2 for both workloads, including a fresh batched timing baseline. Report validation times, ownership metadata bytes and lookup cost. Keep lookup probes separate and save the 7H.2 control for 7H.3.

**Done when** the matrix control preserves output, upload coverage and slot lifetimes. Reject ordinary storage and different layouts even at identical size, stride and alignment. Verify failed reservations consume no capacity and report metadata bytes and allocation cost.

### 7H.3 Instance addressing and independent validation

Requires 7H.2. Use the [paired matrix workloads](#7h-generic-instance-data-and-unified-frame-allocation) before changing payload size. Keep the [6K controls](#follow-ups-from-6k) for any change to the native indexed draw.

- [ ] Compare the saved 7H.2 matrix indices with absolute byte offsets while keeping typed ownership and validation rules unchanged. Verify equivalent decoded selections and save the byte-offset results before adding independent reference checks.
- [ ] Remove `VRX_TRANSFORM_BYTES` from VRX. Exercise mixed 16, 48, 64 and 80-byte payloads, subranges and nonzero slot bases in graphics and compute shaders. Check complete records relative to their reservation origin. For two 48-byte records with 16-byte alignment starting at byte 256, accept 256 and 304 and reject the aligned interior address 272.
- [ ] Preserve batch compatibility, ordering boundaries, per-input order, sequence and local IDs through combinations and splits. Compare inline and parallel output within each mode. Verify exact reference selection across sealed retries, cancellation and slot reuse.
- [ ] Freeze enough information to check each stored reference independently of the generated table and application memory. In the [two-view fixture](vendor/vrx/tests/integration.c), replace the first reference to record 0 with record 3 from the same allocation. Require rejection before unmap in both modes. Also test swapped references, invalid IDs, gaps, overflow, stale slices and obsolete revisions.
- [ ] At fixed byte addressing, measure the additional cost of freezing and checking the intended references against the preceding byte-offset results. Report retained metadata bytes. For each step and cumulatively against 7H.1, report compiler and submission validation, T1, T2 and generated table sizes, GPU intervals and completed throughput.

**Done when** both backends fetch the intended records in both modes, reject corrupted references and preserve the selected graph reads. Document the addressing decision and any encoding changes.

### 7H.4 Compact asteroid data and integrated verification

Requires 7H.3. Compare a 16-byte position, rotation and scale record with the [7G matrices](docs/benchmarks/asteroids.md) using the same addressing, scene and camera.

- [ ] Define how the vertex and [arrow shaders](support/rendering/shaders/arrows.comp) receive the [resize-dependent projection](examples/flecs_render_graph/src/main.c). Compare paused images against the matrix control on the same device, including wide and tall windows. Repeat [arrow alignment, root toggles, population changes, skipped presentation and slot reuse](benchmarks/vrx/gpu/asteroids/controls.c) on both backends.
- [ ] With graph inspection disabled, measure extraction, compilation, submission validation, GPU execution and completed throughput separately. Account for payload, motion, projection, generated tables and native transfers. At 96 asteroids the payload alone falls from 6,144 to 1,536 B. With 16-byte generated records the reference table still costs 1,536 B.
- [ ] Verify all callers, shared shaders, examples, tests and benchmark tools use the new contracts. Run the [shared checks](#implementation-and-verification-checklist). Save a reproducible 7H control for [8.1](#81-execution-plans-and-lifetime-analysis) with T2, generated tables and decoded references in both modes.

**Done when** both layouts reproduce the scene and overlay across resize and root changes, the measurements isolate payload savings from addressing costs, and the 8.1 controls can be rerun.

## 8. Optimize physical passes and transient memory

Requires [7H](#7h-generic-instance-data-and-unified-frame-allocation). Use [7F.2](TODO-DONE.md#7f2-integrated-execution) (`74f110c`) as the historical control and verified 7H as the immediate baseline. Preserve the final live order, observable effects and explicit frame path. Run the [applicable shared checks](#implementation-and-verification-checklist) for each subsection.

**Milestone 8 is done when** all five subsections are verified, overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs and effects on both backends.

### 8.1 Execution plans and lifetime analysis

See [7G's public API observations](docs/benchmarks/asteroids.md#public-api-observations-for-81) for the extra analysis required by inspection and the distinction between active ranges, entry uploads and registered capacity.

- [ ] In `compiler/`, map the [live operation sequence](vendor/vrx/src/compiler/graph.c) to physical passes. Preserve each group's work ID, phase boundaries, attachment actions and draw count for independent submission validation. Keep one physical pass per live render group in this step.
- [ ] In `graph/`, compute first and last use from the final schedule while expanded accesses are available. Reuse [compact publication](vendor/vrx/src/graph/execution.h). Cover inherited byte ranges, texture subresources, entry values, shared readers, dead branches and roots consumed at exit. Distinguish graph lifetimes from frame allocations and fence retirement. Account for all queues in use, currently one.
- [ ] Check intervals against independent expectations using [partial updates and overlaps](vendor/vrx/tests/graph.c) and [interleaved views](vendor/vrx/tests/integration.c). Compare both compile modes with 7F.2, including parallel emission, sealed retries and rejection of swapped group identities.
- [ ] Before comparing memory, strengthen the [execution checker](benchmarks/vrx/gpu/graph/check.py) with independent capacity and peak checks. Reject zero retained span or graph capacity after the 100k peak and a tenfold inflated builder reservation even when both backend rows agree.
- [ ] Measure added planning time, concurrent scratch and retained capacity on [100k repeated reads and 128 unique pairs](docs/benchmarks/execution.md#publication-and-frame-cost). Keep the [10k resident graph versus explicit](docs/benchmarks/execution.md#live-work-and-entry-uploads) control. Separate declaration matching, access expansion and lifetime analysis within partition time.

**Done when** intervals match the reference and outputs, diagnostics and retirement remain unchanged. Within each mode, require byte-identical T2 and generated tables against 7H. Compare unchanged encodings byte for byte with 7F.2 and changed encodings by decoded operands and references on the matched matrix workload. Leave merging and pooling disabled.

### 8.2 Physical render-pass optimization

Requires 8.1. Use the [validation measurements](docs/benchmarks/command-validation.md#attribution) to separate validation costs from replay.

- [ ] Merge compatible adjacent render groups after scheduling. Check attachments, clears, loads, stores, resolves, sampling, side effects and synchronization. Preserve required intermediate results. Test intervening copies and dispatches, empty groups and incompatible attachment actions.
- [ ] Start with the [three-group clear and load chain](vendor/vrx/tests/support/graph_images.h). Vary only physical grouping against three separate passes. Keep logical draw order and group identities independently verifiable even inside one pass. Reject missing, duplicated or swapped groups before replay.
- [ ] Recheck the [7F.2 view timings](docs/benchmarks/execution.md#live-work-and-entry-uploads) before using them as a baseline. Reverse scene order as well as build and backend order. Compare five and 32 warm-ups, record submission spikes separately and verify steady state before timing 101 frames. Preserve the evaluation samples and reproduction steps alongside the original results. Keep the four clearing views as a culling and sharing control.
- [ ] Compare merged and unmerged execution on SDL GPU and Vulkan in both modes. Check full images, buffer contents, effects and retirement. Count logical groups, physical passes and attachment loads and stores. Distinguish estimated traffic from measured device bytes.

**Done when** a compatible chain uses fewer physical passes, incompatible cases stay separate and both paths preserve outputs and corruption rejection. Report planning, submission, GPU time and completed throughput.

### 8.3 Transient resource ownership and pooling

Requires the lifetime intervals from 8.1 and physical pass boundaries from 8.2.

- [ ] Define ownership and allocation requirements for graph-created buffers and textures separately from borrowed images, persistent registrations and frame uploads. In `resources/`, assign compatible storage only after accounting for physical attachment use, synchronization and outstanding submissions.
- [ ] Pool compatible transient buffers and textures on SDL GPU and Vulkan. Compare output and peak memory with reuse enabled and disabled on each backend. Add physical memory aliasing only on backends that expose it and only when execution guarantees nonoverlapping lifetimes. Emit required reuse barriers.
- [ ] Test simultaneous readers, overlapping and disjoint lifetimes, incompatible allocations, cancellation, failed submission and delayed slot retirement. Verify that an exported result survives its last consumer.

**Done when** compatible disjoint resources demonstrate reuse, unsafe reuse is rejected and both backends match the unpooled reference. Report peak live bytes, allocated and retained capacity, pool hits and misses separately.

### 8.4 Upload placement and staging budgets

Use the scheduled demand from 8.1 and account for the memory budget of 8.3. Keep entry reservations for culled branches whenever any graph work survives. Measure them separately from generated records.

- [ ] Plan [upload placement](docs/benchmarks/placement.md#fixed-asteroids) by producer and CPU read requirements. Verify compatible memory flags, mirrored offsets, alignment, host publication and completion before reuse. Budget additional staging, host copies and directly written bytes separately from GPU transfers. Exercise cancellation and partial writes across slots.
- [ ] Isolate the [6L direct matrix gains](docs/benchmarks/placement.md#placement-decisions) with prerecorded inputs and a separate live preparation control. Compare cached, matrix-local, bulk-local and matrix-direct on both GPU classes in reversed orders. Keep packing and validation timed, capture clocks and extend the run to check latency tails. Require identical images and coverage. Use completed throughput, CPU cost, tails and peak memory to decide placement.
- [ ] Use known upload sizes after graph culling and scheduling to compare [adaptive staging quotas](docs/benchmarks/staging.md#changing-source-budgets) with fixed partitions at equal capacity. Measure planning cost, unused bytes, partition rejections, actual allocation failures and frame-time tails separately. Preserve the existing path for unknown demand.
- [ ] Repeat the [small-write controls](#follow-ups-from-6l) alongside allocator comparisons. Identify which demand is known before producers reserve storage and which becomes known only after scheduling.

**Done when** coverage, output and slot reuse agree with the controls and repeated measurements justify retaining or deferring each placement and quota policy.

### 8.5 Integrated verification

Requires 8.1–8.4.

- [ ] Compare the combined plan with 7H and the matched 7F.2 control. Disable merging, pooling and any new upload policy individually. Repeat in both orders on both backends at equal useful work. Recheck the 8.1 workloads, compatible attachment chain, independent and shared views, partially culled and fully culled graphs.
- [ ] Verify images, buffer contents, ordering, effects and retirement. Report logical and physical pass counts, attachment traffic, actual transfers, peak transient bytes, pool reuse and retained capacity alongside planning time, aggregate CPU, device intervals, completed throughput and latency tails.
- [ ] Run the [permanent external comparisons](#permanent-external-comparisons) and shared checks. Document regressions, decisions and limits before closing 8.

**Done when** the combined plan matches the control's outputs and effects on both backends and the measurements isolate each retained optimization's costs and benefits.

## 8B. Persistent render descriptions and incremental ECS updates

- [ ] Use the [6H crossover measurements](docs/benchmarks/flecs.md#incremental-extraction-and-replay) to compare persistent draw descriptions with frame-local recording after graph lifetime planning is available. Keep stable renderer handles independent of Flecs entity IDs.
- [ ] Define invalidation for geometry, material, pipeline and layout changes. Separate reusable state from per-view visibility, depth, transforms and ordering. Test migration, handle reuse and deferred retirement across in-flight frames.
- [ ] Establish ownership of persistent descriptions and completed outputs across frame generations. Test replacement while two views still read an older version, cancellation and release before slot reuse. Rebuild frame-local bindings and commands from current inputs.
- [ ] Repeat the [resident material comparison](docs/benchmarks/placement.md#native-vrx-and-bgfx) with the final allocator. Compare ordinary and producer-binned recording against persistent descriptions and bgfx at 10k inputs, 256 draws and equal upload volume. Check images and IDs. Separate grouping, packing, T1 bytes, compilation and replay from completed FPS.
- [ ] Replay the [clustered and scattered 6H updates](benchmarks/flecs/tools/patterns.py), including the 10–25% crossover. Compare full rebuilds, contiguous dirty ranges and dirty pages at several page sizes on both backends at equal useful work. Report tracking, migration and packing costs separately. Verify unchanged records and measure rebuild cost, memory, upload volume and total frame time. Expose changed ranges to graph scheduling and document which data should move to GPU tables in Milestone 9.

**Done when** incremental and full rebuilds agree across updates and multiple views, and measurements justify which persistent paths to retain.

## 8C. Evaluate temporal scheduling and frame budgets

**Requires [8B](#8b-persistent-render-descriptions-and-incremental-ecs-updates).** Test whether application-declared flexibility improves frame pacing over application scheduling at comparable quality. See the [target design](docs/architecture.md#target-temporal-scheduling). Keep the existing execution path as the default.

- [ ] Let applications mark a logical draw or work group as required, skippable or deferrable. Define priority independently of phase sorting. Specify request deadlines, per-reader maximum age, invalidation and permission to replace pending requests. Exercise a required main view, a skippable effect and a retained minimap or reflection update shared by two views.
- [ ] Select legal versions and their dependencies before recording selected work. Start with fixed intervals, then deterministic deadlines and priorities with stable ties. Test shuffled requests, starvation, bounded backlog, supersession and overload. Report missed deadlines and budget overruns even when required work alone exceeds the budget.
- [ ] Test first use, expiry, camera cuts, resize, resource replacement, cancelled and failed submissions, late completions and fence-delayed reuse on SDL GPU and Vulkan. Check strict draw order, required side effects and version identities against an independent frame-by-frame reference.
- [ ] Compare updating everything, application fixed intervals, application round-robin and VRX priority scheduling. Then vary only the use of measured CPU and GPU cost estimates. Replay identical input and load traces in both orders, including bursts and sustained overload. Use the [permanent comparisons](#permanent-external-comparisons) to measure overhead when the policy is disabled.
- [ ] Record completed frame intervals at P50/P95/P99, budget misses, scheduler wall time, process CPU, GPU time and retained bytes. Count requested, executed, skipped, deferred, superseded and pending updates. Report age distributions, maximum age and deadline misses. Verify selected images against the reference schedule and quantify visual error against full updates separately.

**Done when** both backends preserve required results and effects, respect declared freshness bounds and retire versions safely under overload. Retain a VRX policy only if it repeatedly reduces budget misses or tail frame times against the best application control at equal quality limits and comparable update rates. Document a decision to defer it otherwise.

## 9. Add GPU-driven rendering incrementally

Use the 8B baseline with temporal scheduling disabled. The 8C adoption decision is independent of GPU-driven execution.

- [ ] Expose indirect execution capabilities through the backend contract. Keep draw strategy selection in `compiler/` and persistent GPU table allocation in `resources/`.
- [ ] Build persistent geometry, material, object and transform tables. Upload changed ranges only. Allocate per-frame visibility, instance-index, draw-parameter and indirect argument buffers.
- [ ] Reuse the 8B update patterns and CPU baselines. Benchmark dense persistent tables and dirty-page uploads against individual range copies, CPU repacking and compute scatter where supported. Vary the fraction and clustering of changed records. Verify unchanged records and compare CPU time, GPU time, transfer bytes, copy count and scratch memory.
- [ ] Add indirect draw support to T2 and backend capability reporting. Verify CPU-generated arguments against direct and instanced rendering first.
- [ ] Add compute frustum culling and argument generation, then evaluate occlusion culling. Declare compute-write to indirect-read and shader-read dependencies. Run the [7A fixture](vendor/vrx/tests/support/variable_work.h) with empty, partial, full and overflowing outputs. Check that visibility changes never expose stale records.
- [ ] Select direct, instanced or indirect execution using capabilities and workload measurements. Evaluate bindless resources and meshlets separately on supporting backends.
- [ ] Extend the [6K direct Vulkan reference](TODO-DONE.md#6k1-direct-vulkan-reference) and permanent comparisons with multi-draw indirect and GPU-provided draw counts where supported. Compare GPU visibility against the [6H CPU controls](docs/benchmarks/flecs.md#visibility-and-reuse) on the same scenes. Retain the best verified compute and indirect path per workload as the control for 10 and 11.

**Done when** GPU-generated work matches the reference scene and improves measured frame time on the target workload.

## 10. Evaluate GPU-generated commands and dynamic state selection

**Requires the Milestone 9 indirect baseline.** Start with a [Vulkan device-generated commands](docs/research.md#gpu-generated-work) experiment on a supporting device. Keep the existing paths available on both backends.

- [ ] Reuse the same visible objects, packed geometry and shaders. Compare indirect draws grouped by the CPU with GPU-generated command sequences. Hold state fixed first, then vary pipeline and geometry binding changes independently on mixed and unique scenes.
- [ ] Check device limits and supported state changes. Verify empty, full and overflowing sequences, preprocessing dependencies and scratch reuse across in-flight frames. Audit selected pipelines, buffer ranges, shader-visible IDs, order and full images.
- [ ] Measure CPU grouping and replay, GPU generation, preprocessing and execution, temporary bytes and completed frame time using the [shared controls](#permanent-external-comparisons). Identify where reduced CPU work pays for the added GPU work.

**Done when** matched runs establish which workloads, if any, benefit over indirect rendering. Record the decision and measured limits. Adopt a compiler strategy only where repeated gains preserve observable behavior.

## 11. Evaluate GPU Work Graphs and dynamic work expansion

**Requires the Milestone 9 compute and indirect baseline.** Include 10 where supported. The frame graph owns external dependencies, synchronization and resource lifetimes. A [GPU Work Graph](docs/research.md#gpu-generated-work) may distribute work dynamically inside one logical operation.

- [ ] Choose a device and toolchain with verified support. Compare hierarchical visibility and LOD selection against an optimized sequence of compute dispatches and indirect draws on the same device. Vary expansion per visible object and keep simple frustum culling as a control.
- [ ] Match scene data, cameras, visibility rules, shaders where equivalent and memory budgets. Check visible IDs, LODs, output counts, side effects and images. Test empty and maximum expansion, overflow reporting, backing memory retirement and transitions to later readers. Keep strict painter order outside unordered node execution.
- [ ] Use the [shared controls](#permanent-external-comparisons) to measure CPU submission, GPU time, frame latency and throughput. Report intermediate traffic, peak scratch and backing memory, and occupancy where observable. Separate setup and initialization from steady-state cost.

**Done when** repeated comparisons with equivalent output justify adopting or deferring Work Graphs for the tested workloads. Record unsupported configurations and leave unmeasured comparisons open. Preserve the compute and indirect path.

## Permanent external comparisons

Use the [five-path runner and checker](benchmarks/external/README.md#integrated-controls), [6K.4 controls](docs/benchmarks/backends.md) and [6L device baselines](docs/benchmarks/placement.md). Run the core matrix, threading and scaling experiments at 7, 8, 8B, 8C and 9. Keep temporal scheduling disabled for these controls. Repeat after changes affecting replay, synchronization or draw strategy. Retain direct Vulkan throughout. From 9 onward, compare GPU-generated work against matched compute and indirect controls on the same device. Verify useful work separately from physical command counts.

| Path | Question |
|---|---|
| Direct SDL GPU | What does SDL cost for the selected bindings and commands? |
| VRX through SDL GPU | What do recording, compilation, validation and replay add or save? |
| Direct Vulkan | What changes with explicit native command recording? |
| VRX through Vulkan | What does VRX add or save relative to direct Vulkan? |
| bgfx through Vulkan | How does an independent renderer perform on equivalent output? |

- **Core matrix.** Repeat the five 6I scenes with matched physical work, then allow resident geometry and grouping. Report ordinary and producer-binned materials separately. Keep fixed asteroid bins alongside consecutive runs. Preserve strict UI order. Count logical inputs, native draws, instances, bindings, upload regions and bytes. Check full images against strict VRX and document legal work differences.
- **Upload placement.** Summarize regions and bytes by audited source and destination memory flag pair for each path. Compare the full breakdown with the selected baseline for that workload, path and device. Report changed or unknown placement separately from matched results. Keep the [6K.1 staging variants](docs/benchmarks/vulkan.md#staging-placement) as explicit controls.
- **Timing.** Reuse the [6I protocol](docs/benchmarks/external.md#method-and-limits) with fresh processes, one cold and four warm-up frames, 101 continuous and 101 individually drained frames. Alternate order and repeat small effects. Report P50/P95/P99, aggregate process CPU, preparation, renderer wall through submission, GPU timestamps, completed FPS, latency, setup, RSS and Vulkan allocations. Separate readbacks and validation runs. Flag short-series tails.
- **Counter overhead.** For small recording or replay differences that could change a T2 or backend decision, repeat the paired comparison in both orders with only the [per-draw counter](benchmarks/support/gpu/vrx_gpu_time.c) disabled. Keep timestamps and copy counters active. Verify equivalent work in separate audits and report whether the CPU ranking holds.
- **Threading experiment.** Keep single-thread controls. Compare VRX worker recording and compilation against bgfx encoders and render-thread modes at matched total CPU budgets. Count coordinator and render threads, measure queue waits, drain outstanding work and report aggregate CPU. Repeat with fixed competing simulation and report tick tails. Use the results to select worker policies by workload.
- **Scaling experiment.** Sweep 1k, 10k, 100k and 1M inputs for repeated, mixed and unique geometry. Record capacity, resolution, visibility and overdraw. Keep useful work matched at each size. Report unsupported points and allocation failures. Identify where preparation, recording, replay or GPU time takes over.
- **Evidence.** Pin revisions and record hardware, driver, shader binaries, build flags and limitations. Save fresh samples separately and link reports from the [benchmark index](docs/benchmarks.md). Investigate repeatable regressions against paired controls before changing defaults.

### Follow-up from 7F.2

[7H.1](docs/benchmarks/command-validation.md) completed the command validation investigation.

- [ ] Before reconsidering [combined-pair insertion](benchmarks/vrx/cpu/graph/pair.patch), add a rejection fixture with ordered edges B → A, C → A, A → B, A → C and a read by A of B's output. With declarations A, B, C, 7E reports A/B and insertion reports A/C. Require matching cycle diagnostics across the control and candidate, including public and compiler schedules.

### Follow-up from 7D

- [ ] Reuse the [SDL buffer tracking experiment](docs/benchmarks/scheduled-copies.md#scaling-and-sdl-tracking) to test whether faster lookup improves completed throughput at 100k and 1M unique draws. Compare stock SDL with an isolated build changing only the per-command-buffer lookup, through direct SDL and VRX. Keep commands, bindings and placement fixed. Check full images, native addresses and buffer retention through completion. Audit comparisons separately from uninstrumented timing. Repeat in both orders and report renderer wall time, process CPU, FPS and added memory before deciding whether to pursue an upstream change. Keep stock SDL for permanent comparisons.

### Follow-ups from 6K

- [ ] Before enabling [first index or changing the indexed draw](docs/benchmarks/backends.md#addressing-and-t2), isolate the asteroid wall-time variation with fixed bins, alternating handles and widths, dynamic slices and both counter settings. Preserve the current slice control.
- [ ] Recheck [secondary GPU presentation](docs/benchmarks/native-execution.md#reproduction-and-limits) when a Radeon-driven display is available. Both backends passed offscreen and failed presentation on the NVIDIA desktop with forced RADV.

### Follow-ups from 6L

- [ ] Before selecting a native push-constant path, repeat the [binding controls](docs/benchmarks/placement.md#shader-binding-and-synchronization-controls) in VRX on both devices. Capture clocks and isolate the Radeon 50k-draw timestamp sensitivity before attributing changes to shaders or barriers.
- [ ] At the next allocator comparison, repeat [small individual writes](docs/benchmarks/placement.md#cpu-regression-investigation) against slot-resolved bases and bulk reservations. Check the [7C recording and copy timings](docs/benchmarks/compiler-integration.md#recording-regression) with specialization held fixed. Separate recording from thread startup and replay. Recheck the four-worker transparent reference with persistent workers.

## Performance and regression tracking

Keep this section in the active roadmap. For each milestone, update the relevant [benchmark report](docs/benchmarks.md) and link the raw snapshot under the [retention policy](AGENTS.md#vrx-benchmark-retention). Compare matching workloads with both the preceding milestone and Milestone 1. Document changed measurement boundaries and missing data.

| Area | Report as instrumentation becomes available |
|---|---|
| CPU | Recording and compilation time per input draw, separate stage timings and total elapsed time |
| Commands | T1 bytes per input draw, T2 bytes per emitted draw, input draws per emitted draw |
| Memory | Peak working bytes and metadata bytes per allocation |
| Uploads | Useful bytes divided by transferred bytes, requested copies per emitted copy |
| Parallelism | Single-worker recording time divided by recording time with N workers |
| GPU | Command-buffer time, isolated copy throughput and CPU submission and wait times |
| Variability | Sample count, median, P95 and P99 where supported by raw samples |

## Implementation and verification checklist

For each milestone, update the library README and types first, then implementation, consumers and tests. Introduce modules as their responsibilities become concrete.

| Area | Files and callers |
|---|---|
| Public contracts | `vendor/vrx/include/vrx.h`, `vendor/vrx/include/vrx/vrx_renderer.h`, `vendor/vrx/include/vrx/vrx_gcmd.h`, `vendor/vrx/include/vrx/vrx_frame.h`, `vendor/vrx/include/vrx/vrx_encoder.h`, `vendor/vrx/include/vrx/vrx_pass.h`, `vendor/vrx/include/vrx/vrx_phase.h` |
| Logical work and versions | `vendor/vrx/include/vrx/{vrx_logical,vrx_texture}.h`, `vendor/vrx/src/recording/logical.c`, `vendor/vrx/src/resources/versions.{c,h}`, `vendor/vrx/src/resources/geometry.h`, [portable tests](vendor/vrx/tests/logical.c) and [visibility fixture](vendor/vrx/tests/support/variable_work.h) |
| Dependencies and liveness | [Graph API](vendor/vrx/include/vrx/vrx_graph.h), `vendor/vrx/src/logical.h`, `vendor/vrx/src/graph/{internal.h,execution.h,dependencies.c,graph.c}` and [graph tests](vendor/vrx/tests/graph.c) |
| Graph construction experiments | [Pinned builds and variants](benchmarks/vrx/cpu/graph/run.sh), [workloads](benchmarks/vrx/cpu/graph/run.c), [scratch and allocation probes](benchmarks/vrx/cpu/graph/workspace.c) and [sample checks](benchmarks/vrx/cpu/graph/check.py) |
| Integrated graph execution | [Pinned controls](benchmarks/vrx/gpu/graph/README.md), [frames](benchmarks/vrx/gpu/graph/run.c), [audits](benchmarks/vrx/gpu/graph/audit.h), [sample checks](benchmarks/vrx/gpu/graph/check.py), [buffer and image checks](vendor/vrx/tests/support/readback.h), [graph-free history](benchmarks/external/history.sh), [validation builds](benchmarks/external/validation.sh), [paired analysis](benchmarks/external/validation.py) and [validation probes](benchmarks/external/validation.c) |
| Graph compilation | [Scheduling and packet checks](vendor/vrx/src/compiler/graph.c), [joined views](vendor/vrx/tests/integration.c), [managed pins](vendor/vrx/tests/renderer.c) and [image checks](vendor/vrx/tests/support/graph_images.h) |
| Resource contracts | `vendor/vrx/include/vrx/vrx_resource.h`, `vendor/vrx/include/vrx/vrx_buffer.h`, `vendor/vrx/include/vrx/vrx_geometry.h` |
| Resource management | `vendor/vrx/src/resources/registry.h`, `vendor/vrx/src/resources/registry.c`, `vendor/vrx/src/resources/bindings.{h,c}` |
| Recording and ordering | `vendor/vrx/src/recording/encoder.c`, `vendor/vrx/src/recording/packet.h`, `vendor/vrx/src/attachment.h`, `vendor/vrx/src/compiler/schedule.{c,h}`, `vendor/vrx/src/compiler/sort.c` |
| Allocation and instances | `vendor/vrx/include/vrx/vrx_gring.h`, `vendor/vrx/src/resources/frame_allocator.c`, `vendor/vrx/include/vrx/vrx_transforms.h`, `vendor/vrx/src/resources/transforms.c` |
| Uploads and copy coalescing | `vendor/vrx/src/resources/upload.{c,h}`, `vendor/vrx/src/compiler/coalesce.{c,h}`, [reservation checks](vendor/vrx/tests/coalesce.c) |
| Scheduled copies | [Operation order](vendor/vrx/src/compiler/graph.c), [validation](vendor/vrx/src/backend/validate.c), [submission tests](vendor/vrx/tests/copies.c), [logical fixture](vendor/vrx/tests/support/copies.h) and [GPU readbacks](vendor/vrx/tests/support/copy_images.h) |
| Compute and synchronization | [Public dispatch](vendor/vrx/include/vrx/vrx_compute.h), `vendor/vrx/src/resources/compute.{c,h}`, [registration and validation](vendor/vrx/src/backend/compute.c), [Vulkan dispatch](vendor/vrx/src/backend/vulkan/compute.c), [CPU tests](vendor/vrx/tests/compute.c), [shader](vendor/vrx/tests/buffer.comp) and `vendor/vrx/tests/support/compute{,_images,_window}.h` |
| Upload placement | [Experiments and reproduction](benchmarks/external/README.md#gpu-intervals-and-upload-placement), [paired measurements](benchmarks/external/placement.py) and [slot readback tests](vendor/vrx/tests/support/placement.h) |
| Compiler and private T2 | `vendor/vrx/include/vrx/vrx_t2.h`, `vendor/vrx/src/compiler/plan.h`, `vendor/vrx/src/compiler/{compile,validate,batch,instances,emit}.c`, `vendor/vrx/src/vrx_t2.h`, `vendor/vrx/src/t2.c` |
| Native Vulkan backend and controls | `vendor/vrx/include/vrx/vrx_vulkan.h`, `vendor/vrx/src/backend/vulkan/internal.h`, `vendor/vrx/src/backend/vulkan/{device,target,renderer,descriptors,submit,replay}.c`, [direct reference](benchmarks/external/vulkan.c), [runner and checker](benchmarks/external/native.py) and [native audit](benchmarks/support/gpu/external_audit.h) |
| Shared renderer and execution | `vendor/vrx/include/vrx/vrx_backend.h`, `vendor/vrx/src/renderer.c`, `vendor/vrx/src/backend/{device.h,internal.h,submit.c,validate.c}` |
| SDL backend | `vendor/vrx/include/vrx/vrx_sdlgpu.h`, `vendor/vrx/src/backend/sdlgpu/internal.h`, `vendor/vrx/src/backend/sdlgpu/{renderer,submit,replay}.c` |
| Flecs experiments | [Application and file map](benchmarks/flecs/README.md#experiment-code), [runner](benchmarks/flecs/tools/run.sh), [replay checks](benchmarks/flecs/tools/vrx_flecs_audit.c), [simulation kernel](benchmarks/support/simulation/vrx_simulation.h), [shared grid assets](benchmarks/support/gpu/vrx_gpu_assets.h) and [timestamp layer manifest](benchmarks/support/gpu/vrx_timing.json) |
| Five-path measurements | [Matrix and checker](benchmarks/external/integrated.py), [stage probes](benchmarks/external/probes.c), [timestamp layer](benchmarks/support/gpu/vrx_gpu_time.c), [placement](benchmarks/support/gpu/placement.h), [build and experiments](benchmarks/external/build.sh), [shader IDs](benchmarks/external/ids.sh), [bucket test](benchmarks/external/test_placement.c), [SDL tracking probe](benchmarks/external/sdl-tracking.patch) and [negative tests](benchmarks/external/test_samples.py) |
| External comparisons | [Workloads and dependencies](benchmarks/external/README.md), [runner](benchmarks/external/run.sh), [ownership comparison](benchmarks/external/ownership.sh), [sample checks](benchmarks/external/samples.py), [paired checks](benchmarks/external/paired.py) and [shared SDL draws](benchmarks/support/gpu/direct_draw.h) |
| Examples | [Standalone](examples/triangle/src/main.c), [Flecs instancing](examples/flecs_instancing/src/main.c), [Flecs render graph](examples/flecs_render_graph/src/graph.c), [static mesh](support/rendering/triangle.h), [backend selection](support/rendering/example.h), [shared pipelines](support/rendering/pipelines.h), [velocity arrows](support/rendering/shaders/arrows.comp) and [smoke checks](examples/smoke.sh) |
| Correctness | [Suite runner](vendor/vrx/tests/run.sh), [test sources](vendor/vrx/tests/) and [fixtures and replay oracle](vendor/vrx/tests/support/) |
| Performance | [Instructions](benchmarks/README.md), [runner](benchmarks/run.sh), [CPU](benchmarks/vrx/cpu/), [GPU](benchmarks/vrx/gpu/), [instrumentation](benchmarks/support/) and [analysis](benchmarks/tools/) |

- Check dependency direction against [the architecture](docs/architecture.md). Verify consumers can use the migrated public API without private include paths. Update the design when boundaries change.
- Remove superseded files and update the file map above, build inputs, test commands and baseline scripts after each move.
- Keep the [test commands](vendor/vrx/README.md#tests) current as compilation units change. Run the recording, compiler, phase planning, backend, resource, upload, coalescing and replay suites with warnings as errors, including the portable device, `--gpu` image and Vulkan lifetime tests, `--placement` on compatible devices and new graph tests when available.
- From the repository root, run `bake rebuild` after public header changes and `bake rebuild -r` for recursive builds. Run `bash examples/smoke.sh` to [rebuild each example explicitly](AGENTS.md#compile) and exercise SDL GPU and native Vulkan. Run configured lint and type checks. Run `bash benchmarks/run.sh --gpu` for the CPU baseline, image comparison and timestamps.
- Complete the [performance comparison](#performance-and-regression-tracking), document unresolved regressions and link follow-up tasks. Remove superseded contracts and update examples before closing each milestone.
