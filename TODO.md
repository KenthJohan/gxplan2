# VRX implementation roadmap

See [completed milestones](TODO-DONE.md), [design references](docs/research.md), and the [agent workflow](AGENTS.md#vrx-roadmap-workflow).

VRX may reorder, combine or remove work only when it preserves the declared outputs and side effects. Recording order may vary across workers. The compiler must derive a legal execution order before optimizing it.

Work through the numbered milestones in order. [Milestone 1](TODO-DONE.md#1-establish-correctness-and-performance-baselines) established the baseline. [Milestone 2](TODO-DONE.md#2-establish-resource-identity-ownership-and-lifetimes) established buffer identity and lifetime rules. [Milestone 3](TODO-DONE.md#3-replace-replicated-uploads-with-destination-aware-copies) introduced destination-aware uploads. **Milestones 1–5 deliver the first usable compiler without a render graph.** Milestone 6 contains independent experiments. Start the graph after milestone 5 if scheduling matters more than CPU throughput.

## Architecture and module boundaries

See the [target layout](docs/architecture.md#target-layout), [system architecture](docs/architecture.md#target-system-architecture), [module dependencies](docs/architecture.md#target-module-dependencies) and [compilation pipeline](docs/architecture.md#target-compilation-pipeline). Compare changes against the current [upload path](docs/architecture.md#current-upload-path) and the [frame](docs/architecture.md#current-frame-lifecycle) and [buffer](docs/architecture.md#current-buffer-lifecycle) lifecycles.

Paths below are relative to `vendor/vrx/src/`. Move code as each responsibility changes and keep every milestone buildable.

| Module | Responsibility |
|---|---|
| `recording/` | Encoders, worker arenas and logical command packets |
| `compiler/` | Pass scheduling, phase ordering, batching, physical pass planning, copy coalescing and T2 emission |
| `resources/` | Registry, allocation, upload requests and retirement |
| `graph/` | Resource versions, dependencies, live work and lifetime analysis |
| `backend/` | Backend capabilities, validation, synchronization and GPU execution |

Keep this section and the shared verification checklist in the active roadmap when archiving milestones.

## 4. Separate recording, scheduling and phase ordering

- [ ] Before splitting the stream, capture separate recording, worker synchronization and gathering timings plus T1 bytes per input draw. Preserve the existing end-to-end series. Add phase partitioning and local sort timings as those stages land.
- [ ] Run fixed workloads with 1, 2, 4 and 8 persistent workers. Measure recording speedup separately from serial compilation and report thread startup outside the steady-state interval.
- [ ] Compare phase-local sorting with the Milestone 3 global radix path on equivalent legal orderings. Keep a separate correctness check for depth and painter order.
- [ ] Retain individual timing samples and report median, P95 and P99 for extended runs using the [sampling guidance](docs/benchmarks.md#future-comparisons).
- [ ] Split `vrx_stream.c` between `recording/` for packet production and `compiler/` for scheduling, gathering and sorting. Move sort keys into private compiler headers.
- [ ] Introduce frame, worker encoder, logical pass and phase descriptors. Start with an explicit pass sequence independent of pass IDs. Declare render attachments, load/store operations and phase order separately from physical pass boundaries.
- [ ] Keep thread-local arenas and compact packet references. Record phase, pipeline, material, geometry, instance data, depth and logical sequence as appropriate. Define side effects and explicit ordering boundaries. Default to strict ordering unless reordering is permitted.
- [ ] Move gathering, partitioning and key generation inside frame compilation. Seal recording before compilation and reject mutation of the compiled snapshot. Expose begin, record, compile and submit as the normal lifecycle.
- [ ] Implement strict painter order, front-to-back, back-to-front, opaque state grouping and explicitly unordered phases. Use depth before state for conventional alpha blending. Resolve ties with deterministic logical IDs independent of worker assignment.
- [ ] Keep radix sorting as an internal phase algorithm. Skip unnecessary sorts. Choose key widths from measured limits and validate compact IDs. Remove caller-built VRX_KEY_MAKE keys, public sort prerequisites and redundant sort paths after migrating callers.
- [ ] Allow multiple phases in one physical render pass. Reset binding state at actual pass boundaries and incompatible layout changes.

**Done when** shuffled worker submissions produce the same required ordering, transparent draws sort across materials, UI painter order survives batching, and empty frames compile without a manual sort.

## 5. Separate batching, allocation planning and T2 emission

- [ ] Time resource resolution, validation, batching, allocation planning and T2 emission separately. Audit repeated lookups and validation across stages while preserving the checks at each trust boundary.
- [ ] Measure T1 and T2 bytes per input draw and emitted batch. Evaluate compact internal representations against handle, range and lifetime tests.
- [ ] Compare contiguous, fragmented and interleaved destination writes with the same useful payload. Measure copy count, bytes and planning time and verify destination contents against reference replay.
- [ ] Move batching and emission from `vrx_t2.c` into `compiler/` and SDL validation and replay from `vrx_t2_sdlgpu.c` into `backend/sdlgpu/`. Share a private T2 contract between emitter and replay.
- [ ] Build explicit compiler stages for scheduling, phase partitioning, local ordering, batch formation, allocation and copy planning, then T2 emission. Keep backend replay independent of optimization policy.
- [ ] Extract batch compatibility from vrx_t2cmd_same_batch. Compare complete effective state, geometry ranges, instance layout and shader semantics. Require permission to combine draws and preserve observable instance order and IDs.
- [ ] Generalize transform-index gathering into instance-data gathering once a second layout is covered by tests. Retain the transform API only where it provides meaningful matrix allocation or validation.
- [ ] Select direct or instanced draws using measured costs and backend limits. Split oversized batches. Keep ordered phases limited to compatible adjacent work.
- [ ] Deduplicate pipeline, material, buffer, texture, sampler and other binding state during emission. Invalidate cached state when required. Keep T2 validation before GPU replay.

**Done when** reference and optimized results agree for mixed indexed and array draws, repeated meshes, incompatible bindings, side effects, batch limits and order-sensitive draws.

## 6. Measure CPU optimizations independently

- [ ] Investigate the [Milestone 3 small-write regression](docs/benchmarks.md#upload-and-memory-costs). Separate reservation, padding and planning costs. Measure metadata bytes per request and per allocation.
- [ ] Compare incremental coalescing during recording with compiler-only merging. Check worker ordering, alignment gaps, rollback and overlapping writes.
- [ ] Run real GPU uploads of 1, 4, 16, 32 and 64 MiB. Isolate GPU copy time and throughput from CPU submission overhead and synchronization waits. Include a no-copy control.
- [ ] Investigate cumulative CPU regressions against Milestone 1 by stage. Where counters are available, profile cache misses and memory bandwidth for large command streams.
- [ ] Keep sorting experiments in `compiler/`, allocation experiments in `resources/` and SDL cycling in `backend/sdlgpu/`. Run comparisons through the existing baseline harness.
- [ ] Compare radix sorting with counting, hashing and persistent opaque bins keyed by pipeline, material and geometry. Include maintenance and invalidation costs for moving or deleted objects.
- [ ] Compare state-first ordering with coarse front-to-back depth buckets. Measure GPU overdraw and CPU cost together.
- [ ] Compare per-allocation synchronization, bulk reservations and worker-local blocks with 1, 2, 4 and 8 concurrent allocating workers. Measure contention, unused space and peak capacity before choosing block sizes.
- [ ] Evaluate SDL resource cycling against explicit frame-slot fencing. Document which mechanism owns reuse for each allocation.

**Done when** each retained optimization improves a representative workload with documented tradeoffs and passes the reference comparisons.

## 7. Add dependency-driven scheduling and the render graph

- [ ] Introduce `graph/` for dependency analysis and live pass selection. Feed its constraints into the existing compiler scheduler and retain the explicit pass sequence for graph-free frames.
- [ ] Add logical copy and compute work alongside render passes. Declare buffer ranges and texture mip, layer and aspect ranges with stage and access intent. Cover vertex, index, uniform, storage, indirect, sampled, attachment and transfer access.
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
- [ ] Pool compatible transient buffers and textures on SDL GPU. Add physical memory aliasing only on backends that expose it and only when execution guarantees nonoverlapping lifetimes. Emit required reuse barriers.
- [ ] Report logical and physical pass counts, peak transient bytes, pool reuse and attachment traffic.

**Done when** overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs.

## 9. Add GPU-driven rendering incrementally

- [ ] Expose indirect execution capabilities through the backend contract. Keep draw strategy selection in `compiler/` and persistent GPU table allocation in `resources/`.
- [ ] Build persistent geometry, material, object and transform tables. Upload changed ranges only. Allocate per-frame visibility, instance-index, draw-parameter and indirect argument buffers.
- [ ] Add indirect draw support to T2 and backend capability reporting. Verify CPU-generated arguments against direct and instanced rendering first.
- [ ] Add compute frustum culling and argument generation, then evaluate occlusion culling. Declare compute-write to indirect-read and shader-read dependencies. Test empty visibility, capacity limits and visibility changes.
- [ ] Select direct, instanced or indirect execution using capabilities and workload measurements. Evaluate bindless resources and meshlets separately on supporting backends.

**Done when** GPU-generated work matches the reference scene and improves measured frame time on the target workload.

## Performance and regression tracking

Keep this section in the active roadmap. For each milestone, update the [benchmark history](docs/benchmarks.md) and link the raw snapshot. Compare matching workloads with both the preceding milestone and Milestone 1. Document changed measurement boundaries and missing data.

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
| Public contracts | `vendor/vrx/include/vrx.h`, `vendor/vrx/include/vrx/vrx_gcmd.h`, `vendor/vrx/include/vrx/vrx_key.h` |
| Resource contracts | `vendor/vrx/include/vrx/vrx_resource.h`, `vendor/vrx/include/vrx/vrx_buffer.h`, `vendor/vrx/include/vrx/vrx_geometry.h` |
| Resource management | `vendor/vrx/src/resources/registry.h`, `vendor/vrx/src/resources/registry.c` |
| Recording and ordering | `vendor/vrx/include/vrx/vrx_stream.h`, `vendor/vrx/src/vrx_stream.c` |
| Allocation and instances | `vendor/vrx/include/vrx/vrx_gring.h`, `vendor/vrx/src/resources/frame_allocator.c`, `vendor/vrx/include/vrx/vrx_transforms.h`, `vendor/vrx/src/resources/transforms.c` |
| Uploads and copy coalescing | `vendor/vrx/src/resources/upload.{c,h}`, `vendor/vrx/src/compiler/coalesce.{c,h}` |
| Compilation and replay | `vendor/vrx/include/vrx/vrx_t2.h`, `vendor/vrx/src/vrx_t2.c`, `vendor/vrx/include/vrx/vrx_t2_sdlgpu.h`, `vendor/vrx/src/vrx_t2_sdlgpu.c` |
| Integration | [demo1](apps/demo1/src/main.c), [stream tests](tests/vrx_stream.c), [backend tests](tests/vrx_backend_dispatch.c), [resource tests](tests/vrx_resources.c), [upload tests](tests/vrx_uploads.c), [coalescing tests](tests/vrx_coalesce.c), [SDL test doubles](tests/vrx_test_gpu.c) and [fixture](tests/vrx_test_gpu.h), [baseline runner](tests/vrx_baseline.sh), [CPU comparisons](tests/vrx_baseline.c), [GPU timestamps](tests/vrx_gpu_time.c) |

- Check dependency direction against [the architecture](docs/architecture.md). Verify consumers can use the migrated public API without private include paths. Update the design when boundaries change.
- Remove superseded files and update the file map above, build inputs, test commands and baseline scripts after each move.
- Keep the [test commands](vendor/vrx/README.md#tests) current as compilation units change. Run the stream, backend, resource, upload, coalescing and baseline suites with warnings as errors, plus new compiler and graph tests.
- From the repository root, run `bake rebuild` after public header changes and `bake rebuild -r` for full integration. Run configured lint and type checks and smoke-test with `bake run apps/demo1`.
- Complete the [performance comparison](#performance-and-regression-tracking), document unresolved regressions and link follow-up tasks. Remove superseded contracts and update examples before closing each milestone.
