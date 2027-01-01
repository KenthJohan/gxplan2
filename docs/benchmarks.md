# VRX benchmark history

Use the [engineering findings](engineering-findings.md) for decisions and limits. Each report links measurements to its original controls. Follow the [benchmark instructions](../benchmarks/README.md). Run commands from the repository root in fresh output directories.

| Milestone | Report | Comparisons |
|---|---|---|
| 1–5 | [Original controls](benchmarks/early.md) and [baselines](benchmarks/baselines.md) | Recording, resource checks, upload bytes, stage costs and demo timings |
| 6A | [Measurement controls](benchmarks/controls.md) | Paired clocks, persistent workers, GPU readback |
| 6B | [Upload allocation](benchmarks/allocation.md) | Fragmentation, reservations and coalescing |
| 6C | [Validation](benchmarks/validation.md) | Traversal locality, typed recording and pinning |
| 6D | [Ordering](benchmarks/ordering.md) | Sequence density, state bins and depth |
| 6E | [Parallelism](benchmarks/parallelism.md) | Phase jobs, local proofs and dispatch thresholds |
| 6F | [Emission](benchmarks/emission.md) | Bulk tables, split writes and parallel thresholds |
| 6G.1 | [GPU scaling](benchmarks/scaling.md) | Scene matrix, latency and throughput |
| 6G.2 | [Staging](benchmarks/staging.md) | Residency, placement, repacking and budgets |
| 6G.3A | [Replay](benchmarks/replay.md) | Direct SDL, unique draws, backend validation and waits |
| 6G.3B | [Contention](benchmarks/contention.md) | Executor costs and concurrent Flecs simulation |
| 6G.4 | [Rendering policies](benchmarks/policies.md) | Binding offsets, depth bands and mixed geometry |
| 6G.5 | [Resource lifetime and memory](benchmarks/memory.md) | Staging gaps, post-idle capacity, cycling and delayed execution |
| 6G.6 | [Integrated regression evaluation](benchmarks/integrated.md) | Matched CPU, GPU, contention, binding and residency repeats |
| 6H | [Flecs integration](benchmarks/flecs.md) | Extraction, grouping, layout, visibility, simulation overlap and clustered or scattered updates |
| 6I | [External renderers](benchmarks/external.md) | Matched and resident VRX, direct SDL and bgfx, automatic batching and producer grouping |
| 6J | [Renderer ownership](benchmarks/ownership.md) | Explicit and managed frames, residency, setup and lifetime costs |
| 6K.1 | [Direct Vulkan](benchmarks/vulkan.md) | Staging memory, geometry offsets, descriptor caching, instance base and asteroid order |
| 6K.2 | [Shared renderer contracts](benchmarks/contracts.md) | T2 alternatives, shader-visible IDs, SDL replay and CPU controls |
| 6K.3 | [Native Vulkan execution](benchmarks/native-execution.md) | Cross-backend images, validation, presentation, failure recovery and CPU controls |
| 6K.4 | [Integrated backend comparison](benchmarks/backends.md) | Five paths, placement, first index, T2, threading, simulation and scaling |
| 6L | [GPU execution and placement](benchmarks/placement.md) | Five paths on discrete and integrated GPUs, upload and render intervals, validation and mapped destinations |
| 7A | [Logical work and resources](benchmarks/logical.md) | Versioned declarations, placement coverage and explicit frame controls |
| 7B | [Dependencies and liveness](benchmarks/graph.md) | Shuffled schedules, range coverage, storage reuse and explicit frame controls |
| 7C | [Compiler integration](benchmarks/compiler-integration.md) | Joined views, scheduled render groups, attachment images, pin lifetimes and recording costs |
| 7D | [Scheduled copies](benchmarks/scheduled-copies.md) | Inherited ranges, intermediate pixels, final bytes, copy-only fences, CPU and five-path controls |
| 7E | [Compute and synchronization](benchmarks/compute.md) | Dispatch ordering, intermediate buffer values, graphics consumers, skipped presentation and explicit controls |
| 7F.1 | [Graph construction and storage](benchmarks/graph.md#graph-construction-and-storage) | Repeated and unique pairs, temporary allocation, adjacency, field layout and exact access capacity |
| 7F.2 | [Integrated execution](benchmarks/execution.md) | Live dispatch consumers, graph publication and order, culling, view sharing and graph-free comparisons |
| 7G | [Flecs render graph example](benchmarks/asteroids.md) | Paused images, velocity alignment, root selection, entry transfers and frame slot reuse |
| 7H.1 | [Command validation history](benchmarks/command-validation.md) | Five revisions, decoded operands, validation and replay, code placement and frozen matrix controls |
| 7H.2 | [Frame allocation and layout ownership](benchmarks/frame-allocation.md) | Matched matrix controls, [reservation count and frame cost](benchmarks/frame-allocation.md#reservation-count-and-frame-cost), small writes, persistent workers and frozen graph checks |
| 7H.3 | [Instance addressing and independent validation](benchmarks/instance-addressing.md) | Matrix and byte addressing, ordered and permuted ownership lookups, mixed payloads and [group boundaries across overwrites](benchmarks/instance-addressing.md#group-verification) |
| 7H.4 | [Compact asteroid data and integrated verification](benchmarks/compact-asteroids.md) | Paused resize comparisons, [Radeon and RTX projection checks](benchmarks/compact-asteroids.md#cross-device-projection), native transfers, paired frame costs and the [7H control for 8.1](benchmarks/compact-asteroids.md#graph-control-for-81) |
| 7I | [Readable recording and the Flecs example](benchmarks/recording.md) | Compiler counts, paired frame costs, selected ranges, retained memory and the [8.1 baseline](benchmarks/recording.md#execution-control-for-81) |
| 8.1.1 | [Reusable plan compilation](benchmarks/plans.md) | Root choices, revision ownership, independent lifetime checks and frame-local regression controls |
| 8.1.2 | [Dynamic draw lists](benchmarks/dynamic-lists.md) | Binding and range checks, frozen geometry cost, Flecs window checks and byte comparisons with fresh recording |
| 8.1.3 | [Plan reuse and frame cost](benchmarks/reuse.md) | Build counts, command equivalence, setup recovery, concurrent scratch, retained capacity and [shared-input costs](benchmarks/reuse.md#shared-inputs-and-independent-validation) |
| 8.2.1 | [Array transform validation](benchmarks/transforms.md) | Matrix exchanges, inherited state, retry, retained bytes and [submission cost](benchmarks/transforms.md#submission-cost) for one and 100k draws |
| 8.2.2 | [Merge compatible render passes](benchmarks/passes.md) | Group boundaries, native pass counts, [four-view warm-ups](benchmarks/passes.md#four-view-warm-ups) and [frame cost](benchmarks/passes.md#frame-cost) at fixed order |
| 8.3 | [Transient resource ownership and pooling](benchmarks/transients.md) | [Lifetime and output checks](benchmarks/transients.md#lifetime-and-output-checks), buffer and image reuse, [live bytes and retained capacity](benchmarks/transients.md#capacity) with three frames in flight |
| 8.4 | [Upload placement and staging budgets](benchmarks/upload-budgets.md) | [Recorded and live matrices](benchmarks/upload-budgets.md#native-placement), [scheduled quotas](benchmarks/upload-budgets.md#scheduled-quotas), [small writes](benchmarks/upload-budgets.md#small-writes) and slot reuse |
| 8.5 | [Integrated verification](benchmarks/integration-8.md) | [Combined plan](benchmarks/integration-8.md#combined-plan), [matched history](benchmarks/integration-8.md#matched-history) and [external comparisons](benchmarks/integration-8.md#external-comparisons) |
| 8B | [Persistent descriptions and incremental updates](benchmarks/elements.md) | [Binding](benchmarks/elements.md#binding), observable draws, allocator controls, sampled materials and [Flecs updates](benchmarks/elements.md#flecs-updates) |
| 8C | [Temporal scheduling and frame budgets](benchmarks/temporal.md) | [Retained views](benchmarks/temporal.md#retained-views), shared minimap, deadlines, overload and [disabled controls](benchmarks/temporal.md#disabled-controls) |
| 8D.1 | [Checked array growth and reservation](benchmarks/arrays.md) | Allocation failure, sealed retry, occupied and retained bytes after a peak, paired recording paths |
| 8D.2 | [Graph join layouts](benchmarks/joins.md) | Aligned offsets, relocation on sealed retry, scratch bounds, join growth and plan binding allocations |
| 8D.3 | [Joined operation payloads](benchmarks/payloads.md) | Separate columns versus one union per declaration, device traversal, retained capacity and completed frame time |
| 8D.4 | [Atomic reference counting](benchmarks/refcount.md) | Saturation, rollback, concurrent destruction, memory with two earlier readers and paired recording times |
| 9 | [GPU-driven rendering](benchmarks/driven.md) | Resident tables, incremental transfers and [CPU-generated indirect draws](benchmarks/driven.md#cpu-generated-indirect-draws) |
| 9.4 | [Compute visibility](benchmarks/visibility.md) | Two-view frustum culling, bounded indexed arguments, slot reuse and direct controls |
| 9.5 | [Multi-draw and occlusion](benchmarks/runs.md) | Fixed, compacted and GPU-counted runs, two-view coverage, limits and direct controls |
| 9.6 | [Integrated GPU-driven selection](benchmarks/integrated-9.md) · [Independent review](benchmarks/integrated-9-review.md) | Tables, CPU and GPU visibility, two scans, occupancy, disabled costs and permanent comparisons |
| Follow-up | [Recording across windows](benchmarks/windows.md) | Per-window order and presentation, lifetime, single-target controls and five-path comparisons |
| 12.3 | [Stable order baseline](benchmarks/work-scheduling.md#stable-order-baseline) | Exhaustive orders, lifetimes, graph ancestry, rejections and plan faults |
| 12.4 | [Rendering specialization](benchmarks/specialization.md) | Shared graph traversal, storage proof, range and packet costs, matched renderer and external controls |
| 9B.2 | [Early draw grouping](benchmarks/grouping.md) | Preserving selections and logical IDs, producer and frame costs, ordering at fixed draws, disabled regressions |
| 9B.3 | [Graph contraction and incremental updates](benchmarks/contraction.md) | Exhaustive block orders, sparse and Boolean quotients, pass adjacency and ordered per-view selections after edits |
| 9B | [Grouping and scheduling review](benchmarks/grouping-review.md) | [Work equivalence](work-equivalence.md), moving boundaries, recomputed frame costs, disabled and same-binary repeats, feasibility and adoption criteria |
| 9A.1 | [Establish the bottleneck](benchmarks/bottleneck.md) | Continuous 1440p and 4K completions, shared visibility, matched shader costs and a CPU-limited control |
| 9A.2 | [Fix the rendering strategy](benchmarks/strategy.md) | Matched table updates, CPU plans, GPU scans and run consumers with selection disabled |
| 9A.3 | [Check whether shared costs change admission](benchmarks/admission.md) | Required effects, marginal visibility costs, fixed-budget replay and the [private display control](benchmarks/admission.md#private-display-control) |
| 10.1 | [Check device support](benchmarks/generated.md) | Vulkan feature enablement, indexed layouts, execution sets and limits on RTX, RADV and software llvmpipe |
| 10.2 | [Isolate state changes](benchmarks/generated-state.md) | Untimed direct Vulkan execution, matched fixed and counted groups, independent images and valid selection swaps |
| 10.3 | [Verify execution](benchmarks/generated-execution.md) | Independent sequence and draw counts, order-sensitive images, preprocessing dependencies and fenced scratch reuse |
| 10.4 | [Measure end-to-end costs](benchmarks/generated-costs.md) | Grouped indirect versus explicit generated execution at equal work, 44 losses and four open RTX cases |
| 13 | [Compiler command counts](work-equivalence.md#compiler-command-counts) and [Vulkan recording](work-equivalence.md#vulkan-command-recording) | Independent decoding, native dependencies, command bounds and accounting |
| 14.1 | [Isolated compact recording](benchmarks/compact-recording.md) | Consecutive runs and stable material distribution at fixed commands, worker merge, splitting, memory and interleaved ordinary controls |
| 14.2 | [Whole-frame recording choice](benchmarks/frame-recording.md) | Format choice and retries, per-group and per-plan dispatch against the pinned renderer, matched SDL and Vulkan stages and tails |
| 14.3 | [Isolate code placement](benchmarks/frame-recording.md#isolate-code-placement) | Fresh Vulkan asteroid bins at matched function offsets, fixed compilers and identical release controls |
| 15.1 | [Draw validation](benchmarks/draw-validation.md) | Historical controls, sealed and submitting walks, draw and owner costs, mixed producers and rejection of the private validator |
| 16 | [One exchange](benchmarks/work-scheduling.md#scheduling-comparison), [storage](benchmarks/work-scheduling.md#storage-comparison) and [grouping](benchmarks/work-scheduling.md#grouping-comparison) | Matched minima, counterexamples, binding budgets and four layouts with [original revisions](benchmarks/work-scheduling.md#reproduction) |
| 16.4 | [Work on typed packets](work-equivalence.md#work-on-typed-packets) | Two retired prefix mappings, exact spans, command streams, code size and reproduction |
| 18 | [Work scheduling on unordered draws](work-equivalence.md#work-scheduling-on-unordered-draws) | Portable exchange witnesses, native permissions, draws, binds and scoring cost |
| 19 | [Class grouping](benchmarks/work-selection.md#scalable-work-scheduling) and [scaling comparison](benchmarks/work-selection.md#scaling-comparison) | Independent regions, class bound, exhaustive patterns and work through 10,000 events |
| 20 | [Architectural consolidation](benchmarks/consolidation.md) | Algorithm ownership, isolated Work policies, matched executable size, plans, commands and scratch |
| 21 | [Work selection without hints](benchmarks/work-selection.md#selection-comparison) and [selection on native packets](work-equivalence.md#selection-on-native-packets) | Independent replay, draw and bind counts, scheduling work, linked sizes and scratch |
| 22 | [Work comparison tests](benchmarks/work-comparisons.md) | Case ownership, fault isolation, four layouts, matched plans, work counts, source and linked sizes and heap use |
| 22 | [Production batch scheduling in Work](benchmarks/work-batches.md) | Shared fixed-order decisions, independent traces, matched commands, linked sizes, scratch and portable and renderer CPU costs |
| 22 | [Native packet classes and batch traversal](benchmarks/native-batches.md) | Matched commands by variant, field controls, linked sizes, allocations and CPU batch planning |
| 22 | [Scheduling state and candidate ownership](benchmarks/scheduling-state.md) | Trial isolation, mixed winners, fixed cuts, matched plans, commands, linked sizes and scratch |
| 23.1 | [Graph state in Work](benchmarks/graph-state.md) | Typed adjacency and rollback, matched projections, diagnostics, command streams, CPU and scratch costs |
| 23.2 | [Portable graph driver](benchmarks/graph-driver.md) | Storage trials, nested rollback, fault injection, public results, code size and planner costs |
| 23.3 | [Renderer graph compilation in Work](benchmarks/renderer-graph.md) | Inspection, compact execution and plan choices, late failures, matched command reports, CPU and scratch costs |
| 23 | [Work graph compilation consolidation](benchmarks/graph-closure.md) | Final caller audit, cumulative code and heap costs, planner and projection timings, paired completed frames and latency |
| 24 | [VRX source layout and public API](benchmarks/public-api.md) | Caller ownership, matched Work and renderer controls, source and linked sizes and standard smoke comparison |

## Using saved samples

Find [snapshots](data/) by milestone. [Historical experiments](../benchmarks/README.md#historical-experiments) list the matching source revision and [archived sweeps](benchmarks/contention.md#archived-sweeps) can be restored from Git. Follow the [retention policy](../AGENTS.md#vrx-benchmark-retention). Percentile and upload worker tools read gzip and plain CSV. Use `gzip -dc` for other readers. Source labels preserve filenames at measurement time.

```sh
python3 -B benchmarks/tools/vrx_percentiles.py --paired docs/data/vrx-6e/after/{on-1,off-1,on-2,off-2}.csv.gz
```

## Sources and measurement boundaries

The [completion records](../TODO-DONE.md) summarize verification. All standard CPU snapshots used Linux x86-64, a Ryzen 7 7800X3D, GCC 15.3.0 with `-O2` and SDL 3.5.0. See the [runner instructions](../benchmarks/README.md#cpu-baseline) and [counter definitions](../vendor/vrx/README.md#measurements).

The CPU harness uses SDL test doubles. In the standard series each row represents the median CPU trial of five after one warm-up, except for the M5 pair tests with 101 trials. Stage counters come from that same trial. Timing spans frame begin through compilation, including worker creation and join for parallel cases. Milestone 2 added backend and stream begin to the setup being timed. Replay verification, cancellation, real submission and GPU execution fall outside this interval. In the original M1–M3 CSVs, sorting includes gathering and compilation excludes sorting. In the instrumented before run, gathering ends immediately after the bucket copies and `sort_ns` excludes gathering. In M4, `compile_ns` includes gathering, partitioning and local ordering. Batching is part of compilation in every run. Compare `serial_ns` across the split-timing runs to include every stage from ordering through T2 emission.

## Future comparisons

- Follow the [roadmap metrics](../TODO.md#performance-and-regression-tracking). Keep existing snapshots immutable. Record revision, hardware, driver, compiler flags, backend, warm-up, sample count and timing boundaries with each new snapshot.
- Match input sizes, ordering guarantees and expected output. Check correctness first. Alternate old and new builds when investigating timing changes. Record new workloads separately when no matching baseline exists.
- Retain individual post-warm-up observations for extended runs. Report median and, with sufficient samples, nearest-rank P95 and P99. Record the sample count and repeat runs to assess tail stability. The existing five-trial summaries and twelve-frame demo medians cannot establish historical tail latency.
- Report undefined ratios as unavailable when the denominator is zero. Keep absolute counts beside ratios so empty frames and copy-only workloads remain interpretable.
