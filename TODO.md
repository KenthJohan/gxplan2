# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

VRX may reorder, combine or remove work only when it preserves the declared outputs and side effects. Recording order may vary across workers. The compiler must derive a legal execution order before optimizing it.

**Next → [6K. Add a permanent native Vulkan backend](#6k-add-a-permanent-native-vulkan-backend).** Start with the direct Vulkan reference. Complete 6K before starting any part of 7.

| Scope | Progress | Evidence |
|---|---|---|
| 1–5 | Graph-free compiler complete | [Milestones](TODO-DONE.md#5-separate-batching-allocation-planning-and-t2-emission) |
| 6A–6F | CPU controls and optimizations verified | [CPU experiments](TODO-DONE.md#6a-benchmark-controls-and-hardware-profiling) |
| 6G | Verified through 6G.6 | [Integrated evaluation](TODO-DONE.md#6g6-integrated-regression-evaluation) |
| 6H | Verified | [Flecs integration](TODO-DONE.md#6h-flecs-and-vrx-integration-experiments) |
| 6I | Controls verified · [Two follow-ups](#6i-external-renderer-follow-ups) | [External renderer comparisons](TODO-DONE.md#6i-external-renderer-comparisons) |
| 6J | Verified | [Renderer ownership](TODO-DONE.md#6j-renderer-ownership-and-public-api-ergonomics) |
| 6K | Pending · required before 7 | [Native Vulkan and SDL GPU](#6k-add-a-permanent-native-vulkan-backend) |
| 7–9 | Pending · depends on 6K | [Target architecture](docs/architecture.md#target-system-architecture) |

## Architecture and module boundaries

See the [target layout](docs/architecture.md#target-layout), [system architecture](docs/architecture.md#target-system-architecture), [module dependencies](docs/architecture.md#target-module-dependencies) and [compilation pipeline](docs/architecture.md#target-compilation-pipeline). Compare changes against the current [recording and ordering path](docs/architecture.md#current-recording-and-ordering), [upload path](docs/architecture.md#current-upload-path) and the [frame](docs/architecture.md#current-frame-lifecycle) and [buffer](docs/architecture.md#current-buffer-lifecycle) lifecycles.

Paths below are relative to `vendor/vrx/src/`. Move code as each responsibility changes and keep every milestone buildable.

| Module | Responsibility |
|---|---|
| `recording/` | Encoders, worker arenas and logical command packets |
| `compiler/` | Pass scheduling, phase ordering, batching, physical pass planning, copy coalescing and T2 emission |
| `resources/` | Registry, allocation, upload requests and retirement |
| `graph/` | Resource versions, dependencies, live work and lifetime analysis |
| `backend/` | Shared capability contracts and separate SDL GPU and native Vulkan implementations of validation, synchronization and GPU execution |

Keep this section and the shared verification checklist in the active roadmap when archiving milestones.

## 6. Measure CPU optimizations independently

[6A–6J verified](TODO-DONE.md#6-measure-cpu-optimizations-independently). Keep the independent 6I follow-ups below separate from graph work.

### 6I. External renderer follow-ups

The [independent evaluation](docs/benchmarks/external.md#independent-evaluation) confirmed the controls needed for 6J. Both follow-ups remain ready.

- [ ] Add material ordering alongside mesh ordering for resident asteroid bins in direct SDL and bgfx. Alternate run order with identical instance storage. Verify matching images, 1,000 draws, 50,000 instances and one 4 MB upload per frame. Compare recording, total renderer time, GPU time and completed FPS across repeats before selecting a strategy.
- [ ] Add a separate correctness run for asteroid frames 49, 50, 99 and 100. Compare full images against strict VRX across all eight paths and check the 1,000 → 1,001 → 1,000 draw transition in automatic and consecutive VRX. Keep readbacks outside the throughput series.

## 6K. Add a permanent native Vulkan backend

**Depends on 6J. Blocks all of 7, including 7A.** Maintain native Vulkan and SDL GPU as supported backends for the same VRX renderer. Benchmark results guide optimization priorities. Backend support is unconditional.

The [resident asteroid comparison](docs/benchmarks/external.md#equivalent-images-with-resident-geometry) measured 180 µs of GPU time through VRX and SDL, 179 µs through direct SDL and 58 µs through bgfx in the first run. Shader, descriptor, storage and synchronization differences leave the cause open. Use unique geometry as a separate CPU submission control.

### 6K.1 Direct Vulkan reference

- [ ] Add an independent offscreen Vulkan path under `benchmarks/external/`. Start with one queue, three frames in flight and the same scene inputs, shader math, target, clear, resource contents and draw order as direct SDL. Match SPIR-V, binding layout, offsets and transfer regions where possible. Record every unavoidable difference.
- [ ] Start with the existing mesh-ordered resident asteroid bins. Compare 1,000 draws, 50,000 instances and one 4 MB upload. Keep the separate 6I material-order experiment at fixed matrix placement and the wraparound readbacks for frames 49, 50, 99 and 100. Apply each strategy's expected draw count, including the consecutive VRX transition.
- [ ] Repeat with 10k unique meshes on direct SDL and Vulkan. Hold residency, uploads and draw order fixed. Compare per-draw slice bindings with [packed geometry](docs/benchmarks/policies.md#vertex-and-index-rebinding). Test first index alone, base vertex alone and both together. Audit native binds and offsets separately from timing.
- [ ] On resident asteroids, compare descriptor updates with cached material and frame descriptor sets, varying each independently. Separately compare the per-draw instance record base in a uniform buffer versus a Vulkan push constant. Keep lookup math and instance placement fixed. Record required shader and pipeline layout differences.
- [ ] Vary other shader code, buffer placement and synchronization individually where controllable. Preserve required barriers. Check full images against strict VRX and run validation outside timed runs. Leave confounded results explicitly unresolved.

**Exit criterion.** A reproducible comparison shows which changes affect renderer wall time, GPU time and completed FPS, or bounds what remains unexplained. Publish timings and controls even if Vulkan offers no advantage.

### 6K.2 Shared renderer and backend contracts

- [ ] Define capabilities, device ownership, resource creation and imports, binding identity, frame slots, submission, cancellation and completion in the library README and types first. Separate common renderer lifetime from SDL-specific setup. Keep native objects in backend-specific entry points.
- [ ] Share recording, scheduling, batching, allocation planning, T2 emission and retirement rules. Specify diagnostics for unsupported capabilities. Keep backend selection independent of compile mode and worker count.
- [ ] Use 6K.1 to audit [private T2](vendor/vrx/src/vrx_t2.h). Compare the current stream with draw offsets, an instance record base in the indexed draw and resource sets in place of explicit sampler deltas and paired storage binds. Evaluate each separately. Identify which choices the backend can make with existing operands.
- [ ] Preserve full slice validation, binding invalidation and both instance record layouts. Test varied slice offsets and shaders that observe vertex and instance IDs. Allow address changes that alter raw IDs only when the shader contract explicitly permits them and observable results are preserved.
- [ ] Update architecture diagrams, public examples, benchmark callers and build inputs. Keep both managed and explicit execution available. Review public API changes before migration.

**Done when** the T2 audit records a decision and rationale for each alternative, SDL GPU passes the existing suites and both examples through the shared contracts, and portable compiler and resource interfaces have no SDL-specific requirements.

### 6K.3 Native Vulkan execution

- [ ] Implement `vendor/vrx/src/backend/vulkan/` with device and queue setup, offscreen targets, swapchain presentation and recreation, owned and borrowed resources, staging, pipelines, descriptors and command buffers. Start with one queue.
- [ ] Validate and replay the full graph-free T2 contract in reference and optimized modes. Cover uploads, attachment load and store behavior, binding changes, array and indexed draws, instancing, required barriers and fence retirement.
- [ ] Test stale handles, cancellation, retry, skipped presentation, partial failures, in-flight slot reuse, teardown and borrowed lifetimes. Exercise actual Vulkan execution with validation enabled separately from timed runs.

**Done when** both supported backends pass the same output and lifetime checks, both public examples run on each backend, and validation reports no unresolved errors.

### 6K.4 Integrated comparison and regression coverage

- [ ] Verify proposed T2 changes against the unchanged stream on both VRX backends using the 6K.1 scenes and matched direct controls. Compare T2 bytes, emission, validation, replay, native bindings, renderer wall time, GPU time and completed FPS. Check images and shader-visible IDs in both compile modes. Record whether each result justifies a shared encoding change, a backend-only optimization or retaining the baseline.
- [ ] Run the [permanent external comparisons](#permanent-external-comparisons) including threading and scaling. Compare both VRX backends on identical logical inputs and audited T2 work. Match direct controls to physical commands. Quantify setup, steady-state performance, CPU cost, GPU execution and memory.
- [ ] Compare paired results against unchanged controls in both orders. Investigate repeatable differences, retest shared fixes on both backends and record unresolved regressions with follow-ups. Publish raw evidence and limits.

**6K is complete when** 6K.1–6K.4 and the [shared checks](#implementation-and-verification-checklist) pass, both backends are documented and maintained, and the five-path comparison is reproducible. No speedup threshold is required. Only then start 7A.

## 7. Add dependency-driven scheduling and the render graph

**Requires completed [6K](#6k-add-a-permanent-native-vulkan-backend).** Verify each subsection in order. Preserve explicit sequencing for graph-free frames on both backends.

### 7A. Logical work and resources

- [ ] Define stable logical pass, phase, work and resource version IDs independent of declaration and execution positions. Allow consumers to name producers before recording. Define explicit edges and observable roots. Use the [6H graph inputs](docs/benchmarks/flecs.md#inputs-to-the-graph-design) for ownership, multi-view readers and simulation overlap. Keep publication and extraction joins outside VRX.
- [ ] Add logical copy and compute work alongside render passes. Declare buffer ranges and texture mip, layer and aspect ranges with stage and access intent. Cover vertex, index, uniform, storage, indirect, sampled, attachment and transfer access.
- [ ] Derive common accesses from geometry, materials and phase attachments. Require additional shader side effects to be declared. Track dependencies per pass or work group, splitting at necessary boundaries.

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

- [ ] Compare graph and explicit execution at equal live work on both backends. Measure scheduling cost, work removed and graph-free overhead relative to 6K. Verify outputs and retirement. Run the permanent comparisons and shared checks.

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
- [ ] Add compute frustum culling and argument generation, then evaluate occlusion culling. Declare compute-write to indirect-read and shader-read dependencies. Test empty visibility, capacity limits and visibility changes.
- [ ] Select direct, instanced or indirect execution using capabilities and workload measurements. Evaluate bindless resources and meshlets separately on supporting backends.
- [ ] Extend the [6K direct Vulkan reference](#6k1-direct-vulkan-reference) and permanent comparisons with multi-draw indirect where supported. Compare GPU visibility against the [6H CPU controls](docs/benchmarks/flecs.md#visibility-and-reuse) on the same scenes.

**Done when** GPU-generated work matches the reference scene and improves measured frame time on the target workload.

## Permanent external comparisons

Extend the [6I runner](benchmarks/external/README.md) and its sample checks. Run the core matrix, threading and scaling experiments at 6K, 7, 8, 8B and 9. Repeat after changes affecting replay, synchronization or draw strategy. Keep the new direct Vulkan baseline here and reserve indirect comparisons for 9.

| Path | Question |
|---|---|
| Direct SDL GPU | What does SDL cost for the selected bindings and commands? |
| VRX through SDL GPU | What do recording, compilation, validation and replay add or save? |
| Direct Vulkan | What changes with explicit native command recording? |
| VRX through Vulkan | What does VRX add or save relative to direct Vulkan? |
| bgfx through Vulkan | How does an independent renderer perform on equivalent output? |

- **Core matrix.** Repeat the five 6I scenes with matched physical work, then allow resident geometry and grouping. Preserve strict UI order. Count logical inputs, native draws, instances, bindings, upload regions and bytes. Check full images against strict VRX and document legal work differences.
- **Timing.** Reuse the [6I protocol](docs/benchmarks/external.md#method-and-limits) with fresh processes, one cold and four warm-up frames, 101 continuous and 101 individually drained frames. Alternate order and repeat small effects. Report P50/P95/P99, aggregate process CPU, preparation, renderer wall through submission, GPU timestamps, completed FPS, latency, setup, RSS and Vulkan allocations. Separate readbacks and validation runs. Flag short-series tails.
- **Threading experiment.** Keep single-thread controls. Compare VRX worker recording and compilation against bgfx encoders and render-thread modes at matched total CPU budgets. Count coordinator and render threads, measure queue waits, drain outstanding work and report aggregate CPU. Repeat with fixed competing simulation and report tick tails. Use the results to select worker policies by workload.
- **Scaling experiment.** Sweep 1k, 10k, 100k and 1M inputs for repeated, mixed and unique geometry. Record capacity, resolution, visibility and overdraw. Keep useful work matched at each size. Report unsupported points and allocation failures. Identify where preparation, recording, replay or GPU time takes over.
- **Evidence.** Pin revisions and record hardware, driver, shader binaries, build flags and limitations. Save fresh samples separately and link reports from the [benchmark index](docs/benchmarks.md). Investigate repeatable regressions against paired controls before changing defaults.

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
| Native Vulkan backend and controls | Planned `vendor/vrx/src/backend/vulkan/`, shared `vendor/vrx/src/backend/device.h`, `benchmarks/external/` and `benchmarks/support/gpu/` |
| SDL backend | `vendor/vrx/include/vrx/vrx_t2_sdlgpu.h`, `vendor/vrx/src/backend/device.h`, `vendor/vrx/src/backend/sdlgpu/internal.h`, `vendor/vrx/src/backend/sdlgpu/{renderer,submit,validate,replay}.c` |
| Flecs experiments | [Application and file map](benchmarks/flecs/README.md#experiment-code), [runner](benchmarks/flecs/tools/run.sh), [replay checks](benchmarks/flecs/tools/vrx_flecs_audit.c), [simulation kernel](benchmarks/support/simulation/vrx_simulation.h), [shared grid assets](benchmarks/support/gpu/vrx_gpu_assets.h) and [timestamp layer manifest](benchmarks/support/gpu/vrx_timing.json) |
| External comparisons | [Workloads and dependencies](benchmarks/external/README.md), [runner](benchmarks/external/run.sh), [ownership comparison](benchmarks/external/ownership.sh), [sample checks](benchmarks/external/samples.py), [paired checks](benchmarks/external/paired.py) and [shared SDL draws](benchmarks/support/gpu/direct_draw.h) |
| Examples | [Standalone](examples/triangle/src/main.c), [Flecs](examples/flecs_instancing/src/main.c), [static mesh](support/rendering/triangle.h) and [shared pipelines](support/rendering/pipelines.h) |
| Correctness | [Suite runner](vendor/vrx/tests/run.sh), [test sources](vendor/vrx/tests/) and [fixtures and replay oracle](vendor/vrx/tests/support/) |
| Performance | [Instructions](benchmarks/README.md), [runner](benchmarks/run.sh), [CPU](benchmarks/vrx/cpu/), [GPU](benchmarks/vrx/gpu/), [instrumentation](benchmarks/support/) and [analysis](benchmarks/tools/) |

- Check dependency direction against [the architecture](docs/architecture.md). Verify consumers can use the migrated public API without private include paths. Update the design when boundaries change.
- Remove superseded files and update the file map above, build inputs, test commands and baseline scripts after each move.
- Keep the [test commands](vendor/vrx/README.md#tests) current as compilation units change. Run the recording, compiler, phase planning, backend, resource, upload, coalescing and replay suites with warnings as errors, plus new graph tests when available.
- From the repository root, run `bake rebuild` after public header changes and `bake rebuild -r` for recursive builds. Rebuild both [examples explicitly](AGENTS.md#compile) for full integration. Run configured lint and type checks and smoke-test both examples on SDL GPU and native Vulkan from 6K onward. Run `bash benchmarks/run.sh --gpu` for the CPU baseline, image comparison and timestamps.
- Complete the [performance comparison](#performance-and-regression-tracking), document unresolved regressions and link follow-up tasks. Remove superseded contracts and update examples before closing each milestone.
