# VRX completed milestones

Keep the most recently completed milestone first. See the [active roadmap](TODO.md) and [agent workflow](AGENTS.md#vrx-roadmap-workflow).

<!-- Insert completed sections below this comment. Use this template.

## N. Original milestone title

Completed YYYY-MM-DD

Paste the original checked tasks and completion criteria here.

### Decisions and deviations

Explain key decisions, what changed from the plan and why.

### Verification

List commands, outcomes and evidence that the completion criteria were met.

### Performance

Where applicable, record workload, hardware, backend, baseline and measured results with units.
-->

## 5. Separate batching, allocation planning and T2 emission

Completed 2026-12-13

- [x] Before restructuring, capture the [Milestone 4 persistent-worker workloads](docs/benchmarks.md#persistent-worker-comparison). Time resource resolution, validation, batching, instance gathering, allocation planning, copy planning and T2 emission separately. Reconcile stage times with the serial interval on each trial, accounting for nested timers. Audit repeated lookups and validation across stages while preserving the checks at each trust boundary.
- [x] Measure T1 and T2 bytes per input draw and emitted batch. Evaluate compact internal representations against handle, range and lifetime tests.
- [x] Compare contiguous, fragmented and interleaved destination writes with the same useful payload. Measure copy count, bytes and planning time and verify destination contents against reference replay.
- [x] Move batching and emission from `vrx_t2.c` into `compiler/` and SDL validation and replay from `vrx_t2_sdlgpu.c` into `backend/sdlgpu/`. Share a private T2 contract between emitter and replay.
- [x] Build explicit compiler stages for scheduling, phase partitioning, local ordering, batch formation, allocation and copy planning, then T2 emission. Keep backend replay independent of optimization policy.
- [x] Define a private batch plan per phase with ordered packet ranges, binding requirements, instance counts and allocation needs. Give each phase its own scratch space and results. Assign shared offsets and emit commands in declared order. Test that varying independent planning order preserves instance order, side effects, binding state and rollback on failure.
- [x] Extract batch compatibility from vrx_t2cmd_same_batch. Compare complete effective state, geometry ranges, instance layout and shader semantics. Require permission to combine draws and preserve observable instance order and IDs.
- [x] Generalize transform-index gathering into instance-data gathering once a second layout is covered by tests. Retain the transform API only where it provides meaningful matrix allocation or validation.
- [x] Select direct or instanced draws using measured costs and backend limits. Split oversized batches. Keep ordered phases limited to compatible adjacent work.
- [x] Deduplicate pipeline, material, buffer, texture, sampler and other binding state during emission. Invalidate cached state when required. Keep T2 validation before GPU replay.

**Done when** reference and optimized results agree for mixed indexed and array draws, repeated meshes, incompatible bindings, side effects, batch limits and order-sensitive draws.

### Decisions and deviations

- The compiler used two independent cursors to rediscover the same batches while reserving and emitting tables. The [phase plans](vendor/vrx/src/compiler/plan.h) now store ordered packet ranges, instance spans and table needs. Each phase has disjoint scratch and results. The [compiler](vendor/vrx/src/compiler/compile.c) dispatches phase jobs serially. Only ordered assembly assigns requests and emits commands. Parallel compilation remains future work.
- Recording verifies the unique frame storage handle before compacting indexed T1 to 80 B. Full geometry handles and ranges survive. The [registry](vendor/vrx/src/resources/registry.c) resolves pinned descriptors once at each trust boundary. Range, usage, matrix coverage, stale generation and retirement checks remain in force.
- The [draw contract](vendor/vrx/README.md#draw-contract) requires explicit permission to combine or split. The second instance layout carries sequence and original local ID. Side effects and raw-ID-sensitive draws stay indivisible. A measured two-input threshold applies within a single phase and ordering interval. The SDL limit defaults to the uint32 count domain and can be lowered before begin.
- The [emitter](vendor/vrx/src/compiler/emit.c) consumes complete copy and draw plans. It preserves compatible bindings across phases and emits changed texture/sampler ranges from immutable material tables. The [private T2 contract](vendor/vrx/src/vrx_t2.h) is shared with [validation](vendor/vrx/src/backend/sdlgpu/validate.c) and [replay](vendor/vrx/src/backend/sdlgpu/replay.c). The backend checks coverage and binding state while mapped and performs no batching or copy selection.

### Verification

- `bash tests/vrx_baseline.sh`, `bash tests/vrx_baseline.sh --extended` and `bash tests/vrx_baseline.sh --gpu` passed eight CPU suites with warnings as errors. All 32 standard rows matched the CPU oracle and reproduced command counts and footprints. The 24 shared M4 rows retained draw, instance and transfer totals. The 22 shared M1 rows retained logical work and draw counts.
- [Planning tests](tests/vrx_planning.c) compared T2 and staging bytes across declared and shuffled completion in both modes. Cases include mixed indexed and array draws, repeated meshes, distinct layouts, empty phases, side effects, a three-instance limit and splits inside a draw. Exhaustion and late emission failure rolled back generated storage. Invalid, missing and mismatched sampler ranges failed before unmapping. [Resource tests](tests/vrx_resources.c) checked actual SDL slot ranges, pipeline invalidation, pinning and fence retirement. The ordering, range, dispatch, upload and overlap suites passed.
- `bake rebuild`, `bake rebuild -r` and `bake run apps/demo1 -- --frames 4` passed. The offscreen comparison matched 480,000 pixels. Both paths rendered 34 instances with 226 useful and 228 transferred bytes. Reference emitted three draws and five copies, optimized two draws and three copies.
- Clang 19 syntax, warnings and static analysis, clang-format, Bash syntax, strict mypy, Doxygen and `git diff --check` passed. Installed public headers matched their sources and compiled individually. The demo, resource tests and README frame example compiled against installed headers. GCC AddressSanitizer, UndefinedBehaviorSanitizer and leak checks passed all eight suites and the extended run. All seven [Mermaid diagrams](docs/architecture.md) rendered with Mermaid 12.3.0 in headless Chrome. Local Markdown links resolved. Shared Bake output, display, leak inspection and diagram rendering used host access. No separate project lint or typecheck target was found.

### Performance

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0. The [comparison](docs/benchmarks.md#milestone-5-comparison) links [M1](docs/vrx-baseline.csv), [M4](docs/vrx-milestone-4.csv), the [instrumented before build](docs/vrx-milestone-5-before.csv), [M5](docs/vrx-milestone-5.csv) and all raw persistent trials. The 4,040 [persistent observations](docs/benchmarks.md#persistent-compiler-workloads) include an unchanged control and two runs per instrumented build. Each group used 101 trials after one warm-up. Per-lookup timing inflated the old serial interval. The [timing audit](docs/benchmarks.md#compiler-timing-and-trust-boundaries) accounts for nested timers and compares elapsed times to the control.

At eight workers serial medians were 2.446 and 2.455 ms for identical 100k and 3.731 and 3.718 ms for four phases, versus 2.484 and 3.736 ms in the control. Four-phase T2 fell from 110,700 to 29,100 B. Contiguous, fragmented and interleaved writes transferred 65,536 B each with one, 8,192 and 8,192 optimized copies. [Milestone 6](TODO.md#6-measure-cpu-optimizations-independently) tracks remaining regressions including short frames and single-worker recording.

The GeForce RTX 5080 with driver 620.73.04 produced twelve [Vulkan samples](docs/vrx-milestone-5-gpu.csv). Median command-buffer time was 9,088 ns versus 8,208 ns in M4 and 10,048 ns in M1. CPU time including waits was 15.00 ms versus 16.03 and 15.19 ms respectively.

## 4. Separate recording, scheduling and phase ordering

Completed 2026-12-13

- [x] Before splitting the stream, capture separate recording, worker synchronization and gathering timings plus T1 bytes per input draw. Preserve the existing end-to-end series. Add phase partitioning and local sort timings as those stages land.
- [x] Run fixed workloads with 1, 2, 4 and 8 persistent workers. Measure recording speedup separately from serial compilation and report thread startup outside the steady-state interval.
- [x] Compare phase-local sorting with the Milestone 3 global radix path on equivalent legal orderings. Keep a separate correctness check for depth and painter order.
- [x] Retain individual timing samples and report median, P95 and P99 for extended runs using the [sampling guidance](docs/benchmarks.md#future-comparisons).
- [x] Split `vrx_stream.c` between `recording/` for packet production and `compiler/` for scheduling, gathering and sorting. Move sort keys into private compiler headers.
- [x] Introduce frame, worker encoder, logical pass and phase descriptors. Start with an explicit pass sequence independent of pass IDs. Declare render attachments, load/store operations and phase order separately from physical pass boundaries.
- [x] Keep thread-local arenas and compact packet references. Record phase, pipeline, material, geometry, instance data, depth and logical sequence as appropriate. Define side effects and explicit ordering boundaries. Default to strict ordering unless reordering is permitted.
- [x] Move gathering, partitioning and key generation inside frame compilation. Seal recording before compilation and reject mutation of the compiled snapshot. Expose begin, record, compile and submit as the normal lifecycle.
- [x] Implement strict painter order, front-to-back, back-to-front, opaque state grouping and explicitly unordered phases. Use depth before state for conventional alpha blending. Resolve ties with deterministic logical IDs independent of worker assignment.
- [x] Keep radix sorting as an internal phase algorithm. Skip unnecessary sorts. Choose key widths from measured limits and validate compact IDs. Remove caller-built VRX_KEY_MAKE keys, public sort prerequisites and redundant sort paths after migrating callers.
- [x] Allow multiple phases in one physical render pass. Reset binding state at actual pass boundaries and incompatible layout changes.

**Done when** shuffled worker submissions produce the same required ordering, transparent draws sort across materials, UI painter order survives batching, and empty frames compile without a manual sort.

### Decisions and deviations

- The old packed key coupled pass identity and binding choices to draw order. A caller could mutate the stream after sorting or sort transparent work by material. The [frame API](vendor/vrx/README.md#frame-lifecycle) copies explicit declarations, hands out generation-bound encoders and seals all producer inputs at compilation. Recompilation uses the same inputs. A failed compile rolls back generated reservations and leaves recording closed. Public key construction, sorting, stream clearing and writable sorted entries are gone.
- [Recording](vendor/vrx/src/recording/encoder.c) owns cache-line-aligned workers and typed packets. A 16-byte header precedes each copied payload. [Scheduling](vendor/vrx/src/compiler/schedule.c) gathers 16-byte references and partitions them in declared order. Pass IDs retain the prior 8-bit domain. Up to 65,536 phases per frame and 16-bit pipeline and material indices fit the header with room for full 32-bit depth and sequence. The measured workloads use up to 100,000 logical IDs, four phases and 256 materials. Tests also exercise the compact limits and high sequence and depth bits.
- [Local ordering](vendor/vrx/src/compiler/sort.c) first establishes unique sequence within each phase, then splits at boundaries and isolates side effects. Stable radix uses 32-bit sequence, depth or binding state and up to 64 bits for opaque state plus depth. It skips ordered ranges and constant digits. Both modes use that order. Independent CPU expectations check the results.
- The [current rendering path](docs/architecture.md#current-recording-and-ordering) supports one frame color attachment. Logical passes explicitly clear, load or discard, then store or discard. Each declaration produces one physical pass including empty passes. Phases retain compatible bindings but stop batch formation. Pipeline and indexed/array layout changes invalidate bindings. The demo places its mesh and particles in two phases sharing one pass. Batching, allocation planning, T2 emission and SDL dispatch remain in their existing modules.

### Verification

- `bash tests/vrx_baseline.sh`, `bash tests/vrx_baseline.sh --extended` and `bash tests/vrx_baseline.sh --gpu` passed the seven CPU suites with warnings as errors. All 24 standard rows matched Milestone 3 and the instrumented before run for logical inputs, draws, batches, instances, bindings, requests, copies and transfer totals. The GPU runner's CPU repeat reproduced command, footprint and transfer counts. The 22 matching Milestone 1 rows preserved the logical inputs and draw counts.
- [Compiler tests](tests/vrx_compiler.c) exercise all five policies under 16 shuffled assignments across 1, 2, 4 and 8 encoders in both modes. Near red over far blue yields 0.5 red across materials, with equal and different pipelines. Expanded instance indices preserve painter order through batching and isolate side effects and explicit boundaries. Tests cover reversed pass IDs, ties, duplicate sequences, clear-only and empty frames, invalid declarations and incompatible layouts. [Recording tests](tests/vrx_stream.c) check stale encoders, capacity, by-value draws, sealed writes and range validation. [Dispatch tests](tests/vrx_backend_dispatch.c) check attachment operations and validation before unmapping.
- `bake rebuild`, `bake rebuild -r` and `bake run apps/demo1 -- --frames 4` passed. The two 800 × 600 targets matched all 480,000 pixels, with 34 instances in three reference or two optimized draws and 226 useful / 228 transferred bytes. Twelve swapchain frames returned paired CPU and GPU samples.
- Clang 19 syntax, warnings and static analysis passed. Each installed public header matched its source and compiled independently. The demo, compiler tests and README frame example compiled with installed headers only. GCC AddressSanitizer, UndefinedBehaviorSanitizer and leak checks passed across all seven suites and the extended run. Bash syntax, strict mypy on the summary script, clang-format, Doxygen and `git diff --check` passed. All seven Mermaid diagrams rendered with Mermaid 12.3.0 in headless Chrome. All 113 local Markdown links resolved. The repository has no separate lint or typecheck target. Shared Bake outputs, video, debugging, leak inspection and diagram rendering used host access.

### Performance

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0. The [standard comparison](docs/benchmarks.md#milestone-4-comparison) includes [Milestone 1](docs/vrx-baseline.csv), [Milestone 3](docs/vrx-milestone-3.csv), the [instrumented before build](docs/vrx-milestone-4-before.csv) at `6ac46f7` and [Milestone 4](docs/vrx-milestone-4.csv). Five timed trials followed one warm-up, including thread startup for parallel rows. Optimized four-worker identical 100k fell from 4.55 to 3.06 ms versus M3. Indexed T1 remained 88 bytes per draw. Empty and one-draw medians increased by 10 and 71 ns over the instrumented before run.

The [persistent-worker comparison](docs/benchmarks.md#persistent-worker-comparison) retains 3,232 observations across two workloads, four worker counts, two builds and two runs. Each group has 101 samples after one warm-up, with startup measured separately. See the [median, P95 and P99 results](docs/vrx-milestone-4-percentiles.csv). At eight workers the two identical recording speedups were 5.43× and 4.66×. Four-phase recording reached 4.44× and 5.22×. Gathering and local ordering cost more than the old global path. [Milestone 6](TODO.md#6-measure-cpu-optimizations-independently) tracks these costs and remaining regressions.

On the GeForce RTX 5080 with driver 620.73.04, [Vulkan samples](docs/vrx-milestone-4-gpu.csv) gave an 8,208 ns median command buffer versus 10,832 ns in M3 and 10,048 ns in M1. CPU time including waits was 16.03 ms versus 14.85 and 15.19 ms respectively. The normal demo retained two draws, 33 instances and 148 transferred bytes. T1 used 224 bytes, T2 used 376 bytes and peak working bytes were 1,020.

## 3. Replace replicated uploads with destination-aware copies

Completed 2026-12-13

- [x] Move frame allocation and upload tracking into `resources/` as the ring and transform allocation contracts change. Keep SDL mapping and fence operations in the backend.
- [x] Change the allocation contract first. Return a mapped CPU span and a destination slice. Record source, destination and length for each upload, including transforms and compiler-generated instance indices.
- [x] Keep fenced staging and separate linear vertex, index and storage destination arenas per frame slot. Respect SDL usage restrictions. Define capacity, alignment, initialized padding and overflow behavior for each arena.
- [x] Join producers before consuming their writes. Finish compiler allocations before freezing the upload plan. Validate staging generation and referenced ranges before unmapping.
- [x] Change T2 emission and SDL validation together. Remove the fixed three-copy prefix, zero-source-offset requirement and one-copy-per-buffer mask. Validate exact required coverage, bounds and legal destinations.
- [x] Merge copies only within a dependency-safe interval when both resource pairs match, both ranges are contiguous in the same direction and backend restrictions hold. Preserve overlapping write order.
- [x] Update the demo, transform allocation, backend dispatch expectations and README examples. Remove the old replicated upload path.

**Done when** empty frames upload nothing, storage-only frames touch only storage, and 8 MiB of vertices, 2 MiB of indices and 6 MiB of storage transfer 16 MiB before padding. Test gaps, overlap, multiple copies per destination and frame-slot reuse.

### Decisions and deviations

- The old allocator lost the intended destination, so the compiler copied one staging range to every GPU buffer. The [allocation contract](vendor/vrx/README.md#frame-allocation) now returns a mapped span and one frame-generation GPU slice. A short atomic critical section reserves both offsets and a request index together. The caller budgets each arena and the request count, including generated instance tables. Failure consumes no capacity.
- The [resource layer](vendor/vrx/src/resources/frame_allocator.c) manages one staging arena and independent vertex, index and storage partitions per slot. Each GPU buffer has one SDL usage. Mapping, unmapping, submission and fence waits remain in the backend. Requests round up to four bytes with zeroed tails. Draws cannot reference padding or alignment gaps.
- After workers join, the compiler validates bindings against useful ranges, gathers instance indices, then freezes the ordered requests. Recompilation replaces compiler reservations and invalidates earlier lists. Failed compilation rolls back the generated reservations. The [upload path](docs/architecture.md#current-upload-path) shows the demo layout and module boundaries.
- Reference mode emits each request separately. The [coalescer](vendor/vrx/src/compiler/coalesce.c) scans only adjacent requests in the pre-render interval. The [backend](vendor/vrx/src/backend/sdlgpu/validate.c) validates source generation, plan revision, ordered coverage, bounds, storage identities and each instance table before unmapping. It resolves CPU reads through source offsets. The public dynamic selectors, single dirty range and replicated prefix are gone.

### Verification

- `bash tests/vrx_baseline.sh --gpu` passed all six CPU suites with warnings as errors, 24 workload and mode combinations, an offscreen comparison and twelve paired swapchain timings. All 22 shared rows matched both prior snapshots and a fresh pre-change run for correctness, inputs, draws, batches, instances, bindings, requests and useful bytes. Every nonempty shared row transferred one third as many bytes. A repeat CPU run reproduced all 24 rows for correctness, counts, byte totals, peak memory and T2 sizes.
- [Upload tests](tests/vrx_uploads.c) cover joined mixed producers, useful subranges, gaps, padding, capacity failures, rollback and stale plans of identical size. [Coalescing tests](tests/vrx_coalesce.c) exercise mismatched resources, opposite directions, overflow and ordered overlapping writes in both modes. [Dispatch tests](tests/vrx_backend_dispatch.c) check slot reuse, independent offsets, multiple copies per destination, omitted and duplicate writes, illegal targets, stale mappings and rejection before unmap. Empty frames emitted no uploads. A five-byte storage request touched only storage and transferred eight bytes.
- `bake rebuild`, `bake rebuild -r` and `bake run apps/demo1 -- --frames 4` passed. The two 800 × 600 targets matched all 480,000 pixels. Both rendered 34 instances with 226 useful and 228 transferred bytes. Reference emitted three draws and five copies. Optimized emitted two draws and three copies.
- Clang 19 syntax, warnings and static analysis passed. Each refreshed Bake header matched the source and compiled independently. The demo compiled using installed VRX headers alone. GCC AddressSanitizer, UndefinedBehaviorSanitizer and leak checks passed on all six CPU suites. Bash syntax, clang-format on the demo, resource and compiler modules, changed public headers and new tests, Doxygen and `git diff --check` passed. All six Mermaid diagrams rendered in headless Chrome with Mermaid 12.3.0. All 68 local Markdown links resolved. There are no separate lint or typecheck targets. Shared Bake outputs, video, leak inspection and diagram rendering required host access after sandbox restrictions.

### Performance

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0. The [new snapshot](docs/vrx-milestone-3.csv) uses the [same CPU measurement interval](vendor/vrx/README.md#tests) as [Milestone 2](docs/vrx-milestone-2.csv). Compare the [original snapshot](docs/vrx-baseline.csv) for the pre-registry measurements. Optimized medians below use five begin-through-compile samples after one warm-up. CPU workloads use SDL test doubles. Transfer counts describe encoded T2 copies. The mixed workload was also measured against an isolated build of `4a3797c` with the same three writes and the old allocation API.

| Workload | Useful B | Previous transfer B | New transfer B | New optimized copies |
|---|---:|---:|---:|---:|
| Empty | 0 | 0 | 0 | 0 |
| One mesh | 80 | 240 | 80 | 1 |
| Each 100k scene | 8,000,000 | 24,000,000 | 8,000,000 | 1 |
| Each 64-layer scene | 5,120 | 15,360 | 5,120 | 1 |
| 8,192 five-byte writes | 40,960 | 196,608 | 65,536 | 1 |
| 8 MiB vertices, 2 MiB indices, 6 MiB storage | 16,777,216 | 50,331,648 | 16,777,216 | 3 |
| Normal demo frame | 146 | 624 | 148 | 3 |

| Workload | Workers | Milestone 1 ns | Milestone 2 ns | Fresh before ns | Milestone 3 ns |
|---|---:|---:|---:|---:|---:|
| Empty | 1 | 160 | 160 | 201 | 200 |
| One mesh | 1 | 350 | 320 | 381 | 371 |
| Sorted 100k | 1 | 3,228,142 | 4,269,421 | 4,212,265 | 4,202,115 |
| Identical 100k | 1 | 3,243,440 | 4,244,765 | 4,267,958 | 4,289,048 |
| Identical 100k | 2 | 4,533,866 | 5,358,379 | 5,318,214 | 5,078,836 |
| Identical 100k | 4 | 3,832,944 | 4,804,012 | 4,517,325 | 4,551,099 |
| Unique 100k | 1 | 7,354,486 | 8,294,185 | 8,347,544 | 8,378,261 |
| 100k with 256 random materials | 1 | 3,996,490 | 5,906,495 | 6,010,931 | 5,756,996 |
| 64 transparent layers | 4 | 54,082 | 54,061 | 53,781 | 61,896 |
| 64 painter layers | 4 | 52,849 | 54,832 | 53,290 | 62,697 |
| 8,192 five-byte writes | 1 | 27,691 | 27,141 | 27,361 | 67,727 |
| Mixed 16 MiB | 1 | — | — | 139,211 | 153,518 |

Tiny uploads cost more CPU. Reserving two ranges, recording each mapping, zeroing each tail and planning copies took 67.7 µs versus 27.1 µs in Milestone 2. That scene's measured peak grew from 66,633 to 197,680 bytes. Copy-only frames skip the searchable draw-range index. The unique-mesh scene coalesced 100,001 requests to one copy, with peak working bytes rising from 29,725,092 to 32,525,088. Reference mode emitted all 100,001 copies.

The SDL Vulkan demo ran on an NVIDIA GeForce RTX 5080, driver 620.73.04. Median GPU command-buffer time was 10,832 ns versus 9,984 ns in Milestone 2 and 10,048 ns in Milestone 1. Median CPU frame time including waits was 14.85 ms versus 16.55 ms and 15.19 ms respectively. The normal frame kept two draws, 33 instances, two pipelines, two material binds, five buffer binds and four requests. T2 grew from 308 to 356 bytes and peak working bytes from 876 to 988. The 76.3% transfer reduction did not reduce median GPU time in this twelve-frame sample.

## 2. Establish resource identity, ownership and lifetimes

Completed 2026-12-13

- [x] Introduce `resources/` with the buffer registry. Put public handle and descriptor declarations in `include/vrx/` and keep registry entries and allocator internals private.
- [x] Define typed generational handles for buffers, textures, samplers, pipelines, materials and geometry. Implement the buffer registry first. Keep physical allocation and backend pointers private. Specify stale-handle rejection and generation wraparound.
- [x] Separate descriptors from allocations. Describe size, usage, memory class (GPU, upload or readback) and debug name independently of lifetime (persistent, frame, transient or imported).
- [x] Define buffer slices as handle, byte offset and byte size. Define geometry using vertex and index slices, stride, index format and count. Use the same draw contract for static and dynamic geometry.
- [x] Track frame generations for dynamic slices. Pin referenced resources through recording and submission. Retire owned allocations after the last referencing fence completes. Define cancellation and skipped-swapchain behavior. Keep imported resources under external ownership.
- [x] Migrate draw payloads, static registrations, demo and tests. Remove application-visible reserved dynamic handles once frame allocation returns slices in milestone 3.

**Done when** tests reject stale and cross-frame references, overflowing ranges, invalid alignment and incompatible usage. Reusing a slot cannot change a recorded draw or free an in-flight allocation.

### Decisions and deviations

- The [public contracts](vendor/vrx/README.md#resource-identity-and-ownership) define six distinct handle types. Only buffers have a registry. Each 64-bit ID contains an eight-bit slot and a nonzero 56-bit generation. One monotonic sequence covers registration and frame begin across registries. Exhaustion stops issuance permanently.
- The [private registry](vendor/vrx/src/resources/registry.c) owns metadata and retirement. SDL creates and destroys native objects and reports fence completion. Descriptors carry placement, size, usage and a copied debug name. Creation gives persistent ownership, import borrows, and dynamic slices last one frame. Graph transients remain a declared lifetime for later planning.
- `vrx_stream_begin` attaches recording to a frame. All compilation, including array-only work, requires an active registry and ring. Workers mark shared static slots on first use. Release rejects new references immediately. Recording pins survive stream clears and compilation. Submitted frames retain allocation pointers independently of slot reuse. Cancellation, failed acquisition and skipped presentation drop recording pins. Partial replay retains them through the fence. A missing submission fence requires device idle before retirement.
- Both draw forms use bounded geometry slices. T2 preserves the slice and stride or index format. Index width can vary per binding. Vertex offsets and strides use four-byte alignment. Index contents and pipeline layout compatibility remain caller responsibilities.
- The reserved dynamic roles still select replicas of one staging allocation. Removing them depends on the destination slices in [milestone 3](#3-replace-replicated-uploads-with-destination-aware-copies). No upload strategy changed.

### Verification

- `bash tests/vrx_baseline.sh --gpu` passed the stream, backend dispatch, [resource lifetime](tests/vrx_resources.c) and CPU baseline suites with warnings as errors. All 22 workload/mode rows matched the Milestone 1 and fresh pre-change runs for correctness, draws, batches, instances, bindings, requests, copies and useful/transferred bytes.
- Tests reject stale handles after registry recreation and slot reuse, old vertex/index/matrix slices at identical offsets after cancellation or slot rotation, malformed T2, invalid usage and alignment, and overflowing ranges. A full registry reused its only free slot with two fences outstanding. The recorded draws bound the original object, and the final referencing fence released it exactly once. Failed waits, cancellation, missing targets, acquisition failures, partial replay, submission failure and external ownership were exercised. An isolated build seeded one generation below the maximum issued the last ID and rejected repeated allocations and frame begin without wrapping.
- `bake rebuild` and `bake rebuild -r` passed. The demo also compiled against the refreshed Bake headers alone. `bake run apps/demo1 -- --frames 4` passed. The GPU runner matched all 480,000 offscreen pixels, with 34 instances in three reference draws and two optimized draws, and captured twelve paired swapchain timings.
- Clang 19 syntax, warnings and static analysis, standalone public header compilation, Bash syntax, clang-format on the demo and new files, Doxygen and `git diff --check` passed. GCC AddressSanitizer, UndefinedBehaviorSanitizer and leak checks passed for all four CPU suites. The repository has no separate lint or typecheck target. Bake output writes, display access and leak inspection required host access after sandbox restrictions.

### Performance

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0. Optimized CPU time in nanoseconds is the median of five begin-through-compile samples after one warm-up. The new run includes backend and stream begin with SDL test doubles. Cancellation and the independent oracle are outside the timed interval. Compare the [original snapshot](docs/vrx-baseline.csv) and [full new snapshot](docs/vrx-milestone-2.csv) for reference mode and per-stage results.

| Workload | Workers | Milestone 1 ns | Fresh before ns | Milestone 2 ns |
|---|---:|---:|---:|---:|
| Empty | 1 | 160 | 140 | 160 |
| One mesh | 1 | 350 | 281 | 320 |
| Sorted 100k | 1 | 3,228,142 | 3,319,313 | 4,269,421 |
| Identical 100k | 1 | 3,243,440 | 3,629,874 | 4,244,765 |
| Identical 100k | 2 | 4,533,866 | 4,383,514 | 5,358,379 |
| Identical 100k | 4 | 3,832,944 | 3,661,323 | 4,804,012 |
| Unique 100k | 1 | 7,354,486 | 8,015,333 | 8,294,185 |
| 100k with 256 random materials | 1 | 3,996,490 | 3,905,871 | 5,906,495 |
| 64 transparent layers | 4 | 54,082 | 53,941 | 54,061 |
| 64 painter layers | 4 | 52,849 | 55,674 | 54,832 |
| 8,192 five-byte uploads | 1 | 27,691 | 27,592 | 27,141 |

The indexed payload grew from 28 to 72 bytes. Each vertex or index binding grew from 12 to 24 bytes. Peak working bytes for identical 100k rose from 15,725,164 to 20,125,188 and unique 100k from 22,925,092 to 29,725,092. With identity and range checks, single-worker identical, unique and random-material CPU times rose 30.9%, 12.8% and 47.8% against the archived baseline. Random-material compilation rose from 1.76 to 3.59 ms. All 100k workloads still transfer 24,000,000 bytes for 8,000,000 useful bytes.

The 800 × 600 SDL Vulkan demo ran on an NVIDIA GeForce RTX 5080, driver 620.73.04. Median GPU command-buffer time across twelve frames was 9,984 ns versus 10,048 ns. Median CPU frame time including waits was 16.55 ms versus 15.19 ms. The demo retained two draws, 33 instances, two pipeline binds, two material binds, five buffer binds, four reservations, three uploads and 146 useful / 624 transferred bytes. T2 grew from 272 to 308 bytes and peak working bytes from 756 to 876.

## 1. Establish correctness and performance baselines

Completed 2026-12-13

- [x] Document the frame lifecycle and three representations in [the library README](vendor/vrx/README.md). T0 declares passes and resource dependencies, T1 records logical work, and T2 contains ordered executable commands. Keep swapchain acquisition and submission in the backend.
- [x] Add compiler statistics for input and emitted draws, batches, instances, pipeline/material/buffer changes, requested and emitted copies, useful and transferred bytes, peak memory, and time spent sorting, batching and compiling. Track frame CPU and GPU time separately.
- [x] Capture the current demo and test baselines. Include tiny frames, already sorted input, 100k identical and unique meshes, random materials, transparent overlap, many small uploads and varying worker counts.
- [x] Add a reference execution mode for tests. Use a known legal order, individual draws and separate copies. Compare observable results against optimized execution, including image comparisons where a GPU is available. Preserve required depth and painter order in both modes.
- [x] Record regressions for two known limitations. Pipeline-first keys can put transparent objects in the wrong order across materials. Untyped staging allocations cause every byte to be copied to all three dynamic buffers.

**Done when** a repeatable run reports correctness, command counts, bytes and timings for the same workloads before and after each change.

### Decisions and deviations

- T0 is implicit in the current pass and upload conventions. T1 and T2 retain their existing resource model. Acquisition, validation and submission stay in the SDL backend.
- The full packed key orders state before depth. The regression puts red behind blue and produces 0.25 red instead of 0.5. Both compiler modes now accept a caller-specified order using unique ranks within each pass. The state-first limitation remains for milestone 4.
- The reference compiler preserves individual draws. The CPU oracle applies separate logical writes and checks the expanded instance sequence, bindings and destination bytes independently of T2 batch boundaries. Both SDL paths still emit three separate uploads for any nonempty staging range. The five-byte regression transfers 24 bytes after padding and replication. Destination-aware copies remain in milestone 3.
- Batch formation uses a timed scan and reusable records to avoid clock reads inside each draw. Ring accounting adds one relaxed atomic update per reservation. See the [measurement definitions](vendor/vrx/README.md#measurements) for the scope of peak bytes and timings.

### Verification

- Both original suites and the four-frame demo passed before changes. `bash tests/vrx_baseline.sh --gpu` passed both suites with warnings as errors, 22 CPU workload/mode rows, a pixel comparison and twelve paired frame samples. Repeated runs reproduced the command counts and byte totals.
- `bake rebuild` refreshed the headers. `bake rebuild -r` passed for all packages and applications. `bake run apps/demo1 -- --verify` matched all 480,000 pixels across two independent targets with 34 instances in three reference draws and two optimized draws. `bake run apps/demo1 -- --frames 12` exercised slot reuse.
- Clang 19 syntax and warning checks, static analysis, clang-format on the changed demo, Bash syntax, Doxygen and `git diff --check` passed. GCC AddressSanitizer and UndefinedBehaviorSanitizer passed for all three CPU suites. The repository has no separate lint or typecheck target.
- The sandbox blocked shared Bake outputs, video access and leak inspection. Those checks passed with the required host access. An initial Mesa overlay experiment returned zero GPU times and validation errors from its own resources. The final test uses a temporary Vulkan timestamp layer and reported valid nonzero times without those errors.

### Performance

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0. CPU figures are the median of five begin-through-compile samples after one warm-up. Multiple workers include thread creation and join. The original measurements used the same producers against revision `5d0b5e3` with external timing, the original compile signature and state-first radix sort. Original transparent and painter results failed the required ordering. Their times are included for context.

| Workload | Workers | Original CPU ns | Reference CPU ns | Optimized CPU ns | Optimized draws | Useful / transferred B |
|---|---:|---:|---:|---:|---:|---:|
| Empty | 1 | 90 | 161 | 160 | 0 | 0 / 0 |
| One mesh | 1 | 211 | 290 | 350 | 1 | 80 / 240 |
| Sorted 100k | 1 | 3,091,797 | 9,059,787 | 3,228,142 | 1 | 8,000,000 / 24,000,000 |
| Identical 100k | 1 | 3,085,174 | 9,423,368 | 3,243,440 | 1 | 8,000,000 / 24,000,000 |
| Identical 100k | 2 | 4,720,064 | 11,095,778 | 4,533,866 | 1 | 8,000,000 / 24,000,000 |
| Identical 100k | 4 | 3,716,837 | 10,545,469 | 3,832,944 | 1 | 8,000,000 / 24,000,000 |
| Unique 100k | 1 | 6,918,229 | 9,441,071 | 7,354,486 | 100,000 | 8,000,000 / 24,000,000 |
| 100k with 256 random materials | 1 | 3,631,678 | 13,186,401 | 3,996,490 | 256 | 8,000,000 / 24,000,000 |
| 64 transparent layers | 4 | 57,348 | 62,376 | 54,082 | 64 | 5,120 / 15,360 |
| 64 painter layers | 4 | 52,048 | 52,428 | 52,849 | 64 | 5,120 / 15,360 |
| 8,192 five-byte uploads | 1 | 23,003 | 27,601 | 27,691 | 0 | 40,960 / 196,608 |

The [full CPU snapshot](docs/vrx-baseline.csv) includes sort, batch and compile times, T2 sizes, binding counts, copy counts and peak working bytes. Instrumentation has a measurable cost. The small-upload frame increased from 23.0 to 27.7 µs and the unique-mesh frame from 6.92 to 7.35 ms. Use repeated runs on the same host when interpreting changes.

The 800 × 600 SDL Vulkan demo ran on an NVIDIA GeForce RTX 5080, driver 620.73.04. Median GPU command-buffer time across twelve frames was 10,096 ns originally and 10,048 ns after instrumentation. Median CPU frame time was 15.19 ms including waits. The final demo emitted two draws, 33 instances, two pipeline binds, two material binds and five buffer binds. Four reservations carried 146 useful bytes. Three uploads transferred 624 bytes. T2 occupied 272 bytes and the measured frame working set was 756 bytes. See the [repeatable commands](vendor/vrx/README.md#tests).
