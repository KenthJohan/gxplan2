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

## Using saved samples

The [retention policy](../AGENTS.md#vrx-benchmark-retention) covers archived CSVs. The percentile, efficiency, ordering, parallel and upload worker scripts accept plain and gzip inputs. For other tools, use `gzip -dc` to stream a snapshot. Historical source labels refer to filenames at measurement time. Newly generated summaries omit the gzip suffix in source labels. Compression preserves the original CSV bytes.

```sh
python3 -B benchmarks/tools/vrx_percentiles.py --paired docs/vrx-6e/after/{on-1,off-1,on-2,off-2}.csv.gz
python3 -B benchmarks/tools/vrx_ordering.py docs/vrx-6d/matrix-{before,after}.csv.gz
```

## Sources and measurement boundaries

| Snapshot | Change | CPU workload and mode combinations |
|---|---|---:|
| [Milestone 1](vrx-baseline.csv) | Instrumented baseline | 22 |
| [Milestone 2](vrx-milestone-2.csv) | Resource registry, lifetime and range checks | 22 |
| [Milestone 3](vrx-milestone-3.csv) | Destination-aware uploads and mixed 16 MiB scene | 24 |
| [Instrumented before](vrx-milestone-4-before.csv) | Milestone 3 with split timings, recorded before changing the architecture | 24 |
| [Milestone 4](vrx-milestone-4.csv) | Explicit sequence, sealed encoders and phase ordering | 24 |
| [Milestone 5](vrx-milestone-5.csv) | Independent phase plans, ordered allocation and binding deduplication | 32 |
| [Milestone 6A](vrx-6a/standard.csv) | Same standard inputs plus separate [paired persistent controls](vrx-6a/percentiles.csv) | 32 |
| [Milestone 6B](vrx-6b/standard.csv) | Destination staging, bulk reservations and [real upload tests](benchmarks/allocation.md#6b-controls-for-6g) | 32 |
| [Milestone 6C](vrx-6c/standard.csv) | Pre-sort draw validation, shared geometry and dense live identities | 32 |
| [Milestone 6D](vrx-6d/standard.csv) | Gathered state keys, dense sequence placement and adjacent state runs | 32 |
| [Milestone 6E](vrx-6e/standard.csv) | Local state proofs and [optional parallel compilation](benchmarks/parallelism.md#matched-6e-results) | 32 |
| [Milestone 6F](vrx-6f/standard.csv) | Bulk table planning and [parallel emission](benchmarks/emission.md#parallel-emission) | 32 |
| [Milestone 6G.1](vrx-6g1/standard.csv) | Same inline regression suite alongside [real GPU scaling](benchmarks/scaling.md#scaling-results) | 32 |
| [Milestone 6G.2](vrx-6g2/standard.csv) | Staging budgets and sealed tables | 32 |
| [Milestone 6G.3A](vrx-6g3a/standard.csv) | Backend replay probes | 32 |
| [Milestone 6G.3B](vrx-6g3b/standard.csv) | Scheduling controls | 32 |
| [Milestone 6G.4](vrx-6g4/standard.csv) | Rendering policy controls | 32 |
| [Milestone 6G.6](vrx-6g6/base.csv) | Integrated regression suite | 32 |
| [Milestone 6H](vrx-6h/after.csv) | Same inline regression suite alongside [Flecs extraction](benchmarks/flecs.md) | 32 |
| [Milestone 6I](vrx-6i/after.csv) | Same inline regression suite alongside [external renderers](benchmarks/external.md) |
| [Milestone 6J](vrx-6j/after.csv) | Same inline regression suite alongside [renderer ownership](benchmarks/ownership.md) | 32 |
| [Milestone 6K.1](vrx-6k1/after.csv) | Same inline regression suite alongside [direct Vulkan](benchmarks/vulkan.md) | 32 |
| [Milestone 6K.2](vrx-6k2/after.csv) | Same inline regression suite through the shared backend lifecycle | 32 |
| [Milestone 6K.3](vrx-6k3/after.csv) | Same inline regression suite alongside native Vulkan execution | 32 |
| [Milestone 6K.4](vrx-6k4/after.csv) | Same inline regression suite alongside the five-path comparison | 32 |
| [Milestone 6L](vrx-6l/after.csv) | Same inline regression suite with slot-specific writer mappings | 32 |
| [Milestone 7A](vrx-7a/repeat.csv) | Same explicit regression suite with [declaration and placement checks](benchmarks/logical.md) | 32 |
| [Milestone 7B](vrx-7b/repeat.csv) | Same explicit regression suite alongside [graph checks](benchmarks/graph.md) | 32 |
| [Milestone 7C](vrx-7c/repeat.csv) | Same explicit regression suite alongside [graph execution and paired recording controls](benchmarks/compiler-integration.md) | 32 |
| [Milestone 7D](vrx-7d/repeat.csv) | Same explicit regression suite alongside [scheduled transfers and five-path comparisons](benchmarks/scheduled-copies.md) | 32 |
| [Milestone 7E](vrx-7e/repeat.csv) | Explicit frame controls alongside [compute and synchronization checks](benchmarks/compute.md) | 32 |
| [Milestone 7F.1](vrx-7f1/repeat.csv) | Explicit frame controls alongside [separate graph construction timings](benchmarks/graph.md#measurement-boundary) | 32 |
| [Milestone 7F.2](vrx-7f2/repeat.csv) | Explicit frame controls alongside [integrated graph execution](benchmarks/execution.md) | 32 |
| [Milestone 7G](vrx-7g/repeat.csv) | Unchanged explicit controls alongside the [asteroid example](benchmarks/asteroids.md) | 32 |
| [Milestone 7H.2](vrx-7h2/repeat.csv) | Same explicit suite with [typed ownership and separate allocation probes](benchmarks/frame-allocation.md) | 32 |
| [Milestone 7H.3](vrx-7h3/repeat.csv) | Same explicit suite with [byte offsets and independent validation](benchmarks/instance-addressing.md) | 32 |
| [Milestone 7H.4](vrx-7h4/repeat.csv) | Unchanged explicit suite alongside [matrix and compact asteroid frames](benchmarks/compact-asteroids.md) | 32 |

The [completion records](../TODO-DONE.md) summarize verification. All standard CPU snapshots used Linux x86-64, a Ryzen 7 7800X3D, GCC 15.3.0 with `-O2` and SDL 3.5.0. See the [runner instructions](../benchmarks/README.md#cpu-baseline) and [counter definitions](../vendor/vrx/README.md#measurements).

The CPU harness uses SDL test doubles. In the standard series each row represents the median CPU trial of five after one warm-up, except for the M5 pair tests with 101 trials. Stage counters come from that same trial. Timing spans frame begin through compilation, including worker creation and join for parallel cases. Milestone 2 added backend and stream begin to the setup being timed. Replay verification, cancellation, real submission and GPU execution fall outside this interval. In the original M1–M3 CSVs, sorting includes gathering and compilation excludes sorting. In the instrumented before run, gathering ends immediately after the bucket copies and `sort_ns` excludes gathering. In M4, `compile_ns` includes gathering, partitioning and local ordering. Batching is part of compilation in every run. Compare `serial_ns` across the split-timing runs to include every stage from ordering through T2 emission.

## Future comparisons

- Follow the [roadmap metrics](../TODO.md#performance-and-regression-tracking). Keep existing snapshots immutable. Record revision, hardware, driver, compiler flags, backend, warm-up, sample count and timing boundaries with each new snapshot.
- Match input sizes, ordering guarantees and expected output. Check correctness first. Alternate old and new builds when investigating timing changes. Record new workloads separately when no matching baseline exists.
- Retain individual post-warm-up observations for extended runs. Report median and, with sufficient samples, nearest-rank P95 and P99. Record the sample count and repeat runs to assess tail stability. The existing five-trial summaries and twelve-frame demo medians cannot establish historical tail latency.
- Report undefined ratios as unavailable when the denominator is zero. Keep absolute counts beside ratios so empty frames and copy-only workloads remain interpretable.
- Track open questions in Milestone 6 of the [roadmap](../TODO.md). Update this history with measured outcomes and link to completed investigations when they move to the archive.
