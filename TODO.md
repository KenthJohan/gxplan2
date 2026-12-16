# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

VRX may reorder, combine or remove work only when it preserves the declared outputs and side effects. Recording order may vary across workers. The compiler must derive a legal execution order before optimizing it.

**Next → [6G.5. Resource lifetime and memory stress](#6g5-resource-lifetime-and-memory-stress).** Finish [integrated regression evaluation](#6g6-integrated-regression-evaluation), [Flecs extraction](#6h-flecs-and-vrx-integration-experiments) and [renderer comparisons](#6i-external-renderer-comparisons) before starting the render graph.

| Scope | Progress | Evidence |
|---|---|---|
| 1–5 | Graph-free compiler complete | [Milestones](TODO-DONE.md#5-separate-batching-allocation-planning-and-t2-emission) |
| 6A–6F | CPU controls and optimizations verified | [CPU experiments](TODO-DONE.md#6a-benchmark-controls-and-hardware-profiling) |
| 6G | Verified through 6G.4 | [GPU experiments](TODO-DONE.md#6g1-gpu-scaling-and-measurement-boundaries) |
| 6H–6I, 7–9 | Pending | [Target architecture](docs/architecture.md#target-system-architecture) |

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

### 6G. Real GPU performance and integration

Run 6G.5 and 6G.6 separately. Preserve the [replay sweep](docs/benchmarks/replay.md#direct-sdl-recording), [staging controls](docs/benchmarks/staging.md) and [mixed scenes](docs/benchmarks/policies.md#shared-geometry-in-mixed-frames) for comparison.

#### 6G.5. Resource lifetime and memory stress

- [ ] Compare retained staging capacity per slot and across all slots with peak occupied bytes and the highest addressed offset. Repeat after demand subsides to quantify unused capacity and partition gaps.
- [ ] Repeat the [6G.3A draw sweep](docs/benchmarks/replay.md#direct-sdl-recording) in ascending and descending order. Track backend command allocations and driver memory where observable. Separate peak usage from capacity retained after GPU completion and report any measurement gaps.
- [ ] Evaluate SDL resource cycling against explicit frame-slot fencing in `backend/sdlgpu/`. Document which mechanism owns reuse for each allocation and verify in-flight lifetimes.
- [ ] Track occupied bytes, retained capacity and measurable worker and executor overhead. Stress creation, release, cancellation and slot reuse with submissions in flight. Compare equivalent T2 and staging bytes across inline and delayed parallel execution.

#### 6G.6. Integrated regression evaluation

- [ ] Measure the net benefit of local compatibility checks in the [6G.4 mixed scenes](docs/benchmarks/policies.md#shared-geometry-in-mixed-frames). Keep the existing batch-scan comparison and add a third control that retains the frame-wide proof but skips phase and interval checks during ordering. Keep batching enabled. Verify expanded order, images and native work. Compare ordering, batching, total compile and CPU frame median/P95/P99 and completed FPS in both orders.
- [ ] Repeat the [6G.4 direct SDL binding comparison](docs/benchmarks/policies.md#vertex-and-index-rebinding) with size order and policy order varied independently. Rotate all four policies through each position at 1k and 100k. Check images, native binds and effective addresses. Report median/P95/P99 for replay per draw, CPU through submission and GPU time by order. Check whether run position changes the single-binding ranking or the savings from keeping both bindings fixed.
- [ ] Recheck the [16,384-packet crossover](docs/benchmarks/contention.md#dispatch-latency-and-imbalance) under Flecs load. Alternate fast and delayed four-worker pool order across runs of 501 trials per strategy. Compare each pool with its own inline control and report wall time, process CPU, validation, sorting and dispatch median/P95/P99. Check whether slower inline trials follow pool order or the 20 µs delay.
- [ ] Repeat the [6G.3B contention controls](docs/benchmarks/contention.md#real-frames-with-competing-simulation) for phases, mixed and unique frames with inline compilation and 2, 4 and 8 workers. Alternate policy order and bracket runs with longer simulation-only windows matching the busy duration. Verify images and native work. Report completed FPS, CPU frame and simulation tick median/P95/P99, and ticks/s per window. Check whether the mixed throughput lead and simulation tail costs persist across runs relative to variation in the standalone controls.
- [ ] Recheck the [6G.3A regression signals](docs/benchmarks/replay.md#replay-regression-checks) with repeated, alternating runs at 100k. Compare single-worker unique CPU recording and compilation against the unchanged control. Repeat the ordinary VRX and direct SDL geometry and pipeline pairs with matched images and native counts. Report median, P95 and P99 by run order and whether the CPU increase, replay drift and pipeline ranking persist.
- [ ] Rerun the [6G.2 upload controls](docs/benchmarks/staging.md#milestone-6g2-upload-strategies-and-staging-budgets) and [sealed table planning cases](docs/benchmarks/staging.md#planning-the-sealed-suffix). Compare planning and compile tails, copy counts, bytes, GPU copy time and throughput. Verify sparse gaps and reference output. Keep [repacking](docs/benchmarks/staging.md#repacking-crossover) experimental unless repeated latency and throughput measurements support a policy across payload sizes, fragmentation levels and devices.
- [ ] Rerun the full [6G.1 scaling matrix](docs/benchmarks/scaling.md#scaling-results) across five scenes and four sizes twice per mode. Verify images and native work counts. Compare stage medians, P95, P99, serialized latency and continuous throughput against the archived baseline. Explain changes in physical work separately from timing changes.
- [ ] Rerun the [6D ordering matrix](docs/benchmarks/ordering.md#independent-ordering-experiments) after integration. Compare all 25 cases for replay correctness, compiler time, tails and peak memory.
- [ ] Retain the [6C validation and recording probes](vendor/vrx/README.md#validation-and-recording-experiments) as regression tests. After integration, compare sequential validation and direct encoder writes with [6C results](docs/benchmarks/validation.md#matched-6c-results) across 1, 2, 4 and 8 persistent workers. Report per-draw costs separately from total time. Check whether the [6E sequential validation increase](docs/benchmarks/parallelism.md#validation-locality-and-phase-scaling) persists against both 6C and 6D across repeated runs.
- [ ] Rerun the integrated CPU and GPU suites. Compare retained changes with Milestone 5 and matching Milestone 1 cases. Record hardware, driver, raw samples, regressions and follow-up work.

**Done when** real GPU results and reference comparisons establish the combined impact of retained changes, including submission overhead, memory cost and tail latency. Preserve the controls for 6H and 6I.

### 6H. Flecs and VRX integration experiments

- [ ] Use [apps/flecs_demo1](apps/flecs_demo1/project.json) as the experiment. Audit its existing gfx dependency and Vrx module before wiring in the public VRX API. Keep Flecs components, queries, scheduling and entity identity outside `vendor/vrx`. Verify the standalone library and demo still build independently of Flecs.
- [ ] Establish a deterministic baseline that queries render state and world transforms, uploads transforms and records one draw per visible entity. Check expanded instance order, bindings and rendered images against the same scene without ECS extraction.
- [ ] Compare allocation per entity, query batch, worker and whole extraction. Compare individual draws with instanced commands for proven compatible contiguous ranges. Preserve logical IDs, phase boundaries, depth ties and UI order across table changes.
- [ ] Map parallel query work to exclusive encoders with 1, 2, 4 and 8 workers. Publish transforms before extraction and join before compilation. Test pool reuse, nested dispatch, oversubscription and entity deletion while previous frames are in flight.
- [ ] Compare shared and separate simulation and rendering pools at equal total worker counts with the [6G.3B simulation workload](tests/vrx_simulation.c). Hold updates and visible work fixed, verify transforms and images, and report completed FPS, ticks/s and P99 for both frame and tick times. Keep the [independent process results](docs/benchmarks/contention.md#real-frames-with-competing-simulation) as a contention control.
- [ ] Compare per-entity handles, relationships, shared components, external render descriptions and hybrid layouts. Measure table fragmentation, migration and maintenance costs alongside the recording work saved.
- [ ] Compare full extraction with per-entity and spatial-group CPU frustum culling before upload. Verify visible sets across cameras and test sharing extracted data between views.
- [ ] Prototype incremental updates against a full rebuild at 0%, 1%, 5%, 10%, 25%, 50% and 100% changed entities. Include creation, deletion and archetype migration. Use the results to scope 8B.
- [ ] At each change rate, compare clustered and scattered Flecs updates. Record contiguous destination range lengths, ranges per frame, useful bytes and physical copies. Save repeatable update patterns for 8B.
- [ ] Record query, transform propagation, visibility, extraction, packing, recording, compilation, submission and GPU timings. Include frame latency, throughput, aggregate CPU, worker utilization, allocation count, copied bytes, commands per visible entity, entities per batch, table count, mean table size and migration rate.

| Repeatable scene | Target entities | Focus |
|---|---:|---|
| Forest | 100k | Shared geometry and bulk instancing |
| Asteroids | 50k | 1,000 meshes and 10 textures |
| City | 100k | Mostly static objects and multiple views |
| Crowd | 100k | Frequent transform updates |
| Particles | 1M | Dynamic data volume |
| Mixed world | 100k | Multiple phases and materials |
| UI | 10k | Strict painter order |
| Entity churn | 100k | Creation, deletion and migration |

**Done when** equivalent strategies agree on visible instances and output, measurements identify when grouping and incremental extraction pay off, and the graph design has documented inputs for resource ownership, multi-view reuse and simulation overlap. Record capacity limits for scenes that cannot reach target size.

### 6I. External renderer comparisons

- [ ] Replay common scenes from 6G and 6H through VRX on SDL GPU, the [6G.3A direct SDL control](tests/vrx_direct_sdl.h) and bgfx. Start with repeated geometry, unique meshes, material variation, asteroids and UI. Separate ECS preparation from renderer costs.
- [ ] Compare identical physical work first, then each implementation's best legal strategy for equivalent images. Match hardware, backend where possible, shaders, geometry, visibility, resolution, buffering, worker budget and release settings. Document unavoidable differences.
- [ ] Separate cold start from warmed runs. Disable presentation throttling for throughput tests. Report stage times, aggregate CPU, GPU time, frame latency and tails, throughput, draw and copy counts, transfer bytes and occupied and retained memory.

**Done when** reproducible results identify VRX overhead and optimization benefits by workload, with image checks and explicit comparison limits. Reuse these controls for indirect rendering in Milestone 9.

**Milestone 6 is done when** 6A–6I are verified, each retained optimization has measured benefits and documented tradeoffs, and the shared verification checklist passes.

## 7. Add dependency-driven scheduling and the render graph

- [ ] Introduce `graph/` for dependency analysis and live pass selection. Feed its constraints into the existing compiler scheduler and retain the explicit pass sequence for graph-free frames.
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

- [ ] Use the 6H crossover measurements to compare persistent draw descriptions with frame-local recording after graph lifetime planning is available. Keep stable renderer handles independent of Flecs entity IDs.
- [ ] Define invalidation for geometry, material, pipeline and layout changes. Separate reusable state from per-view visibility, depth, transforms and ordering. Test migration, handle reuse and deferred retirement across in-flight frames.
- [ ] Replay the clustered and scattered 6H updates. Compare full rebuilds, contiguous dirty ranges and dirty pages at several page sizes. Verify unchanged records and measure rebuild cost, memory, upload volume and total frame time. Expose changed ranges to graph scheduling and document which data should move to GPU tables in Milestone 9.

**Done when** incremental and full rebuilds agree across updates and multiple views, and measurements justify which persistent paths to retain.

## 9. Add GPU-driven rendering incrementally

- [ ] Expose indirect execution capabilities through the backend contract. Keep draw strategy selection in `compiler/` and persistent GPU table allocation in `resources/`.
- [ ] Build persistent geometry, material, object and transform tables. Upload changed ranges only. Allocate per-frame visibility, instance-index, draw-parameter and indirect argument buffers.
- [ ] Reuse the 8B update patterns and CPU baselines. Benchmark dense persistent tables and dirty-page uploads against individual range copies, CPU repacking and compute scatter where supported. Vary the fraction and clustering of changed records. Verify unchanged records and compare CPU time, GPU time, transfer bytes, copy count and scratch memory.
- [ ] Add indirect draw support to T2 and backend capability reporting. Verify CPU-generated arguments against direct and instanced rendering first.
- [ ] Add compute frustum culling and argument generation, then evaluate occlusion culling. Declare compute-write to indirect-read and shader-read dependencies. Test empty visibility, capacity limits and visibility changes.
- [ ] Select direct, instanced or indirect execution using capabilities and workload measurements. Evaluate bindless resources and meshlets separately on supporting backends.
- [ ] Repeat the 6I comparisons with direct Vulkan and multi-draw indirect where supported. Compare GPU visibility against the 6H CPU controls on the same scenes.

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
| Integration | [demo1](apps/demo1/src/main.c), [recording tests](tests/vrx_stream.c), [compiler tests](tests/vrx_compiler.c), [phase planning tests](tests/vrx_planning.c), [backend tests](tests/vrx_backend_dispatch.c), [resource tests](tests/vrx_resources.c), [upload tests](tests/vrx_uploads.c), [coalescing tests](tests/vrx_coalesce.c), [SDL test doubles](tests/vrx_test_gpu.c) and [fixture](tests/vrx_test_gpu.h), [baseline runner](tests/vrx_baseline.sh), [CPU comparisons](tests/vrx_baseline.c), [extended summaries](tests/vrx_percentiles.py), [GPU timestamps](tests/vrx_gpu_time.c), [shared demo pipelines](apps/demo1/src/pipelines.h), [GPU controls](tests/vrx_gpu_controls.c), [GPU summaries](tests/vrx_gpu_samples.py), [draw scaling](tests/vrx_gpu_scaling.c), [material shader](tests/vrx_gpu_scaling.frag), [scaling summaries](tests/vrx_gpu_scaling.py), [shared grid](tests/vrx_gpu_grid.h), [GPU test pipelines](tests/vrx_gpu_pipeline.h), [rendering policies](tests/vrx_gpu_policies.h), [policy checks](tests/vrx_gpu_policies.py), [placement experiments](tests/vrx_gpu_placement.h), [staging measurements](tests/vrx_gpu_staging.c), [series definitions](tests/vrx_gpu_staging.h), [staging checks and summaries](tests/vrx_gpu_staging.py), [direct SDL recording](tests/vrx_direct_sdl.h), [replay checks](tests/vrx_gpu_replay.py), [backend probes](tests/vrx_upload_times.c) and [timing fields](tests/vrx_upload_times.h), [upload workers](tests/vrx_upload_workers.c), [allocation summaries](tests/vrx_upload_samples.py), [validation traversal](tests/vrx_traversal.c), [recording costs](tests/vrx_recording.c) and [probe summaries](tests/vrx_efficiency.py), [ordering matrix](tests/vrx_ordering.c), [ordering summaries](tests/vrx_ordering.py), [depth comparison](tests/vrx_overdraw.c) and [fragment workload](tests/vrx_overdraw.frag), [persistent executor](tests/vrx_pool.h), [Flecs contention](tests/vrx_simulation.c), [scheduling runs](tests/vrx_schedule_runs.py), [scheduling checks](tests/vrx_scheduling.py), [emission estimates](tests/vrx_estimate.h), [parallel matrix](tests/vrx_parallel.c) and [parallel and emission summaries](tests/vrx_parallel.py) and [emission controls](vendor/vrx/README.md#allocation-and-emission-experiments) |

- Check dependency direction against [the architecture](docs/architecture.md). Verify consumers can use the migrated public API without private include paths. Update the design when boundaries change.
- Remove superseded files and update the file map above, build inputs, test commands and baseline scripts after each move.
- Keep the [test commands](vendor/vrx/README.md#tests) current as compilation units change. Run the recording, compiler, phase planning, backend, resource, upload, coalescing and baseline suites with warnings as errors, plus new graph tests when available.
- From the repository root, run `bake rebuild` after public header changes and `bake rebuild -r` for full integration. Run configured lint and type checks and smoke-test with `bake run apps/demo1`.
- Complete the [performance comparison](#performance-and-regression-tracking), document unresolved regressions and link follow-up tasks. Remove superseded contracts and update examples before closing each milestone.
