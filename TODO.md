# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

VRX may reorder, combine or remove work only when it preserves the declared outputs and side effects. Recording order may vary across workers. The compiler must derive a legal execution order before optimizing it.

**Next → [6J. Renderer ownership and public API ergonomics](#6j-renderer-ownership-and-public-api-ergonomics).** Use the [6I controls](docs/benchmarks/external.md) to compare managed and explicit execution before starting the render graph.

| Scope | Progress | Evidence |
|---|---|---|
| 1–5 | Graph-free compiler complete | [Milestones](TODO-DONE.md#5-separate-batching-allocation-planning-and-t2-emission) |
| 6A–6F | CPU controls and optimizations verified | [CPU experiments](TODO-DONE.md#6a-benchmark-controls-and-hardware-profiling) |
| 6G | Verified through 6G.6 | [Integrated evaluation](TODO-DONE.md#6g6-integrated-regression-evaluation) |
| 6H | Verified | [Flecs integration](TODO-DONE.md#6h-flecs-and-vrx-integration-experiments) |
| 6I | Controls verified · [Two follow-ups](#6i-external-renderer-follow-ups) | [External renderer comparisons](TODO-DONE.md#6i-external-renderer-comparisons) |
| 6J, 7–9 | Pending | [Target architecture](docs/architecture.md#target-system-architecture) |

## Architecture and module boundaries

See the [target layout](docs/architecture.md#target-layout), [system architecture](docs/architecture.md#target-system-architecture), [module dependencies](docs/architecture.md#target-module-dependencies) and [compilation pipeline](docs/architecture.md#target-compilation-pipeline). Compare changes against the current [recording and ordering path](docs/architecture.md#current-recording-and-ordering), [upload path](docs/architecture.md#current-upload-path) and the [frame](docs/architecture.md#current-frame-lifecycle) and [buffer](docs/architecture.md#current-buffer-lifecycle) lifecycles.

Paths below are relative to `vendor/vrx/src/`. Move code as each responsibility changes and keep every milestone buildable.

| Module | Responsibility |
|---|---|
| `recording/` | Encoders, worker arenas and logical command packets |
| `compiler/` | Pass scheduling, phase ordering, batching, physical pass planning, copy coalescing and T2 emission |
| `resources/` | Registry, allocation, upload requests and retirement |
| `graph/` | Resource versions, dependencies, live work and lifetime analysis |
| `backend/` | Backend capabilities, validation, synchronization and GPU execution |

Keep this section and the shared verification checklist in the active roadmap when archiving milestones.

## 6. Measure CPU optimizations independently

For each experiment, save an unchanged control before editing, compare matched inputs with the existing harness, verify reference replay and record raw results and decisions in the [benchmark history](docs/benchmarks.md). Report total time alongside stage costs, memory and tail latency. A rejected optimization is a valid result. Keep changes only when a representative workload improves and the tradeoffs are documented.

### 6I. External renderer follow-ups

The [independent evaluation](docs/benchmarks/external.md#independent-evaluation) confirmed the controls needed for 6J. Both follow-ups can proceed independently of 6J.

- [ ] Add material ordering alongside mesh ordering for resident asteroid bins in direct SDL and bgfx. Alternate run order with identical instance storage. Verify matching images, 1,000 draws, 50,000 instances and one 4 MB upload per frame. Compare recording, total renderer time, GPU time and completed FPS across repeats before selecting a strategy.
- [ ] Add a separate correctness run for asteroid frames 49, 50, 99 and 100. Compare full images against strict VRX across all eight paths and check the 1,000 → 1,001 → 1,000 draw transition in automatic and consecutive VRX. Keep readbacks outside the throughput series.

### 6J. Renderer ownership and public API ergonomics

Depends on the [verified 6I controls](TODO-DONE.md#6i-external-renderer-comparisons). Keep window creation, events, ECS integration, shader code, vertex layouts, material definitions and pass ordering under application control.

- [ ] Define an opaque renderer that owns frame state, T2 storage and backend resources. Use one execution path for managed frames and explicit compilation and submission. Preserve reference mode, custom executors and instrumentation.
- [ ] Let the SDL backend create a device and claim the application window or accept a borrowed device and claimed window. Define teardown for both ownership modes, including partial initialization. Provide documented memory defaults, explicit budget overrides and diagnostics on exhaustion.
- [ ] Support initial data for persistent buffers through the public API. Upload static geometry once, guarantee readiness before first use and retire staging and destination storage safely. Retain native imports. Compare with the [resident geometry control](docs/benchmarks/staging.md#resident-geometry-and-dynamic-updates).
- [ ] Manage pipeline creation and material bindings through renderer handles. Replace direct writes to backend tables. Test stale handles, release during recording, in-flight reuse and borrowed resource lifetimes.
- [ ] Manage slot acquisition, recording, compilation, submission and cancellation through a frame API. Test failure recovery, encoder expiry and teardown against the [frame lifecycle](docs/architecture.md#current-frame-lifecycle).
- [ ] Migrate [triangle](examples/triangle/src/main.c) and [Flecs instancing](examples/flecs_instancing/src/main.c) to the managed API. Initialize static geometry once. Initialize the Flecs singleton once and refresh frame-local state before recording.
- [ ] Compare managed and explicit execution on matched 6I scenes with identical resource residency and budgets. Separate setup from warmed runs. Alternate run order and report CPU medians and tails, aggregate CPU, GPU time, throughput, allocations and retained memory.

**Done when** both examples pass the shared checks without manual backend table or T2 management, static mesh transfers disappear after setup, ownership and failure tests pass, and matched runs agree on images and native work with no steady-state regression beyond measured control variability.

**Milestone 6 is done when** 6A–6J are verified, each retained optimization has measured benefits and documented tradeoffs, and the shared verification checklist passes.

## 7. Add dependency-driven scheduling and the render graph

- [ ] Introduce `graph/` for dependency analysis and live pass selection. Feed its constraints into the existing compiler scheduler and retain the explicit pass sequence for graph-free frames. Use the [6H graph inputs](docs/benchmarks/flecs.md#inputs-to-the-graph-design) for ownership, multi-view readers and simulation overlap.
- [ ] Add logical copy and compute work alongside render passes. Declare buffer ranges and texture mip, layer and aspect ranges with stage and access intent. Cover vertex, index, uniform, storage, indirect, sampled, attachment and transfer access.
- [ ] Model partial buffer updates with explicit writable ranges. Allow copies to span padding only when initialized and exclusively owned by the update. Test that untouched gaps retain prior contents and producer dependencies.
- [ ] Apply the [sealed table optimization](docs/benchmarks/staging.md#planning-the-sealed-suffix) only within one dependency interval and one proven contiguous source and destination reservation. Test adjacent ranges separated by a consumer, distinct reservations and gaps against reference execution.
- [ ] Track GPU-generated buffer writes through later copies, shader reads and indirect draws. Test shuffled producers and consumers with overlapping and disjoint ranges.
- [ ] Derive common accesses from geometry, materials and phase attachments. Require additional shader side effects to be declared. Track dependencies per pass or work group, splitting at necessary boundaries.
- [ ] Introduce logical resource versions and explicit edges. Allow a producer version to be declared before workers record its consumers. Reject missing producers, ambiguous writes, undeclared reads and cycles with named diagnostics.
- [ ] Build dependencies for overlapping read-after-write, write-after-read and write-after-write hazards on shared storage. Allow independent compatible reads and disjoint ranges. Account for physical reuse when assigning versions to storage.
- [ ] Mark presentation, exports, readbacks and observable side effects as roots. Cull unreachable work, then topologically schedule live passes with deterministic ties. Preserve explicit sequencing for applications without a graph.
- [ ] Translate access transitions into backend synchronization where required. Start with one queue. Evaluate asynchronous compute only with supported queues, explicit cross-queue synchronization and measured overlap.

**Done when** recording a draw before its culling dispatch and uploads produces a valid schedule. Test independent branches, partial overlaps, multiple versions, side effects, cycles and dead outputs.

## 8. Optimize physical passes and transient memory

- [ ] Use the final compiler schedule for lifetime analysis in `graph/`. Plan physical passes in `compiler/` and assign reusable allocations in `resources/`.
- [ ] Merge compatible logical render passes after scheduling. Check attachments, clears, loads, stores, resolves, sampling, side effects and synchronization. Preserve intermediate results where required.
- [ ] Compute first and last use after culling and scheduling. Include all queues and in-flight references. Keep frame allocations distinct from shorter-lived graph resources.
- [ ] Use known upload sizes after graph culling and scheduling to compare [adaptive staging quotas](docs/benchmarks/staging.md#changing-source-budgets) with fixed partitions at equal capacity. Measure planning cost, unused bytes, partition rejections, actual allocation failures and frame-time tails separately. Preserve the existing path for unknown demand.
- [ ] Pool compatible transient buffers and textures on SDL GPU. Add physical memory aliasing only on backends that expose it and only when execution guarantees nonoverlapping lifetimes. Emit required reuse barriers.
- [ ] Report logical and physical pass counts, peak transient bytes, pool reuse and attachment traffic.

**Done when** overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs.

## 8B. Persistent render descriptions and incremental ECS updates

- [ ] Use the [6H crossover measurements](docs/benchmarks/flecs.md#incremental-extraction-and-replay) to compare persistent draw descriptions with frame-local recording after graph lifetime planning is available. Keep stable renderer handles independent of Flecs entity IDs.
- [ ] Define invalidation for geometry, material, pipeline and layout changes. Separate reusable state from per-view visibility, depth, transforms and ordering. Test migration, handle reuse and deferred retirement across in-flight frames.
- [ ] Replay the [clustered and scattered 6H updates](benchmarks/flecs/tools/patterns.py), including the 10–25% crossover. Compare full rebuilds, contiguous dirty ranges and dirty pages at several page sizes. Verify unchanged records and measure rebuild cost, memory, upload volume and total frame time. Expose changed ranges to graph scheduling and document which data should move to GPU tables in Milestone 9.

**Done when** incremental and full rebuilds agree across updates and multiple views, and measurements justify which persistent paths to retain.

## 9. Add GPU-driven rendering incrementally

- [ ] Expose indirect execution capabilities through the backend contract. Keep draw strategy selection in `compiler/` and persistent GPU table allocation in `resources/`.
- [ ] Build persistent geometry, material, object and transform tables. Upload changed ranges only. Allocate per-frame visibility, instance-index, draw-parameter and indirect argument buffers.
- [ ] Reuse the 8B update patterns and CPU baselines. Benchmark dense persistent tables and dirty-page uploads against individual range copies, CPU repacking and compute scatter where supported. Vary the fraction and clustering of changed records. Verify unchanged records and compare CPU time, GPU time, transfer bytes, copy count and scratch memory.
- [ ] Add indirect draw support to T2 and backend capability reporting. Verify CPU-generated arguments against direct and instanced rendering first.
- [ ] Add compute frustum culling and argument generation, then evaluate occlusion culling. Declare compute-write to indirect-read and shader-read dependencies. Test empty visibility, capacity limits and visibility changes.
- [ ] Select direct, instanced or indirect execution using capabilities and workload measurements. Evaluate bindless resources and meshlets separately on supporting backends.
- [ ] Repeat the [6I comparisons](benchmarks/external/README.md) with direct Vulkan and multi-draw indirect where supported. Compare GPU visibility against the [6H CPU controls](docs/benchmarks/flecs.md#visibility-and-reuse) on the same scenes.

**Done when** GPU-generated work matches the reference scene and improves measured frame time on the target workload.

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

| Area | Existing files and callers |
|---|---|
| Public contracts | `vendor/vrx/include/vrx.h`, `vendor/vrx/include/vrx/vrx_gcmd.h`, `vendor/vrx/include/vrx/vrx_frame.h`, `vendor/vrx/include/vrx/vrx_encoder.h`, `vendor/vrx/include/vrx/vrx_pass.h`, `vendor/vrx/include/vrx/vrx_phase.h` |
| Resource contracts | `vendor/vrx/include/vrx/vrx_resource.h`, `vendor/vrx/include/vrx/vrx_buffer.h`, `vendor/vrx/include/vrx/vrx_geometry.h` |
| Resource management | `vendor/vrx/src/resources/registry.h`, `vendor/vrx/src/resources/registry.c` |
| Recording and ordering | `vendor/vrx/src/recording/encoder.c`, `vendor/vrx/src/recording/packet.h`, `vendor/vrx/src/attachment.h`, `vendor/vrx/src/compiler/schedule.{c,h}`, `vendor/vrx/src/compiler/sort.c` |
| Allocation and instances | `vendor/vrx/include/vrx/vrx_gring.h`, `vendor/vrx/src/resources/frame_allocator.c`, `vendor/vrx/include/vrx/vrx_transforms.h`, `vendor/vrx/src/resources/transforms.c` |
| Uploads and copy coalescing | `vendor/vrx/src/resources/upload.{c,h}`, `vendor/vrx/src/compiler/coalesce.{c,h}` |
| Compiler and private T2 | `vendor/vrx/include/vrx/vrx_t2.h`, `vendor/vrx/src/compiler/plan.h`, `vendor/vrx/src/compiler/{compile,validate,batch,instances,emit}.c`, `vendor/vrx/src/vrx_t2.h`, `vendor/vrx/src/t2.c` |
| SDL backend | `vendor/vrx/include/vrx/vrx_t2_sdlgpu.h`, `vendor/vrx/src/backend/device.h`, `vendor/vrx/src/backend/sdlgpu/internal.h`, `vendor/vrx/src/backend/sdlgpu/{submit,validate,replay}.c` |
| Flecs experiments | [Application and file map](benchmarks/flecs/README.md#experiment-code), [runner](benchmarks/flecs/tools/run.sh), [replay checks](benchmarks/flecs/tools/vrx_flecs_audit.c), [simulation kernel](benchmarks/support/simulation/vrx_simulation.h), [shared grid assets](benchmarks/support/gpu/vrx_gpu_assets.h) and [timestamp layer manifest](benchmarks/support/gpu/vrx_timing.json) |
| External comparisons | [Workloads and dependencies](benchmarks/external/README.md), [runner](benchmarks/external/run.sh), [sample checks](benchmarks/external/samples.py) and [shared SDL draws](benchmarks/support/gpu/direct_draw.h) |
| Examples | [Standalone](examples/triangle/src/main.c), [Flecs](examples/flecs_instancing/src/main.c) and [shared pipelines](support/rendering/pipelines.h) |
| Correctness | [Suite runner](vendor/vrx/tests/run.sh), [test sources](vendor/vrx/tests/) and [fixtures and replay oracle](vendor/vrx/tests/support/) |
| Performance | [Instructions](benchmarks/README.md), [runner](benchmarks/run.sh), [CPU](benchmarks/vrx/cpu/), [GPU](benchmarks/vrx/gpu/), [instrumentation](benchmarks/support/) and [analysis](benchmarks/tools/) |

- Check dependency direction against [the architecture](docs/architecture.md). Verify consumers can use the migrated public API without private include paths. Update the design when boundaries change.
- Remove superseded files and update the file map above, build inputs, test commands and baseline scripts after each move.
- Keep the [test commands](vendor/vrx/README.md#tests) current as compilation units change. Run the recording, compiler, phase planning, backend, resource, upload, coalescing and replay suites with warnings as errors, plus new graph tests when available.
- From the repository root, run `bake rebuild` after public header changes and `bake rebuild -r` for recursive builds. Rebuild both [examples explicitly](AGENTS.md#compile) for full integration. Run configured lint and type checks and smoke-test both examples. Run `bash benchmarks/run.sh --gpu` for the CPU baseline, image comparison and timestamps.
- Complete the [performance comparison](#performance-and-regression-tracking), document unresolved regressions and link follow-up tasks. Remove superseded contracts and update examples before closing each milestone.
