# VRX implementation roadmap

VRX may reorder, combine or remove work only when it preserves the declared outputs and side effects. Recording order may vary across workers. The compiler must derive a legal execution order before optimizing it.

Work through the numbered milestones in order. **Milestones 1–5 deliver the first usable compiler without a render graph.** Milestone 6 contains independent experiments. Start the graph after milestone 5 if scheduling matters more than CPU throughput.

## 1. Establish correctness and performance baselines

- [ ] Document the frame lifecycle and three representations in [README.md](README.md). T0 declares passes and resource dependencies, T1 records logical work, and T2 contains ordered executable commands. Keep swapchain acquisition and submission in the backend.
- [ ] Add compiler statistics for input and emitted draws, batches, instances, pipeline/material/buffer changes, requested and emitted copies, useful and transferred bytes, peak memory, and time spent sorting, batching and compiling. Track frame CPU and GPU time separately.
- [ ] Capture the current demo and test baselines. Include tiny frames, already sorted input, 100k identical and unique meshes, random materials, transparent overlap, many small uploads and varying worker counts.
- [ ] Add a reference execution mode for tests. Use a known legal order, individual draws and separate copies. Compare observable results against optimized execution, including image comparisons where a GPU is available. Preserve required depth and painter order in both modes.
- [ ] Record regressions for two known limitations. Pipeline-first keys can put transparent objects in the wrong order across materials. Untyped staging allocations cause every byte to be copied to all three dynamic buffers.

**Done when** a repeatable run reports correctness, command counts, bytes and timings for the same workloads before and after each change.

## 2. Establish resource identity, ownership and lifetimes

- [ ] Define typed generational handles for buffers, textures, samplers, pipelines, materials and geometry. Implement the buffer registry first. Keep physical allocation and backend pointers private. Specify stale-handle rejection and generation wraparound.
- [ ] Separate descriptors from allocations. Describe size, usage, memory class (GPU, upload or readback) and debug name independently of lifetime (persistent, frame, transient or imported).
- [ ] Define buffer slices as handle, byte offset and byte size. Define geometry using vertex and index slices, stride, index format and count. Use the same draw contract for static and dynamic geometry.
- [ ] Track frame generations for dynamic slices. Pin referenced resources through recording and submission. Retire owned allocations after the last referencing fence completes. Define cancellation and skipped-swapchain behavior. Keep imported resources under external ownership.
- [ ] Migrate draw payloads, static registrations, demo and tests. Remove application-visible reserved dynamic handles once frame allocation returns slices in milestone 3.

**Done when** tests reject stale and cross-frame references, overflowing ranges, invalid alignment and incompatible usage. Reusing a slot cannot change a recorded draw or free an in-flight allocation.

## 3. Replace replicated uploads with destination-aware copies

- [ ] Change the allocation contract first. Return a mapped CPU span and a destination slice. Record source, destination and length for each upload, including transforms and compiler-generated instance indices.
- [ ] Keep fenced staging and separate linear vertex, index and storage destination arenas per frame slot. Respect SDL usage restrictions. Define capacity, alignment, initialized padding and overflow behavior for each arena.
- [ ] Join producers before consuming their writes. Finish compiler allocations before freezing the upload plan. Validate staging generation and referenced ranges before unmapping.
- [ ] Change T2 emission and SDL validation together. Remove the fixed three-copy prefix, zero-source-offset requirement and one-copy-per-buffer mask. Validate exact required coverage, bounds and legal destinations.
- [ ] Merge copies only within a dependency-safe interval when both resource pairs match, both ranges are contiguous in the same direction and backend restrictions hold. Preserve overlapping write order.
- [ ] Update the demo, transform allocation, backend dispatch expectations and README examples. Remove the old replicated upload path.

**Done when** empty frames upload nothing, storage-only frames touch only storage, and 8 MiB of vertices, 2 MiB of indices and 6 MiB of storage transfer 16 MiB before padding. Test gaps, overlap, multiple copies per destination and frame-slot reuse.

## 4. Separate recording, scheduling and phase ordering

- [ ] Introduce frame, worker encoder, logical pass and phase descriptors. Start with an explicit pass sequence independent of pass IDs. Declare render attachments, load/store operations and phase order separately from physical pass boundaries.
- [ ] Keep thread-local arenas and compact packet references. Record phase, pipeline, material, geometry, instance data, depth and logical sequence as appropriate. Define side effects and explicit ordering boundaries. Default to strict ordering unless reordering is permitted.
- [ ] Move gathering, partitioning and key generation inside frame compilation. Seal recording before compilation and reject mutation of the compiled snapshot. Expose begin, record, compile and submit as the normal lifecycle.
- [ ] Implement strict painter order, front-to-back, back-to-front, opaque state grouping and explicitly unordered phases. Use depth before state for conventional alpha blending. Resolve ties with deterministic logical IDs independent of worker assignment.
- [ ] Keep radix sorting as an internal phase algorithm. Skip unnecessary sorts. Choose key widths from measured limits and validate compact IDs. Remove caller-built VRX_KEY_MAKE keys, public sort prerequisites and redundant sort paths after migrating callers.
- [ ] Allow multiple phases in one physical render pass. Reset binding state at actual pass boundaries and incompatible layout changes.

**Done when** shuffled worker submissions produce the same required ordering, transparent draws sort across materials, UI painter order survives batching, and empty frames compile without a manual sort.

## 5. Separate batching, allocation planning and T2 emission

- [ ] Build explicit compiler stages for scheduling, phase partitioning, local ordering, batch formation, allocation and copy planning, then T2 emission. Keep backend replay independent of optimization policy.
- [ ] Extract batch compatibility from vrx_t2cmd_same_batch. Compare complete effective state, geometry ranges, instance layout and shader semantics. Require permission to combine draws and preserve observable instance order and IDs.
- [ ] Generalize transform-index gathering into instance-data gathering once a second layout is covered by tests. Retain the transform API only where it provides meaningful matrix allocation or validation.
- [ ] Select direct or instanced draws using measured costs and backend limits. Split oversized batches. Keep ordered phases limited to compatible adjacent work.
- [ ] Deduplicate pipeline, material, buffer, texture, sampler and other binding state during emission. Invalidate cached state when required. Keep T2 validation before GPU replay.

**Done when** reference and optimized results agree for mixed indexed and array draws, repeated meshes, incompatible bindings, side effects, batch limits and order-sensitive draws.

## 6. Measure CPU optimizations independently

- [ ] Compare radix sorting with counting, hashing and persistent opaque bins keyed by pipeline, material and geometry. Include maintenance and invalidation costs for moving or deleted objects.
- [ ] Compare state-first ordering with coarse front-to-back depth buckets. Measure GPU overdraw and CPU cost together.
- [ ] Benchmark worker-local allocation blocks against per-allocation atomics. Measure contention, unused space and peak capacity before choosing block sizes.
- [ ] Evaluate SDL resource cycling against explicit frame-slot fencing. Document which mechanism owns reuse for each allocation.

**Done when** each retained optimization improves a representative workload with documented tradeoffs and passes the reference comparisons.

## 7. Add dependency-driven scheduling and the render graph

- [ ] Add logical copy and compute work alongside render passes. Declare buffer ranges and texture mip, layer and aspect ranges with stage and access intent. Cover vertex, index, uniform, storage, indirect, sampled, attachment and transfer access.
- [ ] Derive common accesses from geometry, materials and phase attachments. Require additional shader side effects to be declared. Track dependencies per pass or work group, splitting at necessary boundaries.
- [ ] Introduce logical resource versions and explicit edges. Allow a producer version to be declared before workers record its consumers. Reject missing producers, ambiguous writes, undeclared reads and cycles with named diagnostics.
- [ ] Build dependencies for overlapping read-after-write, write-after-read and write-after-write hazards on shared storage. Allow independent compatible reads and disjoint ranges. Account for physical reuse when assigning versions to storage.
- [ ] Mark presentation, exports, readbacks and observable side effects as roots. Cull unreachable work, then topologically schedule live passes with deterministic ties. Preserve explicit sequencing for applications without a graph.
- [ ] Translate access transitions into backend synchronization where required. Start with one queue. Evaluate asynchronous compute only with supported queues, explicit cross-queue synchronization and measured overlap.

**Done when** recording a draw before its culling dispatch and uploads produces a valid schedule. Test independent branches, partial overlaps, multiple versions, side effects, cycles and dead outputs.

## 8. Optimize physical passes and transient memory

- [ ] Merge compatible logical render passes after scheduling. Check attachments, clears, loads, stores, resolves, sampling, side effects and synchronization. Preserve intermediate results where required.
- [ ] Compute first and last use after culling and scheduling. Include all queues and in-flight references. Keep frame allocations distinct from shorter-lived graph resources.
- [ ] Pool compatible transient buffers and textures on SDL GPU. Add physical memory aliasing only on backends that expose it and only when execution guarantees nonoverlapping lifetimes. Emit required reuse barriers.
- [ ] Report logical and physical pass counts, peak transient bytes, pool reuse and attachment traffic.

**Done when** overlapping lifetimes never share unsafe storage, incompatible passes stay separate, and merged and unmerged execution agree on outputs.

## 9. Add GPU-driven rendering incrementally

- [ ] Build persistent geometry, material, object and transform tables. Upload changed ranges only. Allocate per-frame visibility, instance-index, draw-parameter and indirect argument buffers.
- [ ] Add indirect draw support to T2 and backend capability reporting. Verify CPU-generated arguments against direct and instanced rendering first.
- [ ] Add compute frustum culling and argument generation, then evaluate occlusion culling. Declare compute-write to indirect-read and shader-read dependencies. Test empty visibility, capacity limits and visibility changes.
- [ ] Select direct, instanced or indirect execution using capabilities and workload measurements. Evaluate bindless resources and meshlets separately on supporting backends.

**Done when** GPU-generated work matches the reference scene and improves measured frame time on the target workload.

## Implementation and verification checklist

For each milestone, update the README and types first, then implementation, consumers and tests. Introduce modules as their responsibilities become concrete.

| Area | Existing files and callers |
|---|---|
| Public contracts | `include/vrx.h`, `include/vrx/vrx_gcmd.h`, `include/vrx/vrx_key.h` |
| Recording and ordering | `include/vrx/vrx_stream.h`, `src/vrx_stream.c` |
| Allocation and instances | `include/vrx/vrx_gring.h`, `src/vrx_gring.c`, `include/vrx/vrx_transforms.h`, `src/vrx_transforms.c` |
| Compilation and replay | `include/vrx/vrx_t2.h`, `src/vrx_t2.c`, `include/vrx/vrx_t2_sdlgpu.h`, `src/vrx_t2_sdlgpu.c` |
| Integration | [demo1](../../apps/demo1/src/main.c), [stream tests](../../tests/vrx_stream.c), [backend tests](../../tests/vrx_backend_dispatch.c) |

- [ ] Keep the [test commands](README.md#tests) current as compilation units change. Run both suites with warnings as errors, plus new compiler and graph tests.
- [ ] From the repository root, run `bake rebuild` after public header changes and `bake rebuild -r` for full integration. Run configured lint and type checks and smoke-test with `bake run apps/demo1`.
- [ ] Compare against milestone 1 and record workload, hardware, backend and results. Remove superseded contracts and update examples before closing each milestone.

## Design references

- **Recording and ordering** — [bgfx source](https://github.com/bkaradzic/bgfx/tree/master/src), [Bevy sorted and binned phases](https://docs.rs/bevy/latest/bevy/render/render_phase/trait.PhaseItem.html), [Filament renderer](https://github.com/google/filament/tree/main/filament/src)
- **Resource management** — [SDL GPU transfer and cycling guidance](https://wiki.libsdl.org/SDL3/CategoryGPU)
- **Scheduling and lifetimes** — [Frostbite FrameGraph, GDC 2017](https://media.gdcvault.com/gdc2017/Presentations/ODonnell_Yuriy_FrameGraph.pdf), [Unreal Engine RDG](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine), [Granite](https://github.com/Themaister/Granite)
- **GPU-driven rendering** — [The Forge](https://github.com/ConfettiFX/The-Forge)
