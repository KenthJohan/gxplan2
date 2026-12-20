# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

VRX may reorder, combine or remove work only when it preserves the declared outputs and side effects. Recording order may vary across workers. The compiler must derive a legal execution order before optimizing it.

**Next → [7E. Compute and synchronization](#7e-compute-and-synchronization).**

| Scope | Progress | Evidence |
|---|---|---|
| 1–6K | Complete | [Completed milestones](TODO-DONE.md) |
| 6L | Complete | [Verification](TODO-DONE.md#6l-gpu-execution-efficiency-and-upload-placement) · [Device comparisons](docs/benchmarks/placement.md) |
| 7–8B | [7A](TODO-DONE.md#7a-logical-work-and-resources), [7B](TODO-DONE.md#7b-dependencies-and-liveness), [7C](TODO-DONE.md#7c-compiler-integration) and [7D](TODO-DONE.md#7d-scheduled-copies) complete · 7E ready | [Target architecture](docs/architecture.md#target-system-architecture) |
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

## 7. Add dependency-driven scheduling and the render graph

**Follows [6L](TODO-DONE.md#6l-gpu-execution-efficiency-and-upload-placement).** Verify each subsection in order. Preserve explicit sequencing for graph-free frames on both backends.

[7A. Logical work and resources](TODO-DONE.md#7a-logical-work-and-resources), [7B. Dependencies and liveness](TODO-DONE.md#7b-dependencies-and-liveness), [7C. Compiler integration](TODO-DONE.md#7c-compiler-integration) and [7D. Scheduled copies](TODO-DONE.md#7d-scheduled-copies) are verified. Use the [version and access contracts](vendor/vrx/README.md#logical-work-and-resources), [live schedule](vendor/vrx/README.md#dependencies-and-liveness), [graph compilation contract](vendor/vrx/README.md#graph-compilation) and [scheduled transfers](vendor/vrx/README.md#scheduled-copies) when extending execution. Keep version selection explicit through 7. Evaluate age and priority in [8C](#8c-evaluate-temporal-scheduling-and-frame-budgets).

### 7E. Compute and synchronization

- [ ] Define executable compute dispatches, including pipeline identity, group counts, buffer bindings and exact read and write ranges. Check device limits, queue support and buffer usage before replay. Keep referenced pipelines and buffers alive through completion.
- [ ] Replace [copy positions counted in render passes](vendor/vrx/src/resources/upload.h) with one ordered plan of live copies, dispatches and render groups. Freeze the plan for T2 emission and independent submission validation. Preserve the [entry upload log](docs/architecture.md#current-upload-path) and explicit frame path. Between two adjacent updates, dispatch a shader that reads the new first range and the old second range. Verify the copies stay separate even with zero render passes. Reject reordered or missing operations.
- [ ] Define [submission outcomes](vendor/vrx/src/backend/submit.c) when a [swapchain image is unavailable](docs/architecture.md#current-frame-lifecycle). On both backends, force acquisition to return no image in a graph with presentation, an independent buffer export and an observable compute effect. Execute the independent work exactly once or explicitly report what was skipped. Check readback, fence ownership and slot reuse against successful acquisition. Verify compute-only and copy-only graphs bypass acquisition.
- [ ] Extend [7D single-queue synchronization](TODO-DONE.md#7d-scheduled-copies) to dispatches, copies and draws on SDL GPU and Vulkan. Cover reads after writes, writes after reads and successive writes. Evaluate asynchronous compute only with supported queues, explicit cross-queue synchronization and measured overlap.
- [ ] Track GPU-generated buffer writes through later copies, shader reads and indirect argument reads. Verify indirect hazards at schedule level here and native indirect execution in [9](#9-add-gpu-driven-rendering-incrementally). Test shuffled producers and consumers with overlapping and disjoint ranges.

**Done when** reference and optimized execution on both backends match expected intermediate values, final bytes and images with clean synchronization validation. A skipped presentation cannot report an unexecuted export or effect as successful. Verify retirement and rerun the [7D controls](docs/benchmarks/scheduled-copies.md#scheduled-execution-checks) and [shared checks](#implementation-and-verification-checklist).

### 7F. Integrated verification

#### 7F.1 Graph construction and storage

After 7E, capture the unchanged implementation as the control. Vary one factor at a time. Keep CPU workloads in `benchmarks/` and extend the [7B graph checks](docs/benchmarks/graph.md#graph-checks) for correctness.

- [ ] Run a repeated-read workload on 7B (`d80e692`) and the control. Have one compute group produce a 60-byte vertex range and one observable render group read it in 1, 1k, 10k and 100k draws. Expect two live groups and one published dependency. Count expanded accesses, [internal edges](vendor/vrx/src/graph/dependencies.c), unique pairs and reserved edge bytes.
- [ ] At fixed draw count, vary group count, fan-in, fan-out and shared storage. Include small graphs, long chains, graphs with no duplicate edges and dense reuse.
- [ ] Compare [deduplication at publication](vendor/vrx/src/graph/graph.c) with combining edges as they are built. Test whether one stored edge per ordered pair suffices. Preserve exact range and stage information for validation and synchronization. Check combined dependency reasons, order across culled groups, disjoint and overlapping ranges, cycles and missing producers.
- [ ] Hold edge construction fixed. Compare current allocations, reusable arrays and a linear arena for CPU scratch. Measure cold growth, warmed reuse and retained capacity after a peak. Test reset after failure and retry. Keep published results valid through their last CPU reader and GPU references through completion.
- [ ] Compare indexed adjacency lists with compressed sparse row storage and selective bitsets for dense graphs. Include construction and rebuild costs. Separately test splitting frequently scanned fields into arrays against the current arrays of structs.
- [ ] Replay identical shuffled inputs in both run orders using the [extended CPU sampling protocol](benchmarks/README.md#cpu-baseline). Check live groups, dependency reasons, deterministic schedules and rejection diagnostics outside timing. Measure declaration expansion, dependency construction, culling, scheduling, publication and total wall time. Report P50/P95/P99, heap calls and peak used and reserved bytes in the [graph report](docs/benchmarks/graph.md).

**Done when** each comparison identifies a repeatable time or memory benefit and its tradeoffs, or documents why the control stays. Carry candidates into [7F.2](#7f2-integrated-execution) for end-to-end verification.

#### 7F.2 Integrated execution

- [ ] Compare each candidate from [7F.1](#7f1-graph-construction-and-storage) with its unchanged control at equal work. Verify synchronization, images and retirement on both backends. Decide which changes to retain from repeated measurements of frame time, aggregate CPU and memory.
- [ ] Compare explicit execution with an all-live graph at equal physical work on both backends. Then vary dead branches and shared producers across views independently. Measure scheduling time and memory, work removed and graph-free overhead against 6L at equal placement. Retain the 6K control to isolate placement changes. Verify outputs and retirement. Run the permanent comparisons and shared checks.

**Done when** recording a draw before its culling dispatch and uploads produces a valid schedule. Test independent branches, partial overlaps, multiple versions, side effects, cycles and dead outputs.

## 8. Optimize physical passes and transient memory

- [ ] Use the final compiler schedule for lifetime analysis in `graph/`. Plan physical passes in `compiler/` and assign reusable allocations in `resources/`.
- [ ] Merge compatible logical render passes after scheduling. Check attachments, clears, loads, stores, resolves, sampling, side effects and synchronization. Preserve intermediate results where required.
- [ ] Compute first and last use after culling and scheduling. Include all queues and in-flight references. Keep frame allocations distinct from shorter-lived graph resources.
- [ ] Plan [upload placement](docs/benchmarks/placement.md#fixed-asteroids) by producer and CPU read requirements. Verify compatible memory flags, mirrored offsets, alignment, host publication and completion before reuse. Budget additional staging, host copies and directly written bytes separately from GPU transfers. Exercise cancellation and partial writes across slots.
- [ ] Isolate the [6L direct matrix gains](docs/benchmarks/placement.md#placement-decisions) with prerecorded inputs and a separate live preparation control. Compare cached, matrix-local, bulk-local and matrix-direct on both GPU classes in reversed orders. Keep packing and validation timed, capture clocks and extend the run to check latency tails. Require identical images and coverage. Use completed throughput, CPU cost, tails and peak memory to decide placement.
- [ ] Use known upload sizes after graph culling and scheduling to compare [adaptive staging quotas](docs/benchmarks/staging.md#changing-source-budgets) with fixed partitions at equal capacity. Measure planning cost, unused bytes, partition rejections, actual allocation failures and frame-time tails separately. Preserve the existing path for unknown demand.
- [ ] Pool compatible transient buffers and textures on SDL GPU and Vulkan. Compare output and peak memory with reuse enabled and disabled on each backend. Add physical memory aliasing only on backends that expose it and only when execution guarantees nonoverlapping lifetimes. Emit required reuse barriers.
- [ ] Report logical and physical pass counts, peak transient bytes, pool reuse and attachment traffic.

**Done when** overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs.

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
| Dependencies and liveness | [Graph API](vendor/vrx/include/vrx/vrx_graph.h), `vendor/vrx/src/logical.h`, `vendor/vrx/src/graph/{internal.h,dependencies.c,graph.c}` and [graph tests](vendor/vrx/tests/graph.c) |
| Graph compilation | [Scheduling and packet checks](vendor/vrx/src/compiler/graph.c), [joined views](vendor/vrx/tests/integration.c), [managed pins](vendor/vrx/tests/renderer.c) and [image checks](vendor/vrx/tests/support/graph_images.h) |
| Resource contracts | `vendor/vrx/include/vrx/vrx_resource.h`, `vendor/vrx/include/vrx/vrx_buffer.h`, `vendor/vrx/include/vrx/vrx_geometry.h` |
| Resource management | `vendor/vrx/src/resources/registry.h`, `vendor/vrx/src/resources/registry.c`, `vendor/vrx/src/resources/bindings.{h,c}` |
| Recording and ordering | `vendor/vrx/src/recording/encoder.c`, `vendor/vrx/src/recording/packet.h`, `vendor/vrx/src/attachment.h`, `vendor/vrx/src/compiler/schedule.{c,h}`, `vendor/vrx/src/compiler/sort.c` |
| Allocation and instances | `vendor/vrx/include/vrx/vrx_gring.h`, `vendor/vrx/src/resources/frame_allocator.c`, `vendor/vrx/include/vrx/vrx_transforms.h`, `vendor/vrx/src/resources/transforms.c` |
| Uploads and copy coalescing | `vendor/vrx/src/resources/upload.{c,h}`, `vendor/vrx/src/compiler/coalesce.{c,h}`, [reservation checks](vendor/vrx/tests/coalesce.c) |
| Scheduled copies | [Transfer positions](vendor/vrx/src/compiler/graph.c), [validation](vendor/vrx/src/backend/validate.c), [submission tests](vendor/vrx/tests/copies.c), [logical fixture](vendor/vrx/tests/support/copies.h) and [GPU readbacks](vendor/vrx/tests/support/copy_images.h) |
| Upload placement | [Experiments and reproduction](benchmarks/external/README.md#gpu-intervals-and-upload-placement), [paired measurements](benchmarks/external/placement.py) and [slot readback tests](vendor/vrx/tests/support/placement.h) |
| Compiler and private T2 | `vendor/vrx/include/vrx/vrx_t2.h`, `vendor/vrx/src/compiler/plan.h`, `vendor/vrx/src/compiler/{compile,validate,batch,instances,emit}.c`, `vendor/vrx/src/vrx_t2.h`, `vendor/vrx/src/t2.c` |
| Native Vulkan backend and controls | `vendor/vrx/include/vrx/vrx_vulkan.h`, `vendor/vrx/src/backend/vulkan/internal.h`, `vendor/vrx/src/backend/vulkan/{device,target,renderer,descriptors,submit,replay}.c`, [direct reference](benchmarks/external/vulkan.c), [runner and checker](benchmarks/external/native.py) and [native audit](benchmarks/support/gpu/external_audit.h) |
| Shared renderer and execution | `vendor/vrx/include/vrx/vrx_backend.h`, `vendor/vrx/src/renderer.c`, `vendor/vrx/src/backend/{device.h,internal.h,submit.c,validate.c}` |
| SDL backend | `vendor/vrx/include/vrx/vrx_sdlgpu.h`, `vendor/vrx/src/backend/sdlgpu/internal.h`, `vendor/vrx/src/backend/sdlgpu/{renderer,submit,replay}.c` |
| Flecs experiments | [Application and file map](benchmarks/flecs/README.md#experiment-code), [runner](benchmarks/flecs/tools/run.sh), [replay checks](benchmarks/flecs/tools/vrx_flecs_audit.c), [simulation kernel](benchmarks/support/simulation/vrx_simulation.h), [shared grid assets](benchmarks/support/gpu/vrx_gpu_assets.h) and [timestamp layer manifest](benchmarks/support/gpu/vrx_timing.json) |
| Five-path measurements | [Matrix and checker](benchmarks/external/integrated.py), [stage probes](benchmarks/external/probes.c), [timestamp layer](benchmarks/support/gpu/vrx_gpu_time.c), [placement](benchmarks/support/gpu/placement.h), [build and experiments](benchmarks/external/build.sh), [shader IDs](benchmarks/external/ids.sh), [bucket test](benchmarks/external/test_placement.c), [SDL tracking probe](benchmarks/external/sdl-tracking.patch) and [negative tests](benchmarks/external/test_samples.py) |
| External comparisons | [Workloads and dependencies](benchmarks/external/README.md), [runner](benchmarks/external/run.sh), [ownership comparison](benchmarks/external/ownership.sh), [sample checks](benchmarks/external/samples.py), [paired checks](benchmarks/external/paired.py) and [shared SDL draws](benchmarks/support/gpu/direct_draw.h) |
| Examples | [Standalone](examples/triangle/src/main.c), [Flecs](examples/flecs_instancing/src/main.c), [static mesh](support/rendering/triangle.h), [backend selection](support/rendering/example.h) and [shared pipelines](support/rendering/pipelines.h) |
| Correctness | [Suite runner](vendor/vrx/tests/run.sh), [test sources](vendor/vrx/tests/) and [fixtures and replay oracle](vendor/vrx/tests/support/) |
| Performance | [Instructions](benchmarks/README.md), [runner](benchmarks/run.sh), [CPU](benchmarks/vrx/cpu/), [GPU](benchmarks/vrx/gpu/), [instrumentation](benchmarks/support/) and [analysis](benchmarks/tools/) |

- Check dependency direction against [the architecture](docs/architecture.md). Verify consumers can use the migrated public API without private include paths. Update the design when boundaries change.
- Remove superseded files and update the file map above, build inputs, test commands and baseline scripts after each move.
- Keep the [test commands](vendor/vrx/README.md#tests) current as compilation units change. Run the recording, compiler, phase planning, backend, resource, upload, coalescing and replay suites with warnings as errors, including the portable device, `--gpu` image and Vulkan lifetime tests, `--placement` on compatible devices and new graph tests when available.
- From the repository root, run `bake rebuild` after public header changes and `bake rebuild -r` for recursive builds. Rebuild both [examples explicitly](AGENTS.md#compile) for full integration. Run configured lint and type checks and smoke-test both examples on SDL GPU and native Vulkan from 6K onward. Run `bash benchmarks/run.sh --gpu` for the CPU baseline, image comparison and timestamps.
- Complete the [performance comparison](#performance-and-regression-tracking), document unresolved regressions and link follow-up tasks. Remove superseded contracts and update examples before closing each milestone.
