# VRX benchmark history

Milestone 4 reduced the optimized four-worker median for 100k identical draws from 4.55 to 3.06 ms in the original series. The [persistent-worker runs](#persistent-worker-comparison) show faster parallel recording and higher gathering costs. All shared CPU workloads retained Milestone 3's draw, binding and transfer counts.

## Sources and measurement boundaries

| Snapshot | Change | CPU workload and mode combinations |
|---|---|---:|
| [Milestone 1](vrx-baseline.csv) | Instrumented baseline | 22 |
| [Milestone 2](vrx-milestone-2.csv) | Resource registry, lifetime and range checks | 22 |
| [Milestone 3](vrx-milestone-3.csv) | Destination-aware uploads and mixed 16 MiB scene | 24 |
| [Instrumented before](vrx-milestone-4-before.csv) | Milestone 3 with split timings, recorded before changing the architecture | 24 |
| [Milestone 4](vrx-milestone-4.csv) | Explicit sequence, sealed encoders and phase ordering | 24 |

The [completion records](../TODO-DONE.md) document verification and hardware. All CPU snapshots used Linux x86-64, a Ryzen 7 7800X3D, GCC 15.3.0 with `-O2` and SDL 3.5.0. See the [runner instructions](../vendor/vrx/README.md#tests) and [counter definitions](../vendor/vrx/README.md#measurements).

The CPU harness uses SDL test doubles. In the standard series each row represents the median CPU trial of five after one warm-up. Stage counters come from that same trial. Timing spans frame begin through compilation, including worker creation and join for parallel cases. Milestone 2 added backend and stream begin to the setup being timed. Replay verification, cancellation, real submission and GPU execution fall outside this interval. In the original M1–M3 CSVs, sorting includes gathering and compilation excludes sorting. In the instrumented before run, gathering ends immediately after the bucket copies and `sort_ns` excludes gathering. In M4, `compile_ns` includes gathering, partitioning and local ordering. Batching is part of compilation in every run. Compare `serial_ns` across the split-timing runs to include every stage from ordering through T2 emission.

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

### Milestone 4 comparison

The instrumented before build used revision `6ac46f7` with producer, dispatch and gather timestamps. M4 used the working tree based on that revision on 2026-12-13. Both used the same compiler flags, machine, SDL doubles and verification loop. The original snapshots remain unchanged. The old reference mode used a comparison sort and the optimized path used global radix, with ranked comparison sorting in both modes for alpha and painter cases. M4 uses the same phase scheduler for both modes, with the CPU oracle providing an independent order check. The additional clock reads are visible on very short frames.

| CSV scene | Workers | M1 ns | M3 ns | Instrumented before ns | M4 ns | M4 vs M3 | M4 vs M1 |
|---|---:|---:|---:|---:|---:|---:|---:|
| empty | 1 | 160 | 200 | 311 | 321 | +60.5% | +100.6% |
| tiny | 1 | 350 | 371 | 581 | 652 | +75.7% | +86.3% |
| sorted | 1 | 3,228,142 | 4,202,115 | 4,146,652 | 3,299,225 | -21.5% | +2.2% |
| identical | 1 | 3,243,440 | 4,289,048 | 4,156,059 | 3,947,378 | -8.0% | +21.7% |
| identical | 2 | 4,533,866 | 5,078,836 | 5,219,749 | 3,553,000 | -30.0% | -21.6% |
| identical | 4 | 3,832,944 | 4,551,099 | 4,759,309 | 3,058,174 | -32.8% | -20.2% |
| unique | 1 | 7,354,486 | 8,378,261 | 8,552,398 | 8,034,007 | -4.1% | +9.2% |
| materials | 1 | 3,996,490 | 5,756,996 | 5,760,352 | 5,570,647 | -3.2% | +39.4% |
| transparent | 4 | 54,082 | 61,896 | 57,338 | 53,580 | -13.4% | -0.9% |
| painter | 4 | 52,849 | 62,697 | 54,622 | 53,039 | -15.4% | +0.4% |
| uploads | 1 | 27,691 | 67,727 | 63,469 | 61,164 | -9.7% | +120.9% |
| mixed_16MiB | 1 | — | 153,518 | 138,119 | 135,324 | -11.9% | — |

The empty and tiny scenes cost 10 and 71 ns more than the instrumented before run. A frame now copies declarations and seals its work. The original 100k material scene still costs 39.4% more than M1. In M4 its single-worker median trial spent 14.86 ns per draw recording and 40.80 ns per draw compiling. For identical input those figures were 14.00 and 25.45 ns. These rates exclude setup and dispatch. The raw rows report total time, work counts and stage durations for both modes.

All 24 rows matched the fresh before run and M3 on inputs, draws, batches, instances, bindings, requests, copies and useful and transferred bytes. The 22 shared M1 rows retained the same logical inputs and draw counts. Each indexed T1 draw still occupies 88 B. A 16 B packet header replaced a 16 B worker index. Each single-pass list grew by 28 B for explicit attachment operations. A phase span adds two 32-bit offsets, for a 36 B peak increase in these scenes. Identical 100k uses 20,125,248 B at peak and emits one 192 B list. Unique 100k uses 32,525,124 B and emits 10,000,092 B for 100,000 draws. Both transfer 8,000,000 useful bytes with one optimized copy. Empty frames have no per-draw ratio.

## Persistent worker comparison

The [runner](../vendor/vrx/README.md#tests) uses a persistent pool even at one worker. Each group has one warm-up followed by 101 optimized observations. Workers write matrices and record reverse IDs in a fixed strided distribution. Every trial replays against the independent CPU oracle outside the measured interval. The first before run preceded any recording changes. For the repeat we alternated the retained old executable with the new build.

| Raw trials | First run | Repeat |
|---|---|---|
| Instrumented global radix | [Before 1](vrx-milestone-4-before-1.csv) | [Before 2](vrx-milestone-4-before-2.csv) |
| Phase compiler | [After 1](vrx-milestone-4-after-1.csv) | [After 2](vrx-milestone-4-after-2.csv) |

The [per-run summary](vrx-milestone-4-percentiles.csv) reports independent medians, nearest-rank P95 and P99 for all nine intervals. The [summary script](../tests/vrx_percentiles.py) uses sorted observations 51, 96 and 100. Avoid adding stage medians. Startup is a single creation-to-ready duration per group outside the steady-state interval. Recording measures the longest worker loop. Synchronization measures remaining dispatch and completion time, including skew. Speedup divides that build's one-worker recording median by its N-worker median.

Both workloads use 100,000 indexed draws and a single physical pass. The identical scene has one phase and one state. The phases scene has four interleaved groups, one pipeline per group and 256 deterministic materials. The old global key used pipeline, material and logical ID. M4 declares phases in pipeline order with constant depth and uses the same IDs for ties. Both produce the identical expanded sequence and 1,024 optimized draws in the four-phase workload. Alpha and painter order have separate [correctness tests](../tests/vrx_compiler.c) and use dedicated policies in the standard series.

### Recording and total time

First run, M4, times in microseconds except speedup. The total columns cover frame begin through compile. Startup is shown once per group.

| Scene | Workers | Startup | Record | Speedup | Sync | Serial | Total median | P95 | P99 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| identical | 1 | 49.53 | 1,818.48 | 1.000× | 11.07 | 2,732.34 | 4,533.52 | 4,828.10 | 4,883.01 |
| identical | 2 | 74.61 | 971.24 | 1.872× | 12.14 | 2,509.29 | 3,509.58 | 3,656.88 | 3,939.16 |
| identical | 4 | 98.70 | 478.68 | 3.799× | 12.45 | 2,558.00 | 3,074.31 | 3,276.62 | 3,323.08 |
| identical | 8 | 155.89 | 334.62 | 5.435× | 13.93 | 2,555.55 | 2,903.62 | 3,041.14 | 3,170.43 |
| phases | 1 | 37.71 | 1,477.47 | 1.000× | 12.71 | 4,249.17 | 5,743.43 | 5,848.70 | 6,369.00 |
| phases | 2 | 63.22 | 945.91 | 1.562× | 12.00 | 4,225.72 | 5,188.60 | 5,293.38 | 5,401.34 |
| phases | 4 | 76.47 | 464.60 | 3.180× | 12.43 | 4,114.65 | 4,598.99 | 4,813.92 | 4,851.45 |
| phases | 8 | 168.61 | 332.77 | 4.440× | 13.45 | 3,755.93 | 4,097.08 | 4,185.41 | 4,265.25 |

Eight workers recorded identical draws 5.43× and 4.66× faster than one worker in the two runs, versus 1.69× and 1.88× before. The four-phase speedups were 4.44× and 5.22×. Serial compilation still took 3.76–3.81 ms for that scene at eight workers. Its total median repeated within 2%, while P99 moved from 4.27 to 5.75 ms. The two runs provide limited evidence for tail stability. One-worker identical total time rose in the first run and fell in the repeat.

### Ordering costs

First-run stage medians in microseconds. The old build has no partition stage. Local ordering includes sequence validation, interval splitting and stable phase sorting. Each compiler reference occupies 16 B. Gathering now walks interleaved packet headers and payloads instead of copying dense index arrays. Aligned independent worker counters and contiguous packet writes changed the recording path at the same time. These measurements do not isolate their individual contributions.

| Scene | Workers | Old gather | Global radix | M4 gather | Partition | Local order | Old serial | M4 serial |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| identical | 1 | 25.95 | 650.39 | 213.45 | 0.04 | 1,037.20 | 2,591.98 | 2,732.34 |
| identical | 2 | 28.14 | 658.91 | 186.05 | 0.04 | 907.94 | 2,628.41 | 2,509.29 |
| identical | 4 | 29.05 | 670.59 | 184.76 | 0.03 | 913.48 | 2,653.56 | 2,558.00 |
| identical | 8 | 29.59 | 684.01 | 185.83 | 0.03 | 913.03 | 2,681.13 | 2,555.55 |
| phases | 1 | 27.60 | 907.78 | 180.29 | 274.44 | 933.87 | 4,592.25 | 4,249.17 |
| phases | 2 | 28.53 | 882.86 | 180.23 | 236.82 | 949.40 | 4,483.84 | 4,225.72 |
| phases | 4 | 28.89 | 885.90 | 181.03 | 177.27 | 928.56 | 4,440.98 | 4,114.65 |
| phases | 8 | 28.84 | 899.48 | 181.13 | 175.37 | 927.33 | 4,107.43 | 3,755.93 |

The new local order stage alone took about 913 µs at eight workers for identical draws, up from 684 µs. For four phases it took 927 µs versus 899 µs, plus 175 µs of partitioning. The faster total time therefore does not imply a cheaper sort. [Milestone 6](../TODO.md#6-measure-cpu-optimizations-independently) tracks gathering, ordering and the remaining short-frame and cumulative regressions.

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

| Metric | M1 | M2 | M3 | [M4 samples](vrx-milestone-4-gpu.csv) |
|---|---:|---:|---:|---:|
| GPU command buffer (ns) | 10,048 | 9,984 | 10,832 | 8,208 |
| CPU frame (ms) | 15.19 | 16.55 | 14.85 | 16.03 |
| Transferred bytes per normal frame | 624 | 624 | 148 | 148 |

The M4 demo shares one physical pass across two phases. Median command-buffer time fell 24.2% from M3 and 18.3% from M1. Median CPU frame time including waits rose from both. The twelve normal frames include the first frame with no warm-up discarded. These measurements cannot establish isolated transfer throughput or the cause of the timing change. Milestone 6 will measure isolated copy throughput with larger transfers and separate CPU waits.

## Future comparisons

- Follow the [roadmap metrics](../TODO.md#performance-and-regression-tracking). Keep existing snapshots immutable. Record revision, hardware, driver, compiler flags, backend, warm-up, sample count and timing boundaries with each new snapshot.
- Match input sizes, ordering guarantees and expected output. Check correctness first. Alternate old and new builds when investigating timing changes. Record new workloads separately when no matching baseline exists.
- Retain individual post-warm-up observations for extended runs. Report median and, with sufficient samples, nearest-rank P95 and P99. Record the sample count and repeat runs to assess tail stability. The existing five-trial summaries and twelve-frame demo medians cannot establish historical tail latency.
- Report undefined ratios as unavailable when the denominator is zero. Keep absolute counts beside ratios so empty frames and copy-only workloads remain interpretable.
- Track open questions in Milestones 5–6 of the [roadmap](../TODO.md). Update this history with measured outcomes and link to completed investigations when they move to the archive.
