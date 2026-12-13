# VRX benchmark history

Milestone 3 cut encoded transfer bytes by two thirds for every shared nonempty CPU workload. The largest relative CPU regression was 8,192 small writes. The GPU demo is too small to establish a transfer throughput gain.

## Sources and measurement boundaries

| Snapshot | Change | CPU workload and mode combinations |
|---|---|---:|
| [Milestone 1](vrx-baseline.csv) | Instrumented baseline | 22 |
| [Milestone 2](vrx-milestone-2.csv) | Resource registry, lifetime and range checks | 22 |
| [Milestone 3](vrx-milestone-3.csv) | Destination-aware uploads and mixed 16 MiB scene | 24 |

The [completion records](../TODO-DONE.md) document verification and hardware. All three CPU snapshots used Linux x86-64, a Ryzen 7 7800X3D, GCC 15.3.0 with `-O2` and SDL 3.5.0. See the [runner instructions](../vendor/vrx/README.md#tests) and [counter definitions](../vendor/vrx/README.md#measurements).

The CPU harness uses SDL test doubles. Each row represents the median CPU trial of five after one warm-up. Stage counters come from that same trial. Timing spans frame begin through compilation, including worker creation and join for parallel cases. Milestone 2 added backend and stream begin to the setup being timed. Replay verification, cancellation, real submission and GPU execution fall outside this interval. Sorting includes gathering. Compilation includes batching, so adding batch time again would double count it.

## Optimized CPU history

Times are nanoseconds. Positive deltas mean more elapsed time. The table uses archived medians throughout. A dash indicates a missing scene. Compare identical scene, worker count and mode across snapshots. Small differences can reflect run variability.

| CSV scene | Workers | M1 ns | M2 ns | M3 ns | M3 vs M2 | M3 vs M1 |
|---|---:|---:|---:|---:|---:|---:|
| empty | 1 | 160 | 160 | 200 | +25.0% | +25.0% |
| tiny | 1 | 350 | 320 | 371 | +15.9% | +6.0% |
| sorted | 1 | 3,228,142 | 4,269,421 | 4,202,115 | -1.6% | +30.2% |
| identical | 1 | 3,243,440 | 4,244,765 | 4,289,048 | +1.0% | +32.2% |
| identical | 2 | 4,533,866 | 5,358,379 | 5,078,836 | -5.2% | +12.0% |
| identical | 4 | 3,832,944 | 4,804,012 | 4,551,099 | -5.3% | +18.7% |
| unique | 1 | 7,354,486 | 8,294,185 | 8,378,261 | +1.0% | +13.9% |
| materials | 1 | 3,996,490 | 5,906,495 | 5,756,996 | -2.5% | +44.1% |
| transparent | 4 | 54,082 | 54,061 | 61,896 | +14.5% | +14.4% |
| painter | 4 | 52,849 | 54,832 | 62,697 | +14.3% | +18.6% |
| uploads | 1 | 27,691 | 27,141 | 67,727 | +149.5% | +144.6% |
| mixed_16MiB | 1 | — | — | 153,518 | — | — |

For 100k identical draws, four workers took longer than one in all three snapshots. The timing includes thread startup and serial work. Milestone 4 will isolate persistent-worker recording. The 100k material scene also warrants profiling because most of its cumulative increase appeared with Milestone 2.

## Upload and memory costs

| Optimized scene | M2 transferred B | M3 transferred B | M3 requests → copies | M2 peak B | M3 peak B |
|---|---:|---:|---:|---:|---:|
| Identical 100k, one worker | 24,000,000 | 8,000,000 | 2 → 1 | 20,125,188 | 20,125,212 |
| Unique 100k | 24,000,000 | 8,000,000 | 100,001 → 1 | 29,725,092 | 32,525,088 |
| 8,192 five-byte writes | 196,608 | 65,536 | 8,192 → 1 | 66,633 | 197,680 |

The small writes contain 40,960 useful bytes. Four-byte copy granularity brings each five-byte write to eight bytes, giving 62.5% transfer efficiency. Coalescing reduced these requests to one copy, but CPU time and working memory increased. Peak working bytes include occupied staging, metadata, recording and command data. They exclude unused capacity and driver memory. Measure metadata separately before attributing the entire increase to it.

The mixed scene used 8 MiB of vertices, 2 MiB of indices and 6 MiB of storage. Three destination copies transferred 16 MiB. The [isolated pre-change comparison](../TODO-DONE.md#3-replace-replicated-uploads-with-destination-aware-copies) recorded 48 MiB on revision `4a3797c`. This workload first appears in the Milestone 3 CSV.

## GPU demo

The SDL Vulkan demo ran at 800 × 600 on a GeForce RTX 5080 with driver 620.73.04. Each milestone reports medians across twelve frames. CPU frame time includes waits. GPU timestamps span the command buffer, including rendering.

| Metric | M1 | M2 | M3 |
|---|---:|---:|---:|
| GPU command buffer (ns) | 10,048 | 9,984 | 10,832 |
| CPU frame (ms) | 15.19 | 16.55 | 14.85 |
| Transferred bytes per normal frame | 624 | 624 | 148 |

The demo transferred 76.3% fewer bytes in Milestone 3 while median GPU time increased. Milestone 6 will measure isolated copy throughput with larger transfers and separate CPU waits.

## Future comparisons

- Follow the [roadmap metrics](../TODO.md#performance-and-regression-tracking). Keep existing snapshots immutable. Record revision, hardware, driver, compiler flags, backend, warm-up, sample count and timing boundaries with each new snapshot.
- Match input sizes, ordering guarantees and expected output. Check correctness first. Alternate old and new builds when investigating timing changes. Record new workloads separately when no matching baseline exists.
- Retain individual post-warm-up observations for extended runs. Report median and, with sufficient samples, nearest-rank P95 and P99. Record the sample count and repeat runs to assess tail stability. The existing five-trial summaries and twelve-frame demo medians cannot establish historical tail latency.
- Report undefined ratios as unavailable when the denominator is zero. Keep absolute counts beside ratios so empty frames and copy-only workloads remain interpretable.
- Track open questions in Milestones 4–6 of the [roadmap](../TODO.md). Update this history with measured outcomes and link to completed investigations when they move to the archive.
