# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

VRX may reorder, combine or remove work only when it preserves the declared outputs and side effects. Recording order may vary across workers. The compiler must derive a legal execution order before optimizing it.

**Next → [6L. GPU execution efficiency and upload placement](#6l-gpu-execution-efficiency-and-upload-placement).**

| Scope | Progress | Evidence |
|---|---|---|
| 1–6K | Complete | [Completed milestones](TODO-DONE.md) |
| 6L | Ready | [6K.4 upload placement](docs/benchmarks/backends.md#upload-placement) |
| 7–9 | 7A follows 6L · later work pending | [Target architecture](docs/architecture.md#target-system-architecture) |
| 10–11 | GPU execution research pending the Milestone 9 baseline | [Design references](docs/research.md#gpu-generated-work) |

## Architecture and module boundaries

See the [target layout](docs/architecture.md#target-layout), [system architecture](docs/architecture.md#target-system-architecture), [module dependencies](docs/architecture.md#target-module-dependencies) and [compilation pipeline](docs/architecture.md#target-compilation-pipeline). Compare changes against the current [recording and ordering path](docs/architecture.md#current-recording-and-ordering), [upload path](docs/architecture.md#current-upload-path) and the [frame](docs/architecture.md#current-frame-lifecycle) and [buffer](docs/architecture.md#current-buffer-lifecycle) lifecycles.

Paths below are relative to `vendor/vrx/src/`. Move code as each responsibility changes and keep every milestone buildable.

| Module | Responsibility |
|---|---|
| `recording/` | Encoders, worker arenas and logical command packets |
| `compiler/` | Pass scheduling, phase ordering, batching, physical pass planning, copy coalescing and T2 emission |
| `resources/` | Registry, allocation, upload requests and retirement |
| `graph/` | Resource versions, dependencies, live work and lifetime analysis |
| `backend/` | Shared capabilities, validation and retirement with separate native synchronization and GPU execution |

Keep this section and the shared verification checklist in the active roadmap when archiving milestones.

## 6L. GPU execution efficiency and upload placement

**Requires completed [6K](TODO-DONE.md#6k-add-a-permanent-native-vulkan-backend).** Run before 7A to inform resource declarations and allocation planning. In the [6K.4 RTX 5080 runs](docs/vrx-6k4/core/summary.csv), bgfx recorded lower median GPU time than VRX Vulkan in all five matched and resident scenes. Resident asteroids took 58 vs 178 µs including uploads. [Direct Vulkan](docs/benchmarks/backends.md#upload-placement) reached 45 µs with mapped device-local staging, but CPU writes cost more and VRX also reads instance records during validation.

- [ ] Repeat the [five-path core matrix](#permanent-external-comparisons) on discrete and integrated GPUs. Separate matched and resident runs. Start with fixed bins for 50k asteroids, 1,000 draws and 4 MB of uploads. Keep the 6K.4 cached coherent VRX path and [direct Vulkan placement variants](docs/benchmarks/vulkan.md#staging-placement) as controls.
- [ ] Separate GPU upload and rendering intervals with timestamps. Isolate synchronization effects with paired, dependency-safe controls. Check probe overhead against whole-command-buffer timings. Measure CPU packing, validation, replay and submission, aggregate CPU, completed FPS, drained latency and tails.
- [ ] Vary native VRX placement independently for matrices (3.2 MB) and instance records (0.8 MB). Test mapped device-local staging for matrices with cached records, then for both. Compare bulk copies from cached host memory into mapped local staging and direct CPU writes to mapped GPU destinations where supported. Audit actual memory flags, host and GPU copy counts and bytes, and peak memory. Record unavailable variants per device.
- [ ] Test which checks can run during instance generation while preserving independent [submission validation](vendor/vrx/src/backend/validate.c). Verify rejection of corrupt records and invalid ranges, exact upload coverage, untouched gaps, shader IDs, full images, cancellation and fence-protected reuse in both compile modes. Account for direct writes separately from GPU copies.
- [ ] Quantify the remaining GPU gap per scene against direct Vulkan and bgfx after matching placement and useful work. Vary shader, binding and synchronization choices one at a time where possible. Document unmatched conditions and unresolved costs. Repeat candidate policies in both run orders and run the [shared checks](#implementation-and-verification-checklist).

**Done when** each workload has a measured placement decision for both GPU classes, with correctness, CPU cost, GPU time, memory and end-to-end results documented. Change defaults only for repeatable end-to-end gains. Carry verified range, mapping and lifetime requirements into 7A and 8.

## 7. Add dependency-driven scheduling and the render graph

**Follows [6L](#6l-gpu-execution-efficiency-and-upload-placement).** Verify each subsection in order. Preserve explicit sequencing for graph-free frames on both backends.

### 7A. Logical work and resources

- [ ] Define stable logical pass, phase, work and resource version IDs independent of declaration and execution positions. Allow consumers to name producers before recording. Define explicit edges and observable roots. Use the [6H graph inputs](docs/benchmarks/flecs.md#inputs-to-the-graph-design) for ownership, multi-view readers and simulation overlap. Keep publication and extraction joins outside VRX.
- [ ] Add logical copy and compute work alongside render passes. Declare buffer ranges and texture mip, layer and aspect ranges with stage and access intent. Cover vertex, index, uniform, storage, indirect, sampled, attachment and transfer access.
- [ ] Derive common accesses from geometry, materials and phase attachments. Require additional shader side effects to be declared. Track dependencies per pass or work group, splitting at necessary boundaries.
- [ ] Allow one logical operation to produce zero, one or many GPU commands. Declare all potential reads and writes, guaranteed outputs, ordering, effects, capacity, scratch requirements and required capabilities independently of the physical command count. Define which data remains valid when fewer records are written. Keep native command layouts and Work Graph node types out of the logical API.
- [ ] Test the declarations with a consumer named before a variable-length producer. Express an always-written count, a valid prefix bounded by capacity and observable overflow. Reuse this fixture in 9 to verify execution.

### 7B. Dependencies and liveness

- [ ] Introduce `graph/` for dependency analysis. Reject missing producers, ambiguous writes, undeclared reads and cycles with named diagnostics.
- [ ] Build dependencies for overlapping read-after-write, write-after-read and write-after-write hazards on shared storage. Allow independent compatible reads and disjoint ranges. Account for physical reuse when assigning versions to storage.
- [ ] Mark presentation, exports, readbacks and observable side effects as roots. Cull unreachable work, then topologically schedule live passes with deterministic ties. Preserve explicit sequencing for applications without a graph.
- [ ] Verify deterministic live sets and schedules under shuffled recording, including independent branches, partial writes and multiple versions.

### 7C. Compiler integration

- [ ] Feed live work and constraints into the existing scheduler. Assign physical phase positions after scheduling. Resolve attachment preservation from the selected version. Preserve strict order, phase cuts and batching permissions.
- [ ] Compare explicit frames with the existing oracle. Test two views sharing published data through the last reader, with independent visibility and ordering and fence-protected GPU references.

### 7D. Scheduled copies

- [ ] Place graph copies in their legal dependency intervals. Retain the single pre-render interval for explicit frames.
- [ ] Model partial buffer updates with explicit writable ranges. Allow copies to span padding only when initialized and exclusively owned by the update. Test that untouched gaps retain prior contents and producer dependencies.
- [ ] Apply the [sealed table optimization](docs/benchmarks/staging.md#planning-the-sealed-suffix) only within one dependency interval and one proven contiguous source and destination reservation. Test adjacent ranges separated by a consumer, distinct reservations and gaps against reference execution.

### 7E. Compute and synchronization

- [ ] Translate access transitions into SDL GPU and Vulkan synchronization where required. Start with one queue. Evaluate asynchronous compute only with supported queues, explicit cross-queue synchronization and measured overlap.
- [ ] Track GPU-generated buffer writes through later copies, shader reads and indirect argument reads. Verify indirect hazards at schedule level here and native indirect execution in 9. Test shuffled producers and consumers with overlapping and disjoint ranges.

### 7F. Integrated verification

- [ ] Compare graph and explicit execution at equal live work on both backends. Measure scheduling cost, work removed and graph-free overhead against 6L at equal placement. Retain the 6K control to isolate placement changes. Verify outputs and retirement. Run the permanent comparisons and shared checks.

**Done when** recording a draw before its culling dispatch and uploads produces a valid schedule. Test independent branches, partial overlaps, multiple versions, side effects, cycles and dead outputs.

## 8. Optimize physical passes and transient memory

- [ ] Use the final compiler schedule for lifetime analysis in `graph/`. Plan physical passes in `compiler/` and assign reusable allocations in `resources/`.
- [ ] Merge compatible logical render passes after scheduling. Check attachments, clears, loads, stores, resolves, sampling, side effects and synchronization. Preserve intermediate results where required.
- [ ] Compute first and last use after culling and scheduling. Include all queues and in-flight references. Keep frame allocations distinct from shorter-lived graph resources.
- [ ] Use known upload sizes after graph culling and scheduling to compare [adaptive staging quotas](docs/benchmarks/staging.md#changing-source-budgets) with fixed partitions at equal capacity. Measure planning cost, unused bytes, partition rejections, actual allocation failures and frame-time tails separately. Preserve the existing path for unknown demand.
- [ ] Pool compatible transient buffers and textures on SDL GPU and Vulkan. Compare output and peak memory with reuse enabled and disabled on each backend. Add physical memory aliasing only on backends that expose it and only when execution guarantees nonoverlapping lifetimes. Emit required reuse barriers.
- [ ] Report logical and physical pass counts, peak transient bytes, pool reuse and attachment traffic.

**Done when** overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs.

## 8B. Persistent render descriptions and incremental ECS updates

- [ ] Use the [6H crossover measurements](docs/benchmarks/flecs.md#incremental-extraction-and-replay) to compare persistent draw descriptions with frame-local recording after graph lifetime planning is available. Keep stable renderer handles independent of Flecs entity IDs.
- [ ] Define invalidation for geometry, material, pipeline and layout changes. Separate reusable state from per-view visibility, depth, transforms and ordering. Test migration, handle reuse and deferred retirement across in-flight frames.
- [ ] Replay the [clustered and scattered 6H updates](benchmarks/flecs/tools/patterns.py), including the 10–25% crossover. Compare full rebuilds, contiguous dirty ranges and dirty pages at several page sizes on both backends at equal useful work. Report tracking, migration and packing costs separately. Verify unchanged records and measure rebuild cost, memory, upload volume and total frame time. Expose changed ranges to graph scheduling and document which data should move to GPU tables in Milestone 9.

**Done when** incremental and full rebuilds agree across updates and multiple views, and measurements justify which persistent paths to retain.

## 9. Add GPU-driven rendering incrementally

- [ ] Expose indirect execution capabilities through the backend contract. Keep draw strategy selection in `compiler/` and persistent GPU table allocation in `resources/`.
- [ ] Build persistent geometry, material, object and transform tables. Upload changed ranges only. Allocate per-frame visibility, instance-index, draw-parameter and indirect argument buffers.
- [ ] Reuse the 8B update patterns and CPU baselines. Benchmark dense persistent tables and dirty-page uploads against individual range copies, CPU repacking and compute scatter where supported. Vary the fraction and clustering of changed records. Verify unchanged records and compare CPU time, GPU time, transfer bytes, copy count and scratch memory.
- [ ] Add indirect draw support to T2 and backend capability reporting. Verify CPU-generated arguments against direct and instanced rendering first.
- [ ] Add compute frustum culling and argument generation, then evaluate occlusion culling. Declare compute-write to indirect-read and shader-read dependencies. Run the 7A fixture with empty, partial, full and overflowing outputs. Check that visibility changes never expose stale records.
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

Use the [five-path runner and checker](benchmarks/external/README.md#integrated-controls) and the [6K.4 controls](docs/benchmarks/backends.md). Run the core matrix, threading and scaling experiments at 7, 8, 8B and 9. Repeat after changes affecting replay, synchronization or draw strategy. Retain direct Vulkan throughout. From 9 onward, compare GPU-generated work against matched compute and indirect controls on the same device. Verify useful work separately from physical command counts.

| Path | Question |
|---|---|
| Direct SDL GPU | What does SDL cost for the selected bindings and commands? |
| VRX through SDL GPU | What do recording, compilation, validation and replay add or save? |
| Direct Vulkan | What changes with explicit native command recording? |
| VRX through Vulkan | What does VRX add or save relative to direct Vulkan? |
| bgfx through Vulkan | How does an independent renderer perform on equivalent output? |

- **Core matrix.** Repeat the five 6I scenes with matched physical work, then allow resident geometry and grouping. Preserve strict UI order. Count logical inputs, native draws, instances, bindings, upload regions and bytes. Check full images against strict VRX and document legal work differences.
- **Upload placement.** Summarize regions and bytes by audited source and destination memory flag pair for each path. Compare the full breakdown with the selected baseline for that workload, path and device. Report changed or unknown placement separately from matched results. Keep the [6K.1 staging variants](docs/benchmarks/vulkan.md#staging-placement) as explicit controls.
- **Timing.** Reuse the [6I protocol](docs/benchmarks/external.md#method-and-limits) with fresh processes, one cold and four warm-up frames, 101 continuous and 101 individually drained frames. Alternate order and repeat small effects. Report P50/P95/P99, aggregate process CPU, preparation, renderer wall through submission, GPU timestamps, completed FPS, latency, setup, RSS and Vulkan allocations. Separate readbacks and validation runs. Flag short-series tails.
- **Counter overhead.** For small recording or replay differences that could change a T2 or backend decision, repeat the paired comparison in both orders with only the [per-draw counter](benchmarks/support/gpu/vrx_gpu_time.c) disabled. Keep timestamps and copy counters active. Verify equivalent work in separate audits and report whether the CPU ranking holds.
- **Threading experiment.** Keep single-thread controls. Compare VRX worker recording and compilation against bgfx encoders and render-thread modes at matched total CPU budgets. Count coordinator and render threads, measure queue waits, drain outstanding work and report aggregate CPU. Repeat with fixed competing simulation and report tick tails. Use the results to select worker policies by workload.
- **Scaling experiment.** Sweep 1k, 10k, 100k and 1M inputs for repeated, mixed and unique geometry. Record capacity, resolution, visibility and overdraw. Keep useful work matched at each size. Report unsupported points and allocation failures. Identify where preparation, recording, replay or GPU time takes over.
- **Evidence.** Pin revisions and record hardware, driver, shader binaries, build flags and limitations. Save fresh samples separately and link reports from the [benchmark index](docs/benchmarks.md). Investigate repeatable regressions against paired controls before changing defaults.

### Follow-ups from 6K

- [ ] Before enabling [first index or changing the indexed draw](docs/benchmarks/backends.md#addressing-and-t2), isolate the asteroid wall-time variation with fixed bins, alternating handles and widths, dynamic slices and both counter settings. Preserve the current slice control.
- [ ] On the next [large-scale comparison](docs/benchmarks/backends.md#scaling), measure SDL buffer tracking and collect clock telemetry for the long GPU intervals. Keep the 80 MB bgfx placement change separate.
- [ ] Recheck [secondary GPU presentation](docs/benchmarks/native-execution.md#reproduction-and-limits) when a Radeon-driven display is available. Both backends passed offscreen and failed presentation on the NVIDIA desktop with forced RADV.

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
| Resource contracts | `vendor/vrx/include/vrx/vrx_resource.h`, `vendor/vrx/include/vrx/vrx_buffer.h`, `vendor/vrx/include/vrx/vrx_geometry.h` |
| Resource management | `vendor/vrx/src/resources/registry.h`, `vendor/vrx/src/resources/registry.c`, `vendor/vrx/src/resources/bindings.{h,c}` |
| Recording and ordering | `vendor/vrx/src/recording/encoder.c`, `vendor/vrx/src/recording/packet.h`, `vendor/vrx/src/attachment.h`, `vendor/vrx/src/compiler/schedule.{c,h}`, `vendor/vrx/src/compiler/sort.c` |
| Allocation and instances | `vendor/vrx/include/vrx/vrx_gring.h`, `vendor/vrx/src/resources/frame_allocator.c`, `vendor/vrx/include/vrx/vrx_transforms.h`, `vendor/vrx/src/resources/transforms.c` |
| Uploads and copy coalescing | `vendor/vrx/src/resources/upload.{c,h}`, `vendor/vrx/src/compiler/coalesce.{c,h}` |
| Compiler and private T2 | `vendor/vrx/include/vrx/vrx_t2.h`, `vendor/vrx/src/compiler/plan.h`, `vendor/vrx/src/compiler/{compile,validate,batch,instances,emit}.c`, `vendor/vrx/src/vrx_t2.h`, `vendor/vrx/src/t2.c` |
| Native Vulkan backend and controls | `vendor/vrx/include/vrx/vrx_vulkan.h`, `vendor/vrx/src/backend/vulkan/internal.h`, `vendor/vrx/src/backend/vulkan/{device,target,renderer,descriptors,submit,replay}.c`, [direct reference](benchmarks/external/vulkan.c), [runner and checker](benchmarks/external/native.py) and [native audit](benchmarks/support/gpu/external_audit.h) |
| Shared renderer and execution | `vendor/vrx/include/vrx/vrx_backend.h`, `vendor/vrx/src/renderer.c`, `vendor/vrx/src/backend/{device.h,internal.h,submit.c,validate.c}` |
| SDL backend | `vendor/vrx/include/vrx/vrx_sdlgpu.h`, `vendor/vrx/src/backend/sdlgpu/internal.h`, `vendor/vrx/src/backend/sdlgpu/{renderer,submit,replay}.c` |
| Flecs experiments | [Application and file map](benchmarks/flecs/README.md#experiment-code), [runner](benchmarks/flecs/tools/run.sh), [replay checks](benchmarks/flecs/tools/vrx_flecs_audit.c), [simulation kernel](benchmarks/support/simulation/vrx_simulation.h), [shared grid assets](benchmarks/support/gpu/vrx_gpu_assets.h) and [timestamp layer manifest](benchmarks/support/gpu/vrx_timing.json) |
| Five-path measurements | [Matrix and checker](benchmarks/external/integrated.py), [stage probes](benchmarks/external/probes.c), [timestamp layer](benchmarks/support/gpu/vrx_gpu_time.c), [placement](benchmarks/support/gpu/placement.h), [build and experiments](benchmarks/external/build.sh), [shader IDs](benchmarks/external/ids.sh), [bucket test](benchmarks/external/test_placement.c) and [negative tests](benchmarks/external/test_samples.py) |
| External comparisons | [Workloads and dependencies](benchmarks/external/README.md), [runner](benchmarks/external/run.sh), [ownership comparison](benchmarks/external/ownership.sh), [sample checks](benchmarks/external/samples.py), [paired checks](benchmarks/external/paired.py) and [shared SDL draws](benchmarks/support/gpu/direct_draw.h) |
| Examples | [Standalone](examples/triangle/src/main.c), [Flecs](examples/flecs_instancing/src/main.c), [static mesh](support/rendering/triangle.h), [backend selection](support/rendering/example.h) and [shared pipelines](support/rendering/pipelines.h) |
| Correctness | [Suite runner](vendor/vrx/tests/run.sh), [test sources](vendor/vrx/tests/) and [fixtures and replay oracle](vendor/vrx/tests/support/) |
| Performance | [Instructions](benchmarks/README.md), [runner](benchmarks/run.sh), [CPU](benchmarks/vrx/cpu/), [GPU](benchmarks/vrx/gpu/), [instrumentation](benchmarks/support/) and [analysis](benchmarks/tools/) |

- Check dependency direction against [the architecture](docs/architecture.md). Verify consumers can use the migrated public API without private include paths. Update the design when boundaries change.
- Remove superseded files and update the file map above, build inputs, test commands and baseline scripts after each move.
- Keep the [test commands](vendor/vrx/README.md#tests) current as compilation units change. Run the recording, compiler, phase planning, backend, resource, upload, coalescing and replay suites with warnings as errors, including the portable device and `--gpu` image and Vulkan lifetime tests, plus new graph tests when available.
- From the repository root, run `bake rebuild` after public header changes and `bake rebuild -r` for recursive builds. Rebuild both [examples explicitly](AGENTS.md#compile) for full integration. Run configured lint and type checks and smoke-test both examples on SDL GPU and native Vulkan from 6K onward. Run `bash benchmarks/run.sh --gpu` for the CPU baseline, image comparison and timestamps.
- Complete the [performance comparison](#performance-and-regression-tracking), document unresolved regressions and link follow-up tasks. Remove superseded contracts and update examples before closing each milestone.
