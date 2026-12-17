# VRX engineering findings

Evidence through **6H**, 2026-12-17. Start with the [active roadmap](../TODO.md) for current work. [Completed milestones](../TODO-DONE.md) preserve earlier decisions. The [library README](../vendor/vrx/README.md) defines implemented contracts. [Architecture](architecture.md) distinguishes current execution from the target design.

## What the compiler can safely optimize

Workers can record out of order. VRX must preserve declared outputs and side effects regardless of worker completion order. **Establish legal execution order before optimizing state changes.** A global sort cannot express all pass, phase and ordering constraints.

| Milestone | Decision and reason |
| --- | --- |
| [1. Baselines](benchmarks.md#sources-and-measurement-boundaries) | Keep a reference path and measure logical inputs separately from emitted work. CPU tests with SDL doubles end at compilation. Real submission and GPU execution need separate measurements. |
| [2. Resource identity](architecture.md#current-buffer-lifecycle) | Generation-checked buffer handles distinguish reuse from identity. Respect ownership and in-flight pins through retirement. Imported buffers stay caller-owned. Only buffers currently have a registry. |
| [3. Uploads](architecture.md#current-upload-path) | A reservation identifies its destination. Merge adjacent compatible copies within one dependency interval. Preserve unwritten gaps and write order. Replicating staging data to every destination wasted bandwidth. |
| [4. Ordering](architecture.md#current-recording-and-ordering) | Explicit pass order and phase policies determine which T1 packets may move. Preserve strict order and cuts. Multiple phases can share one physical pass. |
| [5. Compilation](benchmarks/baselines.md#milestone-5-comparison) | Plan batches once per phase, assign storage in execution order and emit private T2 commands from those plans. Allocation and emission must agree even when workers finish out of order. |

## Which optimizations earned their place

- **[6A controls](benchmarks/controls.md#milestone-6a-controls).** Match useful work, images and timing boundaries before attributing a speedup. In the [6G.1 repeat](benchmarks/scaling.md#matched-6a-draws), CPU medians through submission fell 14–34% across the three 4,096-instance cases while GPU medians moved less than 1%.
- **[6B placement](benchmarks/allocation.md#milestone-6b-upload-allocation-and-fragmentation).** Mirror destination offsets when the staging budget fits. Reserve equal writes in bulk and keep the logical request log. Source fragmentation can prevent coalescing even when destinations are dense.
- **[6C validation](benchmarks/validation.md#milestone-6c-validation-and-recording-efficiency).** Validate in worker arena order before sorting. Following material-sorted pointers roughly doubled the cost of the same checks in the locality experiment. Record typed packets directly.
- **[6D sorting](benchmarks/ordering.md#milestone-6d-gathering-sorting-and-opaque-binning).** Count phases during gathering, reuse keys, place dense IDs directly and retain stable radix for sparse IDs. Keep state-first ordering where legal. The [larger depth trials](benchmarks/policies.md#depth-bands-and-fragment-cost) qualify the original 800 × 600 result. With clustered materials and expensive shading at 3200 × 2400, eight explicit bands cut passing layers from eight to two and GPU time from 556 to 195 µs. Cycling materials kept eight layers and cost 64 draws instead of eight. Use measured rejection and shader cost to justify bands.
- **[6E parallel work](benchmarks/parallelism.md#milestone-6e-parallel-phase-compilation).** In the [mixed GPU frames](benchmarks/policies.md#shared-geometry-in-mixed-frames), local compatibility proofs retained the fast batch scan for 92k of 100k world inputs. Against [frame-only classification](benchmarks/integrated.md#local-compatibility-and-bindings), the batch savings covered the extra ordering work in all seven mixed scenes, saving 218–430 µs of median compilation. Use the caller's synchronous executor for independent phase jobs, arena validation and disjoint table writes. Keep inline execution available. In the [four-worker repeat](benchmarks/contention.md#dispatch-latency-and-imbalance), three dispatches paid at 16,384 random packets under Flecs contention. Adding 20 µs per launch erased the median gain in [both pool orders](benchmarks/integrated.md#compiler-contention), though automatic dispatch still reduced P99 relative to its own inline control.
- **[6F emission](benchmarks/emission.md#milestone-6f-allocation-planning-and-t2-emission).** Reserve generated tables together. Keep the single-pass inline writer and use parallel emission for sufficiently large lists. Keep the four-worker floor and 16,384 planned draws. [Earlier dispatch based on bytes or sampler changes](benchmarks/contention.md#emission-policy-under-load) helped some idle pools but increased aggregate CPU and sometimes worsened tails under load.

## Where frame time goes

[6G.1 scaling](benchmarks/scaling.md#scaling-results) used a Ryzen 7 7800X3D and RTX 5080 with SDL Vulkan, one recording thread, inline compilation and an offscreen target. Each row has 100k inputs and 14.6 MB of uploads. Times are first-run continuous medians in ms. CPU ends at submission and includes replay. GPU covers copies and rendering and can overlap CPU work.

| Scene | Native draws | CPU | SDL replay | GPU |
| --- | ---: | ---: | ---: | ---: |
| Identical | 1 | 3.58 | 0.006 | 0.58 |
| 256 materials | 256 | 3.85 | 0.079 | 0.59 |
| Four phases | 4 | 3.80 | 0.005 | 0.59 |
| Mixed | 20,204 | 7.73 | 2.33 | 0.90 |
| Unique | 100,000 | 23.11 | 14.80 | 2.19 |

**The bottleneck changes with physical draw count.** Preparation and recording consumed about 71% of CPU time for identical geometry. For unique geometry, replay consumed 64% and backend validation took 2.74 ms. Replay rose from about 87 ns/draw at 1k to 148 ns/draw at 100k. The [6G.3A direct comparison](benchmarks/replay.md#direct-sdl-recording) narrowed the cause. With unique geometry, direct SDL itself rose by 41–46 ns/draw against 47–48 ns for VRX. Fixed bindings stayed nearly flat. VRX added about 12 ns/draw at 100k in either order. Cache counters were unavailable and SDL and driver costs remain combined.

[Direct SDL with packed meshes](benchmarks/policies.md#vertex-and-index-rebinding) reduced 100k replay from 131–140 to 55–67 ns/draw by binding each buffer once. Both bindings contributed. [Independent rotations](benchmarks/integrated.md#local-compatibility-and-bindings) confirmed the joint savings in all positions. At 100k vertex-only replay beat index-only only when vertex ran first. Keeping vertex binding fixed saved more GPU time, but the single-binding CPU ranking varied. Keep VRX's zero draw offsets. A base vertex can change shader-visible IDs. Test first index separately with varied slices and account for encoding and validation costs before adopting it. The direct loop still paid for the original T2 and used simple shaders and tiny textures.

[Validation](benchmarks/replay.md#validation-cost-and-probe-overhead) scales with both command count and nested data. One draw can check 100k instances and one copy can check 100,001 requests. Budget from ordinary totals. Per-command clocks raised unique validation from 2.65 to 20.06 ms. [Sparse uploads](benchmarks/replay.md#geometry-residency-and-queue-waits) instead filled the queue, with 3.89 ms waiting for slot reuse alongside 3.31 ms replay. Residency consistently reduced fill and transfer, while the earlier T1 gap shrank with alternating order.

[Competing Flecs work](benchmarks/contention.md#real-frames-with-competing-simulation) changes the best pool size. With an independent eight-thread simulation updating 100k transforms, eight compiler workers roughly halved unique compile time, yet completed frames rose only from 39.8 to 40.9 per second in the first run. Two workers led both initial mixed runs at 124 and 126 frames/s despite slower compilation. [Longer controls](benchmarks/integrated.md#frames-with-competing-simulation) instead saw inline and eight workers alternate the lead. Mixed and phases tick P99 exceeded both standalone windows under every policy. Check simulation tails too. With four phases and automatic compilation, simulation P99 reached 287 µs vs 105 alone. Serial rendering also raised it to 278 µs. These separate processes measure sustained competition. With [one tick per rendered frame](benchmarks/flecs.md#simulation-overlap) and eight total workers, the shared queue beat a four/four split at 520/567 versus 415/433 completed FPS, using more aggregate CPU. The tick P99 ranking reversed. Publish matrices before extraction and overlap only disjoint next-tick writes.

[Memory after GPU completion](benchmarks/memory.md#command-buffers-and-process-memory) depends on prior demand. After 100k draws, the RTX process retained about 1 GB more RSS at 1k than a fresh ascending run. Vulkan heap estimates and 258 command buffers stayed flat. Only two handles recorded render passes. Across [eight repeated peaks](benchmarks/integrated.md#memory-at-repeated-peaks), post-idle RSS settled within 0.02 MiB from block three. The plateau does not identify which allocator retained storage. [Three staging slots](benchmarks/memory.md#staging-demand-and-capacity) retained 45 MiB for 438 kB of last writes at 1k. Keep slot fences for shared partial writes and registration retirement. [SDL cycling](benchmarks/memory.md#who-owns-reuse) preserved full replacements under a three-submission cap.

## What changes upload cost

[6G.2](benchmarks/staging.md#milestone-6g2-upload-strategies-and-staging-budgets) tested the RTX 5080 and an integrated Radeon. The examples below use RTX measurements unless otherwise specified.

| Finding | Engineering consequence |
| --- | --- |
| [Resident geometry](benchmarks/staging.md#resident-geometry-and-dynamic-updates) reduced 100k uploads from 14.6 to 8.0 MB. Identical GPU time fell from 0.588 to 0.340 ms. Unique CPU time fell only from 22.84 to 22.09 ms. | Keep reusable meshes resident when lifetime and memory allow. Account for initial setup and 6.6 MB of extra resident geometry in this test. Replay still limits unique draws. |
| [Placement](benchmarks/staging.md#placement-boundary-and-small-writes) crossed the direct threshold at 851,968 B. An extra 256 B reduced 8,192 interleaved copies to two and the GPU copy interval from 6,570.5 to 3.9 µs. | Size staging against destination budgets. Genuine destination gaps remained expensive. Verify untouched bytes by readback. |
| [64 MiB uploads](benchmarks/staging.md#isolated-upload-scaling) reached 33.15 GB/s over the device copy interval and 23.75 GB/s across completed frames. | Measure host filling, transfer and completion separately. The transfer interval includes scheduling and barriers. |
| [Sealed tables](benchmarks/staging.md#planning-the-sealed-suffix) cut planning for 100k unique draws from about 142 µs to under 1 µs. Total compilation fell about 5%. | Consume the generated suffix once. This relies on one contiguous reservation of complete records in one interval. Keep logical validation and revisit the proof if graph scheduling splits it. |

**Two policies remain experimental.** [Repacking](benchmarks/staging.md#repacking-crossover) at 8 MiB and 128 writes reduced RTX throughput about 17% but improved Radeon throughput in both runs. A global command-count threshold is unsupported. [Adaptive quotas](benchmarks/staging.md#changing-source-budgets) avoided 75 fixed-partition rejections per 101 frames with exact demand known up front. The fixed path recovered through shared placement with no dropped frames. Unknown demand remains untested.

## Where Flecs extraction pays

- [Matched preparation and placement](benchmarks/flecs.md#isolating-the-6g6-regressions) reproduced the higher grid generation cost in host and mapped memory alike. At fixed placement the old, padded and current pools recorded similarly. A separate core versus the caller's CPU reproduced the size of the persistent unique gap. Historical placement is unknown. Keep these controls separate from extraction.
- [Publish lane counts once](benchmarks/flecs.md#parallel-extraction-and-allocation) and reserve matrices per worker or for the whole extraction. At four workers per-entity asteroid allocation took 4.85–5.30 ms to pack versus 44–50 µs in bulk, despite identical physical copies. [Consecutive equal-state packets](benchmarks/flecs.md#grouping-and-layouts) helped the forest, asteroids, city, crowd and particles. Mixed replay dominated, and strict UI had no compatible runs. Per-entity handles preserved longer runs through migration than shared or relationship layouts in this initially clustered asteroid scene.
- [Column culling](benchmarks/flecs.md#visibility-and-reuse) reduced two-view city uploads from 16 to 9.6 MB. Share immutable CPU descriptions when useful. Keep visibility and ordering per view. At 100k slots [dirty CPU extraction](benchmarks/flecs.md#incremental-extraction-and-replay) improved both frame medians through 10% changed. At 25% the ranking varied. Rebuilding cost less than individual lookups at 50% and 100%. VRX still uploads every matrix. Revisit the crossover for persistent GPU storage with both saved patterns.

## Open questions and evaluation practice

- **6I.** Compare external renderers first at equivalent physical work, then at equivalent output. Current data cannot establish a cross-library ranking.
- **7 through 9 are target designs.** Preserve legal upload intervals in the graph, test graph-informed budgets, then compare persistent updates and GPU scatter against CPU range and page uploads. See the [target architecture](architecture.md#target-system-architecture) and [research references](research.md).

For each evaluation, compare against matched controls and verify output, native counts, resource lifetimes and rejection paths. Report hardware, warm-up, sample counts, median and tails. Separate serialized latency from continuous throughput. Alternate run order for small differences and inspect repeatability before changing defaults. Record tradeoffs, including aggregate CPU and retained memory. Keep raw evidence in [benchmarks](benchmarks.md) and actionable tasks in the roadmap.
