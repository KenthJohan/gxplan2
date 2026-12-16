# VRX benchmark history

[Milestone 6G.1](#milestone-6g1-gpu-scaling-and-measurement-boundaries) separates real GPU execution, completion latency and throughput across five draw workloads. [Milestone 6F](#milestone-6f-allocation-planning-and-t2-emission) measures table planning, gathering and deterministic emission. [Milestone 6E](#milestone-6e-parallel-phase-compilation) compares parallel stages and compatibility checks. [Milestone 6D](#milestone-6d-gathering-sorting-and-opaque-binning) measures ordering, batching and overdraw. [Milestone 6C](#milestone-6c-validation-and-recording-efficiency) measures validation locality and recording costs. [Milestone 6B](#milestone-6b-upload-allocation-and-fragmentation) measures upload allocation and fragmentation. [Milestone 6A](#milestone-6a-controls) establishes paired CPU and offscreen GPU controls. [Stage rankings](#timer-cost-and-stage-ranking) show where compiler time goes and how much short-frame timings change when the clocks are removed. See the [GPU controls](#gpu-controls-for-6g) for draw and upload comparisons.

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
| [Milestone 6B](vrx-6b/standard.csv) | Destination staging, bulk reservations and [real upload tests](#6b-controls-for-6g) | 32 |
| [Milestone 6C](vrx-6c/standard.csv) | Pre-sort draw validation, shared geometry and dense live identities | 32 |
| [Milestone 6D](vrx-6d/standard.csv) | Gathered state keys, dense sequence placement and adjacent state runs | 32 |
| [Milestone 6E](vrx-6e/standard.csv) | Local state proofs and [optional parallel compilation](#matched-6e-results) | 32 |
| [Milestone 6F](vrx-6f/standard.csv) | Bulk table planning and [parallel emission](#parallel-emission) | 32 |
| [Milestone 6G.1](vrx-6g1/standard.csv) | Same inline regression suite alongside [real GPU scaling](#scaling-results) | 32 |

The [completion records](../TODO-DONE.md) document verification and hardware. All CPU snapshots used Linux x86-64, a Ryzen 7 7800X3D, GCC 15.3.0 with `-O2` and SDL 3.5.0. See the [runner instructions](../vendor/vrx/README.md#tests) and [counter definitions](../vendor/vrx/README.md#measurements).

The CPU harness uses SDL test doubles. In the standard series each row represents the median CPU trial of five after one warm-up, except for the M5 pair tests with 101 trials. Stage counters come from that same trial. Timing spans frame begin through compilation, including worker creation and join for parallel cases. Milestone 2 added backend and stream begin to the setup being timed. Replay verification, cancellation, real submission and GPU execution fall outside this interval. In the original M1–M3 CSVs, sorting includes gathering and compilation excludes sorting. In the instrumented before run, gathering ends immediately after the bucket copies and `sort_ns` excludes gathering. In M4, `compile_ns` includes gathering, partitioning and local ordering. Batching is part of compilation in every run. Compare `serial_ns` across the split-timing runs to include every stage from ordering through T2 emission.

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

## Milestone 5 comparison

The code baseline was `ce4fd9a` on 2026-12-13. The working tree based on `fadd9ad` used the same machine, SDL doubles and flags. The [standard snapshot](vrx-milestone-5.csv) adds fragmented and interleaved writes and two small draw cases. The original 24 rows match [M4](vrx-milestone-4.csv) for logical work, emitted draws, batches, pipeline and material changes, requests, physical copies and bytes. All 22 shared [M1](vrx-baseline.csv) rows retain the same inputs, draw counts, instances and useful payload. The GPU runner's CPU repeat reproduced command counts and footprints for all 32 rows.

Optimized begin-through-compile times in ns, median CPU trial of five after one warm-up. These parallel rows include thread creation and join.

| Scene | Workers | M1 | M4 | M5 | M5 vs M4 | M5 vs M1 |
|---|---:|---:|---:|---:|---:|---:|
| empty | 1 | 160 | 321 | 632 | +96.9% | +295.0% |
| tiny | 1 | 350 | 652 | 872 | +33.7% | +149.1% |
| sorted | 1 | 3,228,142 | 3,299,225 | 3,644,221 | +10.5% | +12.9% |
| identical | 1 | 3,243,440 | 3,947,378 | 4,338,200 | +9.9% | +33.8% |
| identical | 2 | 4,533,866 | 3,553,000 | 3,776,840 | +6.3% | -16.7% |
| identical | 4 | 3,832,944 | 3,058,174 | 3,636,065 | +18.9% | -5.1% |
| unique | 1 | 7,354,486 | 8,034,007 | 7,606,117 | -5.3% | +3.4% |
| materials | 1 | 3,996,490 | 5,570,647 | 5,942,062 | +6.7% | +48.7% |
| transparent | 4 | 54,082 | 53,580 | 53,430 | -0.3% | -1.2% |
| painter | 4 | 52,849 | 53,039 | 52,578 | -0.9% | -0.5% |
| uploads | 1 | 27,691 | 61,164 | 67,697 | +10.7% | +144.5% |
| mixed_16MiB | 1 | — | 135,324 | 139,621 | +3.2% | — |

One-worker identical recording rose from 14.00 to 17.97 ns per draw and compilation changed from 25.45 to 25.39 ns per draw. Random materials took 17.39 and 42.01 ns respectively, up from 14.86 and 40.80. The unique-mesh case improved by 5.3% over M4. Empty and one-draw frames cost 311 and 220 ns more. The new stage clocks and phase setup are included even on short frames. These runs cannot isolate their individual costs. [Milestone 6](../TODO.md#6-measure-cpu-optimizations-independently) tracks the short-frame, recording, ordering, small-write and cumulative regressions.

### Compiler timing and trust boundaries

Before any restructuring we saved an [unchanged control](vrx-milestone-5-control.csv), [instrumented persistent trials](vrx-milestone-5-before-1.csv) and [instrumented standard trials](vrx-milestone-5-before.csv). The old implementation interleaved operations. Its lookup timer surrounded each registry lookup in slice validation. Its reservation timer surrounded each generated table reservation. Its copy timer surrounded each physical copy decision. We subtracted these nested times from validation, instance gathering and emission respectively. The old timing build was retained for a [repeat](vrx-milestone-5-before-2.csv) between [M5 run 1](vrx-milestone-5-after-1.csv) and [M5 run 2](vrx-milestone-5-after-2.csv).

Per-lookup timing adds 600,000 clock reads for 100k indexed draws. At eight workers the old identical serial median changed from 2.484 ms to 16.256 ms and four phases from 3.736 ms to 17.182 ms. Those instrumented lookup and validation figures include substantial clock overhead. Use the unchanged control for elapsed-time comparisons. The M5 compiler times whole stages.

Each split-timing observation satisfies the following identities. The [harness](../tests/vrx_baseline.c) checks the bounds before recording each sample and the [summary](../tests/vrx_percentiles.py) rechecks the CSV totals. The control has only M4 counters. Its missing fields are marked NA.

```text
stages = gather + partition + sort + resolve + validate + batch + allocate + instance + copy + emit
stages <= compile <= serial
other = (compile - stages) + (serial - compile)
stages + other = serial
record + sync + serial <= cpu
```

The remainder includes sealing, useful-range indexing, list setup, final accounting and outer call timing. Compile and serial are inclusive. Stage medians below are independent. Each cell reports microseconds at eight workers in the first run, with 101 observations per group after one warm-up.

| Scene and build | Gather | Partition | Order | Resolve | Validate | Batch | Allocate | Instances | Copies | Emit | Other | Serial |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| identical, M4 with probes | 190.146 | 0.040 | 913.650 | 7,005.715 | 7,763.379 | 272.029 | 0.060 | 106.069 | 0.040 | 0.221 | 0.481 | 16,255.917 |
| identical, M5 | 185.116 | 0.080 | 902.459 | 0.060 | 866.783 | 291.185 | 0.060 | 182.732 | 0.070 | 0.150 | 0.310 | 2,445.778 |
| phases, M4 with probes | 192.851 | 174.787 | 907.619 | 7,011.220 | 8,060.579 | 465.972 | 28.244 | 269.204 | 1.343 | 43.011 | 0.431 | 17,182.070 |
| phases, M5 | 186.018 | 164.778 | 895.576 | 0.061 | 1,434.254 | 585.757 | 7.214 | 408.244 | 1.363 | 17.253 | 0.290 | 3,731.054 |

| Boundary | Checks and repeated work |
|---|---|
| Recording | Verify full handle identity and liveness and pin static allocations. Authenticate the sole legal frame storage handle before compacting it. |
| Compilation | M4 looked up vertex, index and storage allocations per indexed packet. M5 resolves the frame slots and pinned descriptors once. Each draw still checks full geometry identities, usage, range and alignment, useful upload coverage and typed matrix ownership. |
| Phase plans and assembly | Store immutable packet ranges and assigned requests. Gathering and emission consume those assignments directly. They no longer reconstruct batch boundaries from two cursors. |
| SDL submission | Independently snapshot pins, validate generation, revision, ordered transfer coverage, attachment operations, material slot inheritance, bindings, limits and every referenced matrix while mapped. Replay translates validated handles to native objects. |

### Persistent compiler workloads

Same [100k workload definitions](#persistent-worker-comparison), with 1, 2, 4 and 8 persistent recording workers and serial compilation throughout. The [percentiles](vrx-milestone-5-percentiles.csv) cover 4,040 trials across five runs. Startup is separate. Times below are milliseconds for the first M5 run. Speedup measures recording alone.

| Scene | Workers | Speedup | Control serial | M5 serial | Total median | P95 | P99 |
|---|---:|---:|---:|---:|---:|---:|---:|
| identical | 1 | 1.000× | 2.724209 | 2.678 | 4.812 | 5.213 | 5.584 |
| identical | 2 | 1.829× | 2.459814 | 2.473 | 3.651 | 3.821 | 4.246 |
| identical | 4 | 3.563× | 2.514597 | 2.472 | 3.089 | 3.182 | 3.353 |
| identical | 8 | 6.973× | 2.484279 | 2.446 | 2.827 | 2.977 | 3.032 |
| phases | 1 | 1.000× | 4.304176 | 4.437 | 6.344 | 7.097 | 7.911 |
| phases | 2 | 1.596× | 4.237712 | 4.445 | 5.663 | 6.183 | 6.291 |
| phases | 4 | 3.219× | 4.391279 | 4.202 | 4.811 | 5.024 | 5.102 |
| phases | 8 | 4.668× | 3.735742 | 3.731 | 4.131 | 4.268 | 4.274 |

At eight workers the repeat measured 2.455 ms serial and 2.837 ms total for identical inputs, and 3.718 ms serial and 4.064 ms total for four phases. P99 totals were 3.000 and 4.512 ms. Recording speedups ranged from 4.69× to 6.97× for identical inputs and 4.67× to 7.22× for four phases. Four-phase one-worker totals rose from 5.833 ms in the control to 6.344 and 6.777 ms. Serial compilation remains the main cost at eight workers.

### Draw choice and representation

The [pre-change pair test](vrx-milestone-5-pairs-before.csv) used the M4 harness with two identical inputs, toggling only permission to combine. Both optimized paths transferred 160 bytes in one copy. Median CPU time over 101 trials after one warm-up went from 821 to 661 ns. On M5 the corresponding medians were 852 and 842 ns. The small M5 difference is close to clock resolution. Combining saves one draw, one request and 20 command bytes after binding deduplication. Use two compatible inputs as the threshold. This measures CPU cost and command size. It does not establish a GPU crossover.

Indexed T1 shrank from 88 to 80 B. Array T1 remains 136 B. Full 64-bit vertex and index handles and both byte ranges remain in T1 and T2. Frame storage identity is implicit in the sealed indexed packet. [Lifetime tests](../tests/vrx_resources.c) reject old slices even at identical offsets and verify retirement after slot reuse. [Range tests](../tests/vrx_stream.c) check alignment, usage, count and coverage. Each phase uses 64 B plus 20 B per planned draw on this machine. A physical copy plan uses 32 B per copy in addition to encoded commands. Unused capacity is excluded.

| Optimized 100k scene | Emitted draws | M4 T2 B | M5 T2 B | M5 T2 B per input | M5 T2 B per emitted draw | M5 T1 B per emitted draw | M5 peak B |
|---|---:|---:|---:|---:|---:|---:|---:|
| Identical | 1 | 192 | 192 | 0.00192 | 192 | 8,000,000 | 19,325,356 |
| Unique | 100,000 | 10,000,092 | 6,800,124 | 68.00124 | 68.00124 | 80 | 29,725,252 |
| Random materials | 256 | 27,732 | 7,332 | 0.07332 | 28.64 | 31,250 | 19,341,676 |
| Four phases | 1,024 | 110,700 | 29,100 | 0.291 | 28.42 | 7,812.5 | 19,391,296 |

The unique case has no combined batches. In the other three rows each emitted draw is a combined batch. The CSV also reports ratios per combined batch and uses NA for zero denominators. Unique meshes reduced buffer changes from 400,000 to 200,002. Random materials reduced them from 1,024 to four. Reference mode still emits 100,001 separate copies for unique input. Its working set grew from 34,925,124 to 36,125,252 B.

### Destination patterns

All three [write patterns](vrx-milestone-5.csv) contain 8,192 five-byte writes, 40,960 useful bytes and 65,536 transferred bytes with initialized tails (62.5% useful). The independent oracle replays each request into destination images and compares every byte, including untouched gap sentinels. Both modes preserve write order.

| Pattern | Reference copies | Optimized copies | Reference planning ns | Optimized planning ns | Optimized peak B |
|---|---:|---:|---:|---:|---:|
| Contiguous storage, 8 B stride | 8,192 | 1 | 47,238 | 10,831 | 197,812 |
| Fragmented storage, 16 B stride | 8,192 | 8,192 | 47,710 | 48,470 | 788,588 |
| Alternating storage and vertex | 8,192 | 8,192 | 47,940 | 48,962 | 722,036 |

Copy planning includes freezing requests and constructing the physical plan. T2 encoding is separate. A destination gap or a different resource pair prevents merging. The CPU doubles measure no GPU transfer duration.

## GPU demo

The SDL Vulkan demo ran at 800 × 600 on a GeForce RTX 5080 with driver 620.73.04. Each milestone reports medians across twelve frames. CPU frame time includes waits. GPU timestamps span the command buffer, including rendering.

| Metric | M1 | M2 | M3 | [M4 samples](vrx-milestone-4-gpu.csv) | [M5 samples](vrx-milestone-5-gpu.csv) |
|---|---:|---:|---:|---:|---:|
| GPU command buffer (ns) | 10,048 | 9,984 | 10,832 | 8,208 | 9,088 |
| CPU frame (ms) | 15.19 | 16.55 | 14.85 | 16.03 | 15.00 |
| Transferred bytes per normal frame | 624 | 624 | 148 | 148 | 148 |

The M4 demo shares one physical pass across two phases. Median command-buffer time fell 24.2% from M3 and 18.3% from M1. Median CPU frame time including waits rose from both. The twelve normal frames include the first frame with no warm-up discarded. These measurements cannot establish isolated transfer throughput or the cause of the timing change. [6A](#gpu-controls-for-6g) establishes the larger transfers. See [6G.1](#scaling-results) for offscreen CPU waits and [6G.2](#isolated-upload-scaling) for measured copy throughput.

The M5 Vulkan run used driver 620.73.04. Median command-buffer time rose 10.7% from M4 and stayed 9.6% below M1. CPU time including waits fell from 16.03 ms in M4 and 15.19 ms in M1. Normal frames retained two draws, 33 instances and 376 B of T2. T1 fell from 224 to 216 B and occupied working memory rose from 1,020 to 1,268 B. The separate image check matched all 480,000 pixels.

## Milestone 6A controls

On 2026-12-13 we saved the [standard](vrx-6a/unchanged-standard.csv) and [persistent](vrx-6a/unchanged-extended.csv) runs of `4d873c9` before editing. The controls below use the working tree based on that revision. The compiler, recording, resource and replay algorithms are unchanged. Linux x86-64 7.3.0-15-generic, Ryzen 7 7800X3D (8 cores, 16 threads), GCC 15.3.0, GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0. CPU tests use SDL doubles. Workers use the OS scheduler without affinity. See the [reproduction commands](../vendor/vrx/README.md#milestone-6-controls).

**Decision.** Use the compiler-clock-free build for new elapsed-time comparisons and the normal build to attribute costs. Match worker count, input order, build and timing boundaries. Retain the normal standard series for historical context. No optimization was evaluated in 6A.

### Matched standard workloads

Optimized begin-through-compile nanoseconds. Compare the [first run](vrx-6a/standard.csv) and [repeat](vrx-6a/standard-repeat.csv) with [M1](vrx-baseline.csv) and [M5](vrx-milestone-5.csv). One warm-up, then the median trial of five or 101 for the two pair cases. All 32 reference and optimized rows matched M5 and the fresh unchanged build on inputs, command counts, bindings, copies, bytes and peaks. All 22 shared M1 rows retained input and emitted draws, instances and useful payload. The remaining cases have no M1 measurement.

| Scene | Workers | M1 | M5 | Unchanged | 6A | Repeat |
|---|---:|---:|---:|---:|---:|---:|
| empty | 1 | 160 | 632 | 631 | 631 | 631 |
| tiny | 1 | 350 | 872 | 862 | 1,804 | 872 |
| sorted | 1 | 3,228,142 | 3,644,221 | 3,690,297 | 3,641,757 | 3,648,359 |
| identical | 1 | 3,243,440 | 4,338,200 | 4,506,675 | 4,272,247 | 4,282,506 |
| identical | 2 | 4,533,866 | 3,776,840 | 3,734,339 | 3,847,872 | 3,823,266 |
| identical | 4 | 3,832,944 | 3,636,065 | 3,075,346 | 3,094,342 | 3,190,001 |
| unique | 1 | 7,354,486 | 7,606,117 | 7,631,845 | 7,653,616 | 7,773,851 |
| materials | 1 | 3,996,490 | 5,942,062 | 6,119,434 | 5,940,980 | 5,948,805 |
| transparent | 4 | 54,082 | 53,430 | 57,577 | 53,690 | 52,589 |
| painter | 4 | 52,849 | 52,578 | 53,089 | 54,081 | 52,098 |
| uploads | 1 | 27,691 | 67,697 | 64,621 | 86,983 | 68,188 |
| mixed_16MiB | 1 | — | 139,621 | 138,299 | 134,632 | 134,331 |
| fragmented | 1 | — | 109,535 | 109,845 | 106,329 | 106,139 |
| interleaved | 1 | — | 104,455 | 101,360 | 104,295 | 110,668 |
| pair_direct | 1 | — | 852 | 841 | 842 | 851 |
| pair | 1 | — | 842 | 821 | 822 | 832 |

M1 included gathering in sorting and timed compilation separately. Backend and stream begin entered the interval in M2. M4 moved gathering and ordering into compilation. M5 added stage clocks. Single-worker standard runs execute inline, and parallel standard totals include thread creation and join. Compare whole standard totals across those boundaries with caution. M1 has no equivalent persistent-worker series or reliable tail measurements.

One-worker identical and materials remain about 32% and 49% above M1 in the repeat. Small writes still cost 2.46× M1 despite transferring a third as many bytes. The one-draw 1,804 ns trial fell to 872 ns on repeat. Five trials give little evidence for a new regression. See [6B–6F](../TODO.md#6-measure-cpu-optimizations-independently) for the open recording, ordering, emission and upload investigations.

### Persistent elapsed time

The [unchanged M5 pre-refactor control](vrx-milestone-5-control.csv) is the historical elapsed-time baseline. The [M5 result](vrx-milestone-5-after-1.csv) and the fresh unchanged run have the newer stage clocks. The [old instrumented build](#compiler-timing-and-trust-boundaries) added 600,000 reads for lookups alone per 100k indexed draws. With the other nested probes it raised eight-worker serial medians by 13.77 ms for identical and 13.45 ms for four phases. Those measurements demonstrate probe cost and are excluded from the elapsed-time baseline.

The original eight groups use [the M5 inputs](#persistent-compiler-workloads). Four additional worker counts each for unique geometry and random materials use the same reverse, strided distribution. Sorted keeps ascending IDs on one worker. Empty has no dispatch. Tiny sends one draw to the persistent worker. Each group starts a pool outside the frame, discards one warm-up and retains 101 optimized trials. Each trial checks independent replay after the end timestamp. All 7,676 trials matched counts and footprints across builds and repeats. Each of the original eight groups also matched the M5 result.

Times in ms. Serial columns give medians. Total includes setup, producer work, synchronization and serial compilation. The last four columns use normal clocks. See [all percentiles](vrx-6a/percentiles.csv) for every group, recording speedup and the two repeats. Each interval uses independent nearest ranks 51, 96 and 100.

| Scene | Workers | M5 control serial | M5 serial | Unchanged serial | 6A serial 1 | Serial 2 | Total 1 | P95 1 | P99 1 | P99 2 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| identical | 1 | 2.724 | 2.678 | 2.453 | 2.695 | 2.594 | 4.825 | 5.178 | 5.512 | 5.148 |
| identical | 2 | 2.460 | 2.473 | 2.448 | 2.477 | 2.453 | 3.677 | 4.008 | 4.138 | 4.079 |
| identical | 4 | 2.515 | 2.472 | 2.447 | 2.480 | 2.436 | 3.098 | 3.429 | 3.628 | 3.318 |
| identical | 8 | 2.484 | 2.446 | 2.456 | 2.467 | 2.467 | 2.857 | 3.029 | 3.192 | 2.987 |
| phases | 1 | 4.304 | 4.437 | 4.603 | 4.345 | 4.381 | 6.226 | 6.307 | 6.706 | 6.917 |
| phases | 2 | 4.238 | 4.445 | 4.378 | 4.360 | 4.391 | 5.528 | 5.879 | 6.157 | 6.208 |
| phases | 4 | 4.391 | 4.202 | 4.203 | 4.199 | 4.214 | 4.805 | 4.938 | 5.166 | 5.432 |
| phases | 8 | 3.736 | 3.731 | 3.732 | 3.747 | 3.732 | 4.106 | 4.303 | 4.466 | 4.648 |

Eight-worker recording speedups were 5.45× and 4.77× for identical, 6.14× and 4.59× for phases. Serial compilation still takes roughly 86% and 91% of their first-run total medians. The two four-phase serial medians differ by 0.4%, while total P99 varies by 4.1%. Keep both tails.

### Timer cost and stage ranking

We ran [on 1](vrx-6a/on-1.csv), [off 1](vrx-6a/off-1.csv), [on 2](vrx-6a/on-2.csv), [off 2](vrx-6a/off-2.csv) in that order. The only build flag difference was `-DVRX_BENCH_NO_COMPILER_TIMERS`. It removes 15 compiler clock reads per populated frame and 14 per empty frame. Backend begin, harness clocks, worker timing and command accounting remain in both. The [summary checker](../tests/vrx_percentiles.py) checks paired timer settings, signatures, sample IDs and [timing identities](#compiler-timing-and-trust-boundaries). Disabled measurements and the derived remainder are unavailable. Outer serial and total intervals stay measurable.

Serial medians and on minus off differences in **ns**. Deltas compare successive runs on identical workloads. They include scheduling and build variation. Negative values illustrate noise. The empty and tiny results show why a fixed correction per draw would mislead.

| Scene | Workers | On 1 | Off 1 | Difference 1 | On 2 | Off 2 | Difference 2 |
|---|---:|---:|---:|---:|---:|---:|---:|
| empty | 1 | 391 | 81 | +310 | 391 | 81 | +310 |
| identical | 1 | 2,695,025 | 2,652,154 | +42,871 | 2,593,605 | 2,633,359 | -39,754 |
| identical | 2 | 2,476,685 | 2,463,060 | +13,625 | 2,453,011 | 2,453,152 | -141 |
| identical | 4 | 2,480,132 | 2,485,031 | -4,899 | 2,435,770 | 2,465,485 | -29,715 |
| identical | 8 | 2,466,787 | 2,487,967 | -21,180 | 2,467,298 | 2,461,257 | +6,041 |
| materials | 1 | 4,443,658 | 4,252,018 | +191,640 | 4,422,047 | 4,425,404 | -3,357 |
| materials | 2 | 4,215,670 | 4,240,026 | -24,356 | 4,176,988 | 4,186,817 | -9,829 |
| materials | 4 | 4,192,717 | 4,191,315 | +1,402 | 4,214,608 | 4,233,554 | -18,946 |
| materials | 8 | 3,763,855 | 3,756,120 | +7,735 | 3,766,200 | 3,761,530 | +4,670 |
| phases | 1 | 4,345,193 | 4,419,412 | -74,219 | 4,380,950 | 4,598,617 | -217,667 |
| phases | 2 | 4,359,901 | 4,429,921 | -70,020 | 4,390,758 | 4,429,251 | -38,493 |
| phases | 4 | 4,199,350 | 4,202,626 | -3,276 | 4,214,268 | 4,194,040 | +20,228 |
| phases | 8 | 3,746,522 | 3,791,587 | -45,065 | 3,731,575 | 3,722,257 | +9,318 |
| sorted | 1 | 2,053,273 | 2,048,304 | +4,969 | 1,908,833 | 2,118,455 | -209,622 |
| tiny | 1 | 591 | 311 | +280 | 591 | 411 | +180 |
| unique | 1 | 5,952,792 | 5,851,883 | +100,909 | 5,981,265 | 5,964,664 | +16,601 |
| unique | 2 | 5,843,007 | 5,774,167 | +68,840 | 5,799,926 | 5,785,679 | +14,247 |
| unique | 4 | 5,885,105 | 5,842,074 | +43,031 | 5,873,764 | 5,800,928 | +72,836 |
| unique | 8 | 5,891,096 | 5,859,368 | +31,728 | 5,808,682 | 5,826,986 | -18,304 |

On empty frames the clocks added 310 ns in both pairs, 79% of the measured serial median. On one draw the differences were 280 and 180 ns, with first-run synchronization alone at 5,561 ns. At 100k inputs paired differences ranged from −218 to +192 µs. The sign reversed between repeats in several groups. These runs cannot resolve a stable clock cost at that scale.

Ranked first-run exclusive medians in **µs** for one worker. The last columns show measured total median and tails, including setup and dispatch. The remainder includes outer clock costs. On short frames the individual stage values are close to timer resolution, so their order is descriptive only.

| Scene | Largest | Second | Third | Peak B | Total | P95 | P99 |
|---|---|---|---|---:|---:|---:|---:|
| empty | other 0.121 | resolve 0.040 | emit 0.030 | 112 | 0.521 | 0.531 | 0.551 |
| identical | sort 1,078.619 | validate 907.178 | batch 303.328 | 19,325,356 | 4,824.720 | 5,177.831 | 5,512.187 |
| materials | validate 1,825.297 | sort 1,242.767 | batch 715.079 | 19,341,676 | 6,590.205 | 6,982.830 | 7,200.357 |
| phases | validate 1,775.132 | sort 954.797 | batch 700.542 | 19,391,296 | 6,225.904 | 6,306.685 | 6,706.343 |
| sorted | validate 1,023.456 | sort 350.666 | batch 301.905 | 19,325,356 | 4,222.844 | 4,523.537 | 4,578.259 |
| tiny | other 0.182 | emit 0.081 | resolve 0.050 | 552 | 6.452 | 7.945 | 9.478 |
| unique | emit 2,301.478 | validate 959.155 | sort 942.774 | 29,725,252 | 7,875.711 | 8,470.605 | 8,500.771 |

On empty frames emission, allocation and batching tied for third. On tiny frames resolution, allocation and partitioning tied for third. Unique emission leads at every worker count, with validation and ordering trading places behind it. At eight workers identical ordering and validation are close (907 and 891 µs). Validation leads materials and phases at every worker count. First-run one-worker recording / compilation cost per input in ns was 21.46 / 20.53 sorted, 21.09 / 26.95 identical, 20.07 / 59.53 unique, 21.34 / 44.44 materials and 18.61 / 43.45 phases. Each large input occupies 80 B of T1. T2 bytes per emitted draw, batching ratios and peaks match the [M5 representation](#draw-choice-and-representation).

### Hardware counters

Host probes targeted the compiler-clock-free binary with `--extended` for the large streams. Both failed before sampling on this host. We left host settings unchanged.

| Metric | Linux perf probe | Outcome |
|---|---|---|
| Cache references and misses | `perf stat -e cache-references:u,cache-misses:u` | Unavailable. Access denied with `perf_event_paranoid=4` |
| DRAM read and write bandwidth | `perf stat -M umc_mem_read_bandwidth,umc_mem_write_bandwidth` | Unavailable. No UMC event source in sysfs, and perf could not resolve `umc_cas_cmd.wr`. No resctrl monitoring groups were exposed |

Occupied bytes and encoded transfers cannot establish cache misses or DRAM traffic. A process-wide perf run would include oracle and setup work. Keep any such results separate from the timed serial interval.

### GPU controls for 6G

NVIDIA GeForce RTX 5080, driver 620.73.04, SDL Vulkan, 800 × 600. The [offscreen runner](../tests/vrx_gpu_controls.c) uses the demo shaders, a hidden window, SDL GPU debug mode off, one clear/store pass, three fenced slots and the existing [Vulkan timestamp layer](../tests/vrx_gpu_time.c). No cycling or execution path changed. The [2,424 samples](vrx-6a/gpu/samples.csv) cover two independent runs with 101 optimized measurements per scene. Each group first verifies a reference and an optimized frame, then warms all three slots. The final measured submission also gets a readback after timing. The [checker](../tests/vrx_gpu_samples.py) pairs every render command buffer by frame number and checks device, counts, sizes and complete groups. Readback commands have no render pass and are excluded.

The draw controls render a 64 × 64 triangle grid with identical uploads. The unique scene uses separate geometry slices. The batched scene reuses a single slice and the four-phase scene distributes shared geometry by sequence modulo four. All 4,096 centers must be covered and all 480,000 pixels must match the scene’s reference. The bulk controls fill one storage slice, with a matching no-copy clear using the same 64 MiB staging and storage budgets per slot. The [small-write patterns](#destination-patterns) use the M5 sizes and strides. Downloads check every useful byte and initialized tail against the expected values, including both interleaved destinations. CPU replay separately checks untouched gaps.

Times in **µs**. GPU top-to-bottom command-buffer timestamps include copies, rendering and device scheduling. CPU time spans begin through submit including slot waits, validation and replay. The intervals can overlap. The [per-run summary](vrx-6a/gpu/percentiles.csv) includes compilation, CPU and GPU tails and occupied bytes. [6G.1](#scaling-results) separates submission and waits. [6G.2](#isolated-upload-scaling) measures isolated copy throughput.

| Scene | Draws | Copies | Transfer B | CPU median 1 | GPU median 1 | GPU P95 1 | GPU P99 1 | GPU median 2 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| unique | 4,096 | 3 | 598,016 | 827.619 | 104.768 | 120.448 | 121.344 | 104.832 |
| batched | 1 | 3 | 598,016 | 200.295 | 36.032 | 52.736 | 54.752 | 35.808 |
| phases | 4 | 3 | 598,016 | 216.285 | 36.320 | 54.368 | 54.976 | 36.288 |
| uploads | 0 | 1 | 65,536 | 75.873 | 5.344 | 5.376 | 5.376 | 5.344 |
| fragmented | 0 | 8,192 | 65,536 | 7,478.207 | 7,470.016 | 7,506.016 | 7,524.288 | 7,467.744 |
| interleaved | 0 | 8,192 | 65,536 | 6,635.991 | 6,613.824 | 6,884.896 | 6,976.128 | 6,607.200 |
| no_copy | 0 | 0 | 0 | 14.417 | 1.440 | 1.504 | 1.568 | 1.440 |
| 1MiB | 0 | 1 | 1,048,576 | 57.477 | 42.240 | 42.848 | 43.904 | 42.208 |
| 4MiB | 0 | 1 | 4,194,304 | 188.683 | 151.072 | 152.896 | 154.560 | 152.448 |
| 16MiB | 0 | 1 | 16,777,216 | 709.888 | 589.536 | 596.992 | 603.744 | 591.136 |
| 32MiB | 0 | 1 | 33,554,432 | 1,590.006 | 1,115.616 | 1,289.152 | 1,313.248 | 1,173.408 |
| 64MiB | 0 | 1 | 67,108,864 | 3,020.544 | 2,044.800 | 2,405.952 | 2,468.416 | 2,105.760 |

The 8,192-copy cases took 6.61–7.47 ms at the median versus 5.34 µs for one contiguous copy. Preserve the controls for [6B](../TODO.md#6b-upload-allocation-and-fragmentation) and 6G. The normal [twelve-frame swapchain series](vrx-6a/demo.csv) separately measured 8,512 ns GPU and 14.61 ms CPU including waits, versus 9,088 ns / 15.00 ms in M5 and 10,048 ns / 15.19 ms in M1. Those small samples include startup and presentation pacing. The new offscreen cases have no historical GPU counterparts.

## Milestone 6B upload allocation and fragmentation

**Decision.** Mirror vertex, index and storage partitions in the existing mapping when their budgets fit. Let producers reserve equal elements in blocks. Keep the original request log and coalesce during compilation. These changes reduce the 8,192 alternating writes to two copies, preserve all zero tails and leave real gaps untouched. [Allocation contract](../vendor/vrx/README.md#frame-allocation) and [upload path](architecture.md#current-upload-path).

On 2026-12-14 we captured the [unchanged CPU series](vrx-6b/unchanged-standard.csv) and [two unchanged GPU runs](vrx-6b/unchanged-gpu/samples.csv) at `9e80722` before edits. The [unchanged GPU summary](vrx-6b/unchanged-gpu/percentiles.csv) reproduced 6A at 5.312 µs contiguous, 7.521 ms fragmented and 6.670 ms alternating in run 1. We then added test probes and collected the full sweep and mixed controls before changing any library source. Same host and build as [6A](#milestone-6a-controls), Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 GNU C11 `-O2`, SDL 3.5.0 Vulkan on GeForce RTX 5080, driver 620.73.04. See [runner commands](../vendor/vrx/README.md#upload-experiments).

### Fixed 64 KiB sweep

One hidden 800 × 600 clear/store pass, three fenced slots. The sweep uses reference compilation to force exactly N equal storage uploads at contiguous offsets, regardless of the optimizer. Zero copies use the same pass and capacities. The stress and mixed scenes below measure the optimizer separately. The [Vulkan layer](../tests/vrx_gpu_time.c) sums actual `vkCmdCopyBuffer` regions and byte lengths for each render command buffer. The [checker](../tests/vrx_gpu_samples.py) requires a timestamp pair, exact T2 agreement and positive GPU time for every frame. Downloads use separate command buffers.

Each variant below includes the whole sweep. Each of four runs per variant starts each scene with two correctness frames and three warm-ups, then retains 101 samples. Runs 1 and 3 use normal compiler clocks without backend probes. Runs 2 and 4 add [linker probes](../tests/vrx_upload_times.c). Tables use independent nearest ranks 51, 96 and 100. All times below are **µs** unless labeled otherwise.

| Copies | Control CPU 1 | Control GPU 1 | Validate 2 | Replay 2 | Submit 2 | Wait 2 | Final CPU 1 | Final GPU 1 | GPU P95 | GPU P99 |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 4.59 | 1.44 | 0.05 | 1.08 | 1.81 | 0.33 | 4.43 | 1.60 | 1.95 | 2.08 |
| 1 | 5.90 | 4.93 | 0.07 | 1.58 | 1.95 | 0.33 | 5.80 | 4.86 | 5.34 | 5.76 |
| 4 | 7.08 | 7.42 | 0.09 | 2.70 | 2.04 | 0.32 | 6.70 | 7.26 | 7.90 | 8.45 |
| 16 | 12.97 | 17.38 | 0.18 | 7.70 | 2.36 | 0.40 | 13.40 | 17.28 | 17.98 | 18.59 |
| 64 | 60.90 | 56.90 | 0.56 | 30.53 | 3.97 | 14.52 | 60.94 | 56.83 | 61.06 | 61.82 |
| 256 | 226.80 | 222.91 | 1.90 | 95.38 | 8.88 | 112.56 | 225.46 | 220.86 | 221.95 | 365.18 |
| 1,024 | 1,114.59 | 1,112.00 | 7.18 | 375.40 | 27.90 | 688.15 | 1,105.96 | 1,099.71 | 1,239.36 | 1,252.51 |
| 4,096 | 3,803.64 | 3,756.29 | 29.57 | 1,625.20 | 117.35 | 1,974.87 | 3,802.47 | 3,735.49 | 3,927.49 | 3,981.70 |
| 8,192 | 6,746.81 | 6,679.46 | 64.89 | 3,235.37 | 221.49 | 3,160.22 | 6,656.00 | 6,605.95 | 6,859.26 | 6,905.34 |

Even adjacent writes cost milliseconds when forced apart. The timing includes SDL dispatch and the Vulkan commands SDL records. This experiment cannot isolate driver barriers or DMA throughput. Backend stages above come from control run 2. Validation checks T2 and coverage while mapped. Replay records SDL commands. Submission is the call returning the fence. Wait is the actual wait for a previous use of this slot. CPU begin through submit also includes setup, producer, optional packing, compilation, unmap, command acquisition and accounting. GPU timestamps run top to bottom including rendering. The CPU and GPU intervals overlap.

`copy_ns` is inside `compile_ns`. The checker requires producer + packing + compile + validation + replay + submission + wait ≤ CPU on every frame. Disabled probes are `NA`. We never sum independent medians. On the unchanged library, adding eight backend clock reads plus wrapper calls changed CPU medians by +90 and +179 ns on empty, +211 and +79 ns at one copy, and +80.34 and +9.53 µs at 8,192 copies. Alternating destinations varied by −53.60 and +44.42 µs. The final empty deltas were +181 and +210 ns. Queue and scheduling variability dominate some differences. Both paired builds include Vulkan counting and producer clocks. The original unchanged series predates both. Its 79.39 µs contiguous CPU median compares with 77.10 µs in the new control, with different arena budgets. No fixed correction was applied.

### Destination and mixed results

The unchanged control and final direct runs use the same 1 MiB mapping and 256/64/512 KiB vertex/index/storage partitions per slot. The [three M5 patterns](#destination-patterns) each request 8,192 × 5 B, use 40,960 B and transfer 65,536 B. The [GPU runner](../tests/vrx_gpu_controls.c) primes storage in all slots with `0xcd` for the 16 B stride and checks every gap, including the last one. The contiguous and alternating patterns have 8 B stride. Downloads check every useful byte and zero tail.

The mixed grid uses 4,096 distinct indexed triangles. Each producer group writes vertices, 16-bit indices and matrices in that order. The compiler adds 4,096 instance records. Every variant draws the same scene and transfers 245,760 + 24,576 + 262,144 + 65,536 = 598,016 useful bytes. All triangle centers, all 480,000 pixels, every producer byte and all four words of each instance record are checked for the reference, optimized and final sampled frames. Absolute matrix indices include the slot base. Readbacks and priming are outside measured frames.

Run 1 medians and final tails. Peak is occupied VRX working bytes including the producer permutation when used. It excludes unused capacity and native driver storage. The direct path performs zero repacking.

| Scene | Requests | Copies before → after | Peak B before → after | CPU before → after | CPU P95 / P99 | GPU before → after | GPU P95 / P99 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Contiguous | 8,192 | 1 → 1 | 204,980 → 204,980 | 77.10 → 64.41 | 91.71 / 124.85 | 5.312 → 5.312 | 5.376 / 5.536 |
| Fragmented | 8,192 | 8,192 → 8,192 | 794,732 → 794,732 | 7,606.74 → 7,595.43 | 7,883.97 / 8,270.66 | 7,526.11 → 7,606.40 | 7,759.87 / 7,767.30 |
| Interleaved | 8,192 | 8,192 → 2 | 729,204 → 237,812 | 6,785.83 → 78.76 | 85.15 / 86.45 | 6,689.41 → 6.112 | 6.144 / 6.304 |
| Mixed 4 | 4,108 | 12 → 3 | 1,492,092 → 1,491,564 | 880.86 → 863.17 | 867.00 / 873.98 | 108.99 → 105.79 | 116.58 / 120.70 |
| Mixed 64 | 4,288 | 192 → 3 | 1,506,492 → 1,495,164 | 952.78 → 865.78 | 870.83 / 875.96 | 292.00 → 106.08 | 116.38 / 120.48 |
| Mixed 1,024 | 7,168 | 3,072 → 3 | 1,794,236 → 1,552,764 | 3,689.52 → 892.68 | 898.19 / 908.44 | 3,599.81 → 105.98 | 115.87 / 116.80 |

In run 3 contiguous CPU improved from 75.15 to 65.09 µs. Both runs measured 5.312 µs GPU before and after against 5.344 µs in 6A. The one-request sweep repeated at 4.928 µs. Interleaved GPU repeated at 6.144 µs and mixed 1,024 at 106.304 µs. Fragmented GPU repeated at 7.491 ms, close to the 7.47 ms in 6A. Replicating the stride in staging cannot remove destination holes. Only the allocator-owned final word can be initialized before handing each span to its caller. Overwriting the next eight bytes would corrupt the sentinel.

Final run 2 stage medians. Copy planning includes freezing any stable permutation. Native submission cost falls sharply when the command stream shrinks.

| Scene | Producer | Copy planning | Validation | Replay | Submission | Fence wait | CPU total |
|---|---:|---:|---:|---:|---:|---:|---:|
| Contiguous | 40.97 | 12.09 | 7.15 | 1.73 | 1.96 | 0.23 | 65.71 |
| Fragmented | 44.42 | 57.68 | 64.42 | 3,151.38 | 228.14 | 3,969.17 | 7,565.23 |
| Interleaved | 39.93 | 22.05 | 9.38 | 2.42 | 2.39 | 0.23 | 79.04 |
| Mixed 4 | 102.24 | 5.83 | 112.18 | 435.38 | 3.17 | 0.39 | 879.35 |
| Mixed 64 | 102.71 | 6.39 | 108.11 | 418.14 | 3.25 | 0.41 | 853.61 |
| Mixed 1,024 | 111.22 | 14.96 | 111.94 | 421.47 | 3.22 | 0.42 | 886.30 |

### Reservation cost and contention

The [worker test](../tests/vrx_upload_workers.c) alternates policies and useful lengths on persistent threads with SDL doubles. [First run](vrx-6b/workers-1.csv), [second run](vrx-6b/workers-2.csv) and [checked percentiles](vrx-6b/worker-percentiles.csv) cover 4,848 trials after one warm-up per group. Each frame compiles 8,192 requests to one 65,536 B copy and checks all bytes against the absolute destination pattern. Compiler clocks are off. Thread-local counters count failed atomic exchanges in this diagnostic build. Contention can change with instrumentation and scheduling. Use the standard and GPU runs for elapsed-time comparisons without spin counters.

Reserve is the longest worker reservation loop, or the coordinator's single reservation before dispatch. It includes result storage, logging and tail initialization. The producer interval includes setup, dispatch, reservation, filling and join. It can overlap one worker's reservation with another's fill. Total adds the measured serial compile call. The matched 8 B case omits tail initialization at the same stride. Subtracting these medians cannot isolate padding cost under contention.

| Workers | Policy | Reserve 5 B | Reserve 8 B | Failed exchanges | Total 5 B | P95 | P99 |
|---:|---|---:|---:|---:|---:|---:|---:|
| 1 | Individual | 49.65 | 38.00 | 0 | 115.12 | 141.28 | 148.19 |
| 1 | Local | 14.91 | 8.95 | 0 | 79.27 | 94.52 | 95.45 |
| 1 | Bulk | 7.91 | 6.53 | 0 | 72.26 | 86.02 | 110.57 |
| 2 | Individual | 228.76 | 239.60 | 3,984 | 272.71 | 325.81 | 339.46 |
| 2 | Local | 9.75 | 6.06 | 0 | 52.31 | 62.96 | 70.48 |
| 2 | Bulk | 10.37 | 6.72 | 0 | 52.50 | 63.40 | 90.58 |
| 4 | Individual | 468.08 | 457.29 | 25,202 | 503.24 | 548.06 | 567.34 |
| 4 | Local | 7.90 | 6.72 | 12 | 42.64 | 55.83 | 61.34 |
| 4 | Bulk | 10.74 | 6.92 | 0 | 44.40 | 68.66 | 84.98 |
| 8 | Individual | 844.97 | 829.10 | 62,914 | 875.82 | 933.66 | 955.27 |
| 8 | Local | 11.64 | 10.11 | 231 | 42.66 | 46.62 | 48.97 |
| 8 | Bulk | 10.70 | 6.92 | 0 | 41.15 | 47.73 | 52.80 |

One acquisition per element, 128-element local block or whole array means 8,192, 64 or one successful lock acquisition. Each request still costs 16 B. The log costs 16, 2,048 or 131,072 B per transaction, respectively. Caller results use 24 B for a slice or 32 B for a block on this host. The test stores a uniform 32 B result, occupying 262,144 / 2,048 / 32 B outside VRX. Inside VRX each policy peaks at 197,812 B. At five useful bytes, 24,576 B are owned padding. Exact block counts strand zero elements. The storage partition and request limit are full, leaving 512 B of staging reserved for other destinations. Setup also budgets 8 B per possible draw range and 4 B per possible permutation index in partitioned layouts. Neither is occupied in these storage-only frames.

**Keep bulk reservations** when the count is known. Local blocks let independent producers reserve their own counts. They save nearly all contention without fixed per-worker quotas. At eight workers the second run took 877.20 / 41.85 / 40.89 µs total. Ordering across workers still follows reservation order. Preassign disjoint block elements for deterministic offsets. For unknown counts and heterogeneous usage keep individual allocation. In the real contiguous workload one bulk reservation reduced producer time from 40.04 to 12.19 µs and total CPU to 36.45 µs (P95 43.86, P99 43.98). Two bulk reservations for the alternating payload took 50.38 µs total with 6.144 µs GPU. Bulk lowers reservation cost even for fragmented storage but leaves its 8,192 GPU copies intact.

### Placement and coalescing decisions

The shared-budget experiments use 2 MiB staging, 256 KiB vertex, 2 MiB index and 512 KiB storage. This forces the shared cursor while providing scratch for the placement comparison. All four policies below keep useful and transferred bytes equal. The grouped producer processes each 256 alternating writes as two 128-element runs and combines mesh updates into at most 32 groups. Post-join placement instead copies producer extents into a disjoint suffix in stable buffer order before reserving generated tables. It copies 65,536 B or 532,480 B on the CPU and charges the reordered producer log to peak memory. Original producer bytes remain live. This single-compile experiment runs between producer join and the normal compiler. Packing time includes the extra copies and log work.

| Comparison, run 1 | Copies | Packing | Peak B | CPU total | GPU |
|---|---:|---:|---:|---:|---:|
| Original shared, alternating | 8,192 | 0 | 729,204 | 6,835.86 | 6,763.84 |
| Grouped, alternating | 64 | 0 | 209,012 | 106.61 | 58.05 |
| Repack, alternating | 2 | 27.89 | 401,652 | 106.34 | 6.14 |
| Original shared, mixed 4 | 12 | 0 | 1,492,092 | 879.19 | 108.93 |
| Repack, mixed 4 | 3 | 8.55 | 2,024,188 | 896.83 | 104.96 |
| Original shared, mixed 64 | 192 | 0 | 1,506,492 | 951.45 | 292.03 |
| Repack, mixed 64 | 3 | 9.30 | 2,029,948 | 887.31 | 105.09 |
| Original shared, mixed 1,024 | 3,072 | 0 | 1,794,236 | 3,664.04 | 3,583.20 |
| Grouped, mixed 1,024 | 96 | 0 | 1,498,812 | 906.35 | 195.52 |
| Repack, mixed 1,024 | 3 | 20.11 | 2,179,452 | 929.26 | 105.18 |

**Keep direct placement.** Mirroring existing budgets avoids a payload readback from mapped upload memory. The initial arena candidate took 92.72 µs CPU and 6.14 µs GPU for alternating writes, shrinking the 8,192 requests to two copies with no extra CPU copy. The compiler builds a stable permutation of producer indices only for mixed partitioned uploads. This costs 32,768 B for alternating writes, saving 8,190 physical plan and command pairs of 64 B each. Indexing the original log also preserves generated table identity. A mapping smaller than the sum remains shared. Grouping by destination at the producer is useful on these budgets when callers know the entire job.

**Reject unconditional repacking.** With 532,480 B to move, saving nine commands failed to cover packing cost on the mixed 4 case. Saving 189 paid off in both runs. We tested a conservative threshold of 64 saved commands on the final shared build. It requires multiple dense destinations and space for both the new producer image and the generated suffix. It skips mixed 4. In mixed 64 and 1,024 the decision and packing cost 9.80 and 25.83 µs, CPU totals fell from 920.27 and 3,571.28 to 888.60 and 914.06 µs, and GPU times fell from 292.22 and 3,556.13 to 105.09 and 104.96 µs. Alternating writes took 47.33 µs for detection and packing, 113.38 µs CPU and 6.14 µs GPU. Keep this policy experimental for 6G. The threshold is bracketed by sparse samples on one driver. It needs spare space, and CPU reads from mapped upload memory may cost more on other devices.

**Reject incremental coalescing under the reservation lock.** The prototype kept a gap flag in the rollback snapshot. Each reservation compared the prior head with its aligned start and checked the block stride. With no gaps it emitted each nonempty mirrored extent directly, leaving validation against the original requests intact. Otherwise it used the compiler scan. Relative to the pre-tail-change individual build, contiguous planning fell from 12.02 to 0.03 µs but producer time rose from 56.29 to 77.67 µs. CPU total rose from 81.06 to 90.46 µs, repeating at 82.29 versus 89.93. Mixed 1,024 improved slightly from 895.69 to 887.83 µs. Keep compiler-only merging. The final allocator narrows the span after checking the 64-bit extent and initializes the last partial word with one fixed-width store. It owns that entire word until the producer receives the span. Neither an alignment gap nor an overlapping write is eligible for merging.

### 6B controls for 6G

Each linked sweep has 6,060 measured frames. Early control files predate the separate packing column. Runs without repacking do no extra payload copies. Each summary retains stage and total tails. Preserve these controls and rerun the direct, bulk, original shared and conditional cases on matching budgets in [6G](../TODO.md#6g-real-gpu-performance-and-integration).

| Experiment in execution order | Raw observations | Per-run percentiles |
|---|---|---|
| Unchanged library, direct comparison budgets | [control](vrx-6b/control/samples.csv) | [Summary](vrx-6b/control/percentiles.csv) |
| Unchanged library, shared comparison budgets | [shared](vrx-6b/shared/samples.csv) | [Summary](vrx-6b/shared/percentiles.csv) |
| Grouped producer | [grouped](vrx-6b/grouped/samples.csv) | [Summary](vrx-6b/grouped/percentiles.csv) |
| Post-join placement | [repack](vrx-6b/repack/samples.csv) | [Summary](vrx-6b/repack/percentiles.csv) |
| Initial destination partitions | [arenas](vrx-6b/arenas/samples.csv) | [Summary](vrx-6b/arenas/percentiles.csv) |
| Initial block API | [bulk](vrx-6b/bulk/samples.csv) | [Summary](vrx-6b/bulk/percentiles.csv) |
| Individual calls with the block implementation | [direct](vrx-6b/direct/samples.csv) | [Summary](vrx-6b/direct/percentiles.csv) |
| Incremental prototype | [incremental](vrx-6b/incremental/samples.csv) | [Summary](vrx-6b/incremental/percentiles.csv) |
| Final partitions and individual calls | [final](vrx-6b/final/samples.csv) | [Summary](vrx-6b/final/percentiles.csv) |
| Final partitions and block calls | [final-bulk](vrx-6b/final-bulk/samples.csv) | [Summary](vrx-6b/final-bulk/percentiles.csv) |
| Final shared cursor | [final-shared](vrx-6b/final-shared/samples.csv) | [Summary](vrx-6b/final-shared/percentiles.csv) |
| Conditional post-join placement | [conditional](vrx-6b/conditional/samples.csv) | [Summary](vrx-6b/conditional/percentiles.csv) |

The [standard series](vrx-6b/standard.csv) preserves all 32 M5 and 6A command and transfer counts and all 22 shared M1 logical results. It retains the historical tight staging budget for alternating writes. Its 8,192 copies expose the remaining cost when independent full source partitions cannot fit. Begin-through-compile optimized CPU medians in ns follow. The [6A repeat](vrx-6a/standard-repeat.csv) is shown beside the first run because small trials varied. See [historical boundaries](#sources-and-measurement-boundaries).

| Workload | M1 | M5 | 6A / repeat | Unchanged | Final |
|---|---:|---:|---:|---:|---:|
| Contiguous | 27,691 | 67,697 | 86,983 / 68,188 | 70,632 | 48,801 |
| Fragmented | — | 109,535 | 106,329 / 106,139 | 111,359 | 91,551 |
| Interleaved | — | 104,455 | 104,295 / 110,668 | 113,673 | 95,378 |
| Mixed 16 MiB | — | 139,621 | 134,632 / 134,331 | 147,406 | 136,796 |

The contiguous individual path still costs 76% more CPU than M1, which replicated the transfer three times and lacked destination-aware requests. The [unchanged-budget GPU repeat](vrx-6b/gpu/samples.csv) and [summary](vrx-6b/gpu/percentiles.csv) retain the original 6A workloads. Contiguous CPU fell to 64.85 µs with 5.312 µs GPU. Shared alternating and gapped storage still measured 6.78 and 7.67 ms GPU. The [twelve swapchain frames](vrx-6b/demo.csv) measured 8,960 ns GPU and 16.32 ms CPU including waits versus 8,512 ns and 14.61 ms in 6A. This short paced series includes startup. The independent image check matched 480,000 pixels.

## Milestone 6C validation and recording efficiency

**Validate in worker arena order.** The previous compiler walked packet pointers after sorting by material. Changing only pointer order approximately doubled the cost of the same checks. The [new path](architecture.md#current-recording-and-ordering) validates the gathered references before any permutation, reuses exact geometry matches and checks dense matrix ownership in bulk. Recording writes the typed packet directly and checks live identities without following allocation pointers. The public API, packet layout, ordering algorithms, allocator and copy policy are unchanged.

On 2026-12-14 we saved the [standard series](vrx-6c/unchanged-standard.csv), [paired controls](vrx-6c/before/percentiles.csv) and [GPU sweep](vrx-6c/before-uploads/samples.csv) on clean `6afbe15` before editing the implementation. Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0. CPU tests use SDL doubles. All persistent groups discard one warm-up and retain 101 trials. Medians, P95 and P99 use independent ranks 51, 96 and 100. CPU placement follows the OS scheduler except where explicitly pinned. See [reproduction commands](../vendor/vrx/README.md#validation-and-recording-experiments).

### Fixed packet traversal

The [probe](../tests/vrx_traversal.c) records 100,000 indexed packets once, in descending sequence with the standard 256 material assignments and one matrix per draw. It checks both compiler modes, T2 validation, material order, ties and expanded indices first. It rotates three views of those same packet addresses between trials. Sequential follows increasing arena addresses, random uses a seeded Fisher–Yates permutation and material follows execution order. Each view costs 1.6 MB of test storage outside VRX. Only the validator call is timed. The second fixture changes slice offsets to eliminate geometry reuse, keeping material assignments, buffer sizes and allocation pattern fixed. Full handle values stay fixed within each comparison.

Median ns per draw, first run / repeat. The control calls the original phase validator with each span. The new build passes it directly to the packet validator. Production validation follows the sequential traversal. No material lookup occurs in either validator.

| Geometry | Traversal | 6B control | 6C |
|---|---|---:|---:|
| Shared | Sequential | 8.55 / 8.54 | 3.36 / 3.37 |
| Shared | Random | 17.27 / 17.18 | 6.85 / 6.85 |
| Shared | Material | 17.64 / 17.51 | 6.92 / 6.91 |
| Unique | Sequential | 8.75 / 8.52 | 7.29 / 7.55 |
| Unique | Random | 17.27 / 17.13 | 11.09 / 11.11 |
| Unique | Material | 17.73 / 17.49 | 11.11 / 11.12 |

[Old run 1](vrx-6c/traversal-before.csv), [old repeat](vrx-6c/traversal-before-2.csv), [new run 1](vrx-6c/after-probes/traversal-1.csv), [new repeat](vrx-6c/after-probes/traversal-2.csv). The old executable was retained and run again after the new probes. See [control and candidate tails](vrx-6c/probes.csv) and [final tails](vrx-6c/after-probes/percentiles.csv). Both geometries show the same original penalty for scattered reads over 8 MB of packets. The comparison isolates locality but cannot quantify cache misses or DRAM bandwidth. The [6A counter restriction](#hardware-counters) remains in effect.

### Validation experiments

Each linked variant ran the same four one-worker groups of the persistent `--controls` harness with compiler clocks enabled. Each row adds one change to the preceding retained variant. Each cell gives **validation ns per input / total median ms**. Total includes frame setup, matrix writes, synchronization and compilation. [Stage bounds](#compiler-timing-and-trust-boundaries) and independent CPU replay were checked on every trial. The raw files include all stage samples and memory counts.

| Variant | Identical | Unique | Four phases | Random materials |
|---|---:|---:|---:|---:|
| [6B sorted control](vrx-6c/sorted-control.csv) | 9.17 / 4.828 | 9.20 / 7.935 | 17.96 / 6.789 | 18.07 / 6.610 |
| [Before partition and sort](vrx-6c/presort.csv) | 10.42 / 4.802 | 10.40 / 7.911 | 10.43 / 5.859 | 10.44 / 5.767 |
| [Reuse matching geometry](vrx-6c/shared.csv) | 6.23 / 4.601 | 10.45 / 7.877 | 6.20 / 5.553 | 6.18 / 5.350 |
| [Bulk matrix coverage](vrx-6c/bulk.csv) | 4.22 / 4.377 | 8.94 / 7.778 | 4.20 / 5.330 | 4.22 / 5.128 |
| [Separate compact ranges, rejected](vrx-6c/compact-sidecar.csv) | 4.70 / 4.461 | 9.25 / 7.839 | 4.65 / 5.266 | 4.68 / 5.210 |
| [Descriptor and extent checks](vrx-6c/descriptor.csv) | 4.21 / 4.354 | 8.19 / 7.799 | 4.20 / 5.317 | 4.20 / 5.147 |
| [Direct packet writes](vrx-6c/direct.csv) | 4.21 / 4.028 | 7.68 / 7.192 | 3.76 / 4.875 | 4.21 / 4.881 |
| [Dense live identities](vrx-6c/live.csv) | 4.15 / 3.865 | 7.41 / 7.247 | 4.16 / 4.958 | 4.16 / 4.717 |

- **Keep pre-sort validation.** It reduced random-material serial time from 4.425 to 3.604 ms. On identical and unique input the old traversal was already regular and the isolated change cost about 1.2 ns per validation. Sequence uniqueness, boundary placement, side effects and stable ties still belong to phase ordering. Batch compatibility still uses the ordered intervals. Submission independently checks inherited bindings and generated tables.
- **Keep exact geometry reuse.** The [registry](../vendor/vrx/src/resources/registry.c) validates memory class and legal usage on registration. Its 16-byte resolved descriptor retains identity, size and usage. Binding checks use widened byte ends and products, and power-of-two index alignment after format validation. Frame slices also need useful producer coverage. One pointer per draw type on the stack reuses a complete geometry check only inside that sealed snapshot. Equality covers every field including both handles. Unique validation improved from 8.94 to 8.19 ns with the extent changes alone. The total difference there was within variability.
- **Keep the bulk check.** One aligned, contiguous useful storage range can serve every packet only after checking every slot's ownership byte. An eight-byte interval on the stack then bounds each declared matrix span, including unused trailing slots. Alignment, count, flags, device limit and permission to split remain per packet. Mixed or separated ranges still need exact lookups. The bulk scan can visit unreferenced slots in a large dense allocation. Its cost is in validation. No validation result survives recompilation.
- **Reject a second compact stream.** Writing offset and length into existing radix scratch took 800,000 B of stores per 100k indexed draws plus a second read pass. This needed no extra reservation. Validation rose in all four groups. Four-phase total moved down 0.064 ms while P99 rose from 5.677 to 5.751 ms. The other three medians worsened. Keep the range fields in T1.

### Recording in isolation

The [recording probe](../tests/vrx_recording.c) rotates four independent loops across persistent threads with compiler clocks off. Each loop has a fresh generation and a total of 100k inputs. Raw writes fill 80-byte records in test storage. The next two loops call the real registry pin operation with frame handles or with two persistent registrations. Both check the frame storage identity. Only the latter publishes a shared mask, with first use included in each trial. The full loop calls the indexed encoder on static geometry. Matrix initialization, checking packet fields and pins, compilation, checking all generated indices and cancellation are outside the timed loops. There are two clock reads per worker loop. Dispatch time includes the barriers.

Longest worker median in ns divided by 100,000, old → new, first runs. These are elapsed costs per input across the pool. The loops have different instruction and memory traffic, so subtracting their times cannot isolate the cost of one atomic operation.

| Workers | Raw writes | Frame handles | Static handles and pins | Full encoder | Final encoder P95 / P99 ns per input |
|---:|---:|---:|---:|---:|---:|
| 1 | 1.44 → 1.48 | 4.28 → 2.01 | 4.30 → 2.56 | 14.88 → 13.90 | 15.58 / 16.24 |
| 2 | 0.74 → 0.72 | 2.16 → 1.01 | 2.14 → 1.14 | 8.35 → 7.61 | 8.00 / 8.85 |
| 4 | 0.40 → 0.39 | 1.06 → 0.50 | 1.18 → 0.62 | 4.20 → 3.79 | 4.61 / 4.74 |
| 8 | 0.37 → 0.39 | 0.94 → 0.50 | 1.06 → 0.62 | 3.07 → 2.26 | 2.32 / 2.48 |

[Control](vrx-6c/record-before.csv), [control repeat](vrx-6c/record-before-2.csv), [direct writes](vrx-6c/record-direct.csv), [live table](vrx-6c/record-live.csv), [final](vrx-6c/after-probes/record-1.csv) and [final repeat](vrx-6c/after-probes/record-2.csv). The [summary checker](../tests/vrx_efficiency.py) verifies group completeness and timing bounds.

**Keep direct writes and the live table.** GCC copied the old 64-byte temporary through the stack across the pin call. The encoder now fills the reserved payload after validation. Direct writes alone reduced one-worker encoder time to 13.92 ns and the live table candidate measured 12.98 ns. The repeat control and final isolated encoder measured 13.28 and 13.47 ns, so the isolated single-worker gain varies. With matrix writes in the matched candidate series, identical recording fell from 21.49 to 18.64 to 17.48 ns. The inline standard result fell from 18.08 to 13.18 ns versus 14.00 in M4 and 17.97 in M5. This accounts for a substantial part of the observed regression without assigning all historical variation to one change.

The registry spends 256 B per registry on live handles, outside frame peaks, and removes the per-allocation release flag. Checking this table avoids pointer chasing without caching liveness across calls. Keep first-use pin publication. The small gap between frame and static loops does not justify delaying pinning. An application can release a buffer between successful recordings, before compilation sees any packets.

### Matched 6C results

[Before clocks on 1](vrx-6c/before/on-1.csv), [off 1](vrx-6c/before/off-1.csv), [on 2](vrx-6c/before/on-2.csv), [off 2](vrx-6c/before/off-2.csv) and [before percentiles](vrx-6c/before/percentiles.csv). [After on 1](vrx-6c/after/on-1.csv), [off 1](vrx-6c/after/off-1.csv), [on 2](vrx-6c/after/on-2.csv), [off 2](vrx-6c/after/off-2.csv) and [after percentiles](vrx-6c/after/percentiles.csv). All 15,352 persistent observations passed replay and matched counts and footprints by workload. The [paired checker](../tests/vrx_percentiles.py) checked all eight files together. The new partition timer covers one continuous interval including phase setup. Gathering ends before resolution. The outer intervals are unchanged.

First runs, old → new. Validation uses compiler clocks on. Recording including matrix writes, serial and total use clocks off. Stage columns give ns per input. Total is begin through compile in ms. The last column gives the second pair's total medians.

| 100k scene | Workers | Validate | Record | Serial | Total | Final P95 / P99 | Repeat total |
|---|---:|---:|---:|---:|---:|---:|---:|
| Sorted | 1 | 10.16 → 3.34 | 18.66 → 17.61 | 18.94 → 14.83 | 3.775 → 3.236 | 3.437 / 3.471 | 4.355 → 3.244 |
| Identical | 1 | 8.94 → 3.96 | 20.96 → 17.53 | 27.58 → 21.13 | 4.872 → 3.896 | 4.186 / 4.225 | 4.504 → 3.901 |
| Identical | 8 | 9.08 → 3.36 | 4.07 → 2.41 | 24.59 → 18.91 | 2.900 → 2.186 | 2.269 / 2.306 | 2.859 → 2.218 |
| Unique | 1 | 9.20 → 7.12 | 21.03 → 17.19 | 57.60 → 55.25 | 7.884 → 7.258 | 7.509 / 7.624 | 7.818 → 7.205 |
| Unique | 8 | 9.46 → 7.06 | 3.98 → 3.00 | 55.77 → 52.96 | 5.978 → 5.575 | 5.847 / 5.970 | 5.892 → 5.720 |
| Four phases | 1 | 17.96 → 3.34 | 21.28 → 17.39 | 46.47 → 32.13 | 6.800 → 4.943 | 5.179 / 5.201 | 6.778 → 4.984 |
| Four phases | 8 | 14.34 → 3.35 | 4.04 → 3.04 | 37.12 → 25.99 | 4.127 → 2.919 | 3.085 / 3.184 | 4.113 → 2.851 |
| Materials | 1 | 18.24 → 3.33 | 21.60 → 17.61 | 44.37 → 29.55 | 6.611 → 4.707 | 4.962 / 5.074 | 6.080 → 4.740 |
| Materials | 8 | 14.81 → 3.32 | 3.44 → 3.04 | 37.34 → 25.84 | 4.117 → 2.911 | 2.994 / 3.178 | 4.169 → 2.840 |

One-worker validation as a fraction of serial time in the first instrumented run fell from 40.9% to 12.4% on materials, 38.7% to 11.5% on phases and 33.9% to 18.9% on identical. Eight-worker recording speedup on identical was 7.29× and 5.82×. For phases it was 5.71× and 7.54×. The unique repeat at eight workers recorded slightly slower, 2.88 → 3.01 ns, despite the lower total. With clocks off, empty total was 220 → 210 ns and tiny was 6,953 → 6,963 ns with P99 rising from 7,754 to 10,079 ns. Tiny P99 fell on repeat. Dispatch still dominates one-draw timings.

Identical, unique, materials and phases retained [M5 command ratios](#draw-choice-and-representation) and respective peaks of 19,325,356 / 29,725,252 / 19,341,676 / 19,391,296 B. Each uses 80 B per indexed input and emits 1 / 100,000 / 256 / 1,024 draws with 192 / 68.00 / 28.64 / 28.42 T2 bytes per emitted draw. Each optimized frame still transfers all 8,000,000 useful bytes in one copy.

**Standard comparison.** Optimized CPU ns for the historical inline series. See [M1](vrx-baseline.csv), [M5](vrx-milestone-5.csv), [6B](vrx-6b/standard.csv), [fresh control](vrx-6c/unchanged-standard.csv), [control repeat](vrx-6c/unchanged-repeat.csv), [6C](vrx-6c/standard.csv) and [repeat](vrx-6c/standard-repeat.csv). Parallel rows include thread startup. M1 excludes backend begin, and its stage boundaries differ. See [measurement boundaries](#sources-and-measurement-boundaries). All 22 shared M1 rows retained draws, instances and useful payload. All 32 rows matched 6B including bindings, copies, transfer bytes and peaks.

| Workload | Workers | M1 | M5 | 6B | Fresh 6B | 6C | Repeat 6C |
|---|---:|---:|---:|---:|---:|---:|---:|
| empty | 1 | 160 | 632 | 631 | 501 | 762 | 632 |
| tiny | 1 | 350 | 872 | 871 | 701 | 852 | 832 |
| sorted | 1 | 3,228,142 | 3,644,221 | 3,700,787 | 3,685,608 | 2,642,685 | 2,717,185 |
| identical | 1 | 3,243,440 | 4,338,200 | 4,270,473 | 4,315,907 | 3,208,485 | 3,380,075 |
| identical | 2 | 4,533,866 | 3,776,840 | 3,577,776 | 3,671,271 | 2,921,568 | 2,855,594 |
| identical | 4 | 3,832,944 | 3,636,065 | 3,086,146 | 3,116,843 | 2,398,098 | 2,395,273 |
| unique | 1 | 7,354,486 | 7,606,117 | 7,444,885 | 7,273,191 | 6,581,687 | 6,616,192 |
| materials | 1 | 3,996,490 | 5,942,062 | 5,914,721 | 5,945,246 | 4,011,728 | 4,126,162 |
| transparent | 4 | 54,082 | 53,430 | 53,009 | 54,222 | 53,340 | 52,518 |
| painter | 4 | 52,849 | 52,578 | 56,025 | 54,572 | 53,270 | 57,798 |
| uploads | 1 | 27,691 | 67,697 | 48,801 | 49,142 | 51,797 | 54,041 |
| mixed_16MiB | 1 | — | 139,621 | 136,796 | 139,070 | 133,009 | 133,500 |
| fragmented | 1 | — | 109,535 | 91,551 | 90,069 | 90,840 | 95,418 |
| interleaved | 1 | — | 104,455 | 95,378 | 91,041 | 90,129 | 91,481 |
| pair_direct | 1 | — | 852 | 842 | 832 | 1,021 | 811 |
| pair | 1 | — | 842 | 822 | 812 | 1,002 | 792 |

Random materials remain slightly above M1 and the one-worker identical result straddles M1. Empty and one-draw frames still exceed M1. Both two-input cases were slower on the first run and faster on repeat. The persistent results provide stronger evidence for the large streams.

### Correctness and 6B upload checks

The expanded [range suite](../tests/vrx_stream.c) puts a valid geometry immediately before an invalid draw and reverses the pair in execution order. It also checks two worker arenas, adjacent allocations, exact ends, wrapping spans, insufficient instances and an untyped hole inside useful storage. [Lifetime tests](../tests/vrx_resources.c) release an indexed pin between recordings, verify that a failed pin does not retain another buffer and recompile the original draw before cancellation. Both old and new builds passed the expanded suites. Existing cases retain slot reuse through outstanding fences, stale generation and encoder rejection, usage and attachment errors, duplicate sequences, transparent and painter order, side effects, splits, rollback and corrupted T2 rejection while mapped.

For an additional differential check, we wrote the first measured trial's `list.buffer[0..head)` before cancellation in both builds of the standard harness. All 32 corresponding files compared byte for byte, including reference mode. The [hashes](vrx-6c/replay.sha256) describe this fixed process order and revision. The independent oracle also checked the expanded draws and replayed destinations on every trial.

On the GeForce RTX 5080, driver 620.73.04, SDL Vulkan, we repeated the [6B direct sweep](#fixed-64-kib-sweep) on the same budgets. [Before samples](vrx-6c/before-uploads/samples.csv), [before summary](vrx-6c/before-uploads/percentiles.csv), [after samples](vrx-6c/after-uploads/samples.csv) and [after summary](vrx-6c/after-uploads/percentiles.csv) include 6,060 frames per build. Every matched frame retained actual Vulkan region counts, byte totals and occupied memory. All download and gap sentinel checks passed. Run 1 medians in µs follow. CPU includes waits. GPU covers the command buffer. The stages overlap.

| Scene | Copies | CPU before → after | GPU before → after | Final GPU P95 / P99 |
|---|---:|---:|---:|---:|
| Contiguous | 1 | 66.16 → 66.26 | 5.312 → 5.344 | 5.376 / 5.376 |
| Alternating | 2 | 79.11 → 78.60 | 6.144 → 6.144 | 6.176 / 6.208 |
| Gapped | 8,192 | 7,589 → 7,474 | 7,619 → 7,467 | 7,511 / 7,525 |
| Mixed 4 | 3 | 835.26 → 836.43 | 106.37 → 106.53 | 115.81 / 120.03 |
| Mixed 64 | 3 | 839.38 → 850.97 | 106.02 → 106.91 | 115.87 / 121.44 |
| Mixed 1,024 | 3 | 892.56 → 877.30 | 106.21 → 106.40 | 120.10 / 120.67 |

Run 3 repeated at 5.344 µs contiguous and 6.144 µs alternating. The mixed 1,024 GPU median was 106.21 µs. Backend validation for that scene varied from 106.98 / 113.16 µs before to 115.87 / 111.78 µs after in the two probed runs. The [paced demo](vrx-6c/demo.csv) had 8,928 ns median GPU and 15.88 ms CPU over twelve frames, versus 8,960 ns / 16.32 ms in 6B and 10,048 ns / 15.19 ms in M1. The separate image comparison matched 480,000 pixels.

**Upload variability.** The short standard series showed slower contiguous CPU trials. In [ten matched pairs](vrx-6c/upload-repeat.csv) of standard binaries with alternating launch order, medians of the optimized medians were 48.63 → 48.91 µs. Mixed 16 MiB varied from 135.33 → 149.07 µs, with the change in the producer interval. We retained all trials for a second check using just the four optimized inline upload groups with 101 trials after one warm-up. [Old, new, new, old](vrx-6c/upload-inline.csv) gave 135.16 / 132.60 / 133.75 / 131.55 µs for mixed 16 MiB and 50.85 / 52.14 / 54.52 / 50.23 µs for contiguous. [Three reversed blocks pinned to CPU 2](vrx-6c/upload-affinity.csv) gave pooled contiguous medians of 51.55 → 52.46 µs. Per-run medians spanned 49.77–54.18 and 50.77–56.66 µs. Producer medians were 39.33 → 40.27 µs and compilation 12.02 → 12.05 µs. The small increase lies inside the run spread and preserves the 6B gain over 6A. The allocator and producer code are unchanged. Retain the [6G controls](../TODO.md#6g-real-gpu-performance-and-integration) for mixed, gapped and tight staging budgets.

## Milestone 6D gathering sorting and opaque binning

**Keep sequential validation, fuse phase counting into gathering, and reuse the gathered keys.** Dense IDs can be placed directly. Sparse IDs retain stable radix. On eligible shared geometry, the compiler can plan adjacent state runs without chasing every packet again. No public API, encoder, upload policy or order permission changed. See the [implemented pipeline](architecture.md#current-recording-and-ordering) and [reproduction commands](../vendor/vrx/README.md#ordering-experiments).

On 2026-12-14 we saved the [standard control](vrx-6d/unchanged-standard.csv), [traversal controls](vrx-6d/control-probes/percentiles.csv), [paired controls](vrx-6d/before/percentiles.csv) and standard T2 streams on clean `ce8cfe6` before editing the compiler. Ryzen 7 7800X3D, Linux x86-64, GCC 15.3.0 GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0. CPU tests use SDL doubles. Extended groups keep 101 samples after warm-up. Medians, P95 and P99 are independent ranks 51, 96 and 100.

### Matched 6D results

All 15,352 persistent observations passed independent replay and matched command counts, transfers and occupied peaks. [Before on 1](vrx-6d/before/on-1.csv), [off 1](vrx-6d/before/off-1.csv), [on 2](vrx-6d/before/on-2.csv), [off 2](vrx-6d/before/off-2.csv). [After on 1](vrx-6d/after/on-1.csv), [off 1](vrx-6d/after/off-1.csv), [on 2](vrx-6d/after/on-2.csv), [off 2](vrx-6d/after/off-2.csv) and [all final percentiles](vrx-6d/after/percentiles.csv). Workers record only. First-pair clocks-off medians for 100k inputs, with recording and serial compilation in ns per input and begin-through-compile totals in ms. The last column repeats both totals.

| Scene | Workers | Record before → after | Serial before → after | Total before → after | Final P95 / P99 | Repeat total |
|---|---:|---:|---:|---:|---:|---:|
| identical | 1 | 17.505 → 16.533 | 21.156 → 9.247 | 3.887 → 2.584 | 2.789 / 2.931 | 3.896 → 2.547 |
| identical | 8 | 3.057 → 3.041 | 19.489 → 8.636 | 2.273 → 1.184 | 1.272 / 1.345 | 2.185 → 1.147 |
| materials | 1 | 17.008 → 16.634 | 29.610 → 13.700 | 4.698 → 3.051 | 3.318 / 3.362 | 4.297 → 3.113 |
| materials | 8 | 3.088 → 2.504 | 25.876 → 12.239 | 2.919 → 1.527 | 1.621 / 1.712 | 2.882 → 1.557 |
| phases | 1 | 14.836 → 18.166 | 29.134 → 16.920 | 4.433 → 3.473 | 3.708 / 3.795 | 4.994 → 3.365 |
| phases | 8 | 3.093 → 3.030 | 26.194 → 12.971 | 2.947 → 1.610 | 1.670 / 1.711 | 2.954 → 1.621 |
| sorted | 1 | 14.531 → 16.672 | 12.952 → 8.716 | 2.762 → 2.552 | 2.693 / 2.788 | 3.247 → 2.404 |
| unique | 1 | 16.878 → 17.208 | 55.760 → 47.547 | 7.267 → 6.475 | 6.847 / 6.993 | 7.287 → 6.428 |
| unique | 8 | 3.017 → 3.015 | 54.029 → 47.103 | 5.711 → 5.013 | 5.262 / 5.613 | 5.769 → 4.865 |

Indexed T1 stays at 80 B. Identical, materials, phases and unique emit 1, 256, 1,024 and 100,000 draws respectively, at 192, 28.64, 28.42 and 68.00 T2 B per emitted draw. Each transfers 8 MB in one optimized copy. Peaks stay at 19,325,356 / 19,341,676 / 19,391,296 / 29,725,252 B. Eight-worker identical recording speedup was 5.44× and 6.74× after the change. Recording code did not change. At eight workers the first instrumented four-phase medians in µs changed from 182 to 152 gathering, 164 to 88 partitioning, 900 to 245 ordering, 588 to 43 batching and 408 to 410 instance gathering. Gathering now includes the phase histogram and layout reduction. Partitioning includes prefix calculation, any scatter and phase setup.

**Validation locality.** The [unchanged fixed-packet test](#fixed-packet-traversal) gave shared sequential 3.40 / 3.38 → 3.38 / 3.40 ns per draw and unique 7.73 / 7.27 → 7.36 / 7.58. See [before 1](vrx-6d/control-probes/traversal-1.csv), [before 2](vrx-6d/control-probes/traversal-2.csv), [after 1](vrx-6d/after-probes/traversal-1.csv), [after 2](vrx-6d/after-probes/traversal-2.csv) and [probe tails](vrx-6d/after-probes/percentiles.csv). In unpinned one-worker phases, validation rose from 3.35 / 3.37 to 4.17 / 4.19 ns, outside that pair’s spread. At eight workers it stayed near 3.37. [CPU 2, old/new/new/old](vrx-6d/affinity.csv) repeated the one-worker controls at 3.47 / 3.38 / 3.41 / 3.45 ns for phases and 3.44 / 3.38 / 3.38 / 3.41 for materials. The unpinned increase did not reproduce with fixed placement. There is no cache-counter attribution.

### Independent ordering experiments

The [matrix](../tests/vrx_ordering.c) fills four arenas with 100,000 single-instance logical-ID packets. One or four phases vary independently of constant or hashed state (four pipelines × 64 materials), per-phase rank or rank × 20,011 + 19, and contiguous, striped or shuffled worker assignments. Striped spans are locally ascending. Churn replaces 10% and moves another 10% between states each frame, using eight geometries. An independent comparison sort defines expected phase, state and sequence. Each group checks reference once and warms one optimized call. Every trial checks expanded T2 draws, geometry, logical IDs and matrix indices outside the complete compile call. The [first control](vrx-6d/matrix-before.csv) and [final](vrx-6d/matrix-after.csv) used CPU replay. The reversed [final repeat](vrx-6d/matrix-repeat-after.csv) and [control repeat](vrx-6d/matrix-repeat-before.csv) also validated T2 against a four-entry SDL pipeline table. [Checked percentiles](vrx-6d/ordering.csv) cover 34,441 observations including the experiments below. [Summary checker](../tests/vrx_ordering.py).

For the temporary kernels the common [radix control](vrx-6d/experiments/radix.csv) uses the known single interval per phase, zero depth and no effects. Its sequence timer includes order detection, ordering and uniqueness. Bin metadata timing covers classification through scatter. Both are nested in sort. All costs below are µs including initialization and downstream work. Extra bytes are occupied experimental storage over the matching VRX peak. Fixed stack counters are excluded unless explicitly charged. These restricted kernels were removed after comparison.

| Four phases, dense random state, shuffled | Gather | Partition | Validate | Sequence | Serial | P95 / P99 | Extra B |
|---|---:|---:|---:|---:|---:|---:|---:|
| [radix](vrx-6d/experiments/radix.csv) | 180 | 204 | 337 | 458 | 2,861 | 3,149 / 3,350 | 0 |
| [fused](vrx-6d/experiments/fused.csv) | 210 | 127 | 338 | 458 | 2,797 | 2,953 / 2,968 | 0 |
| [prefix](vrx-6d/experiments/prefix.csv) | 176 | 123 | 336 | 451 | 2,744 | 2,804 / 2,979 | 64 |
| [direct](vrx-6d/experiments/direct.csv) | 171 | 0 | 506 | 457 | 2,784 | 2,854 / 2,883 | 64 |

The [fused histogram](vrx-6d/experiments/fused.csv) counts in the original walk and scatters after validation. The [worker prefix](vrx-6d/experiments/prefix.csv) builds 16 counts, converts them to phase-major worker starts and writes from gathered references. [Direct placement](vrx-6d/experiments/direct.csv) counts packet headers first, then validates in arena order while writing directly to final phase ranges. Its scatter is charged to validation. For ordered random state direct placement took 2,397 µs against 2,514 µs separate. The final global histogram and prefix need no worker × phase allocation and skip scatter for grouped phases. With the retained layout classification, shuffled gather and partition medians were 151 and 126 µs, below the worker-prefix pair’s combined cost.

| One phase, random state | Dense ordered serial | Dense striped serial | Dense shuffled sequence | Dense shuffled serial | Sparse striped serial | Sparse shuffled serial |
|---|---:|---:|---:|---:|---:|---:|
| [radix](vrx-6d/experiments/radix.csv) | 2,158 | 2,735 | 572 | 2,726 | 2,665 | 2,735 |
| [early](vrx-6d/experiments/early.csv) | 2,111 | 2,687 | 563 | 2,610 | 2,583 | 2,651 |
| [detect](vrx-6d/experiments/detect.csv) | 2,081 | 2,706 | 563 | 2,717 | 2,621 | 2,703 |
| [dense](vrx-6d/experiments/dense.csv) | 2,115 | 2,233 | 159 | 2,312 | 2,682 | 2,762 |
| [merge](vrx-6d/experiments/merge.csv) | — | 2,337 | 613 | 2,774 | 2,327 | 2,774 |
| [compact](vrx-6d/experiments/compact.csv) | 2,748 | 2,746 | 619 | 2,768 | 2,659 | 2,761 |
| [histogram](vrx-6d/experiments/histogram.csv) | 2,287 | 2,740 | 598 | 2,731 | 2,592 | 2,685 |

- Early state keys in the high word avoid scattered key construction. Detecting zero state and strictly ascending IDs during gathering cost 203 versus 179 µs on mixed ordered input. Constant dense ordered serial fell from 1,233 to 1,056 µs. Mixed shuffled changed only from 2,726 to 2,717. Keep early keys and detect varying state bits and strict increase together in the phase scan, covering arbitrary constant state.
- Dense placement includes clearing scratch and rejecting occupied slots. Removing shared low bits also handles interleaved strides without allocating by maximum ID. The final phase can exchange spans after placement or an odd radix pass. Only sorted subintervals need copy-back. Sparse radix rejects adjacent duplicates. Neither path uses state as part of identity.
- Pairwise merging four checked, equal ascending spans helped sparse striped input. It cost about 42 µs extra on shuffled random input and lost to direct placement on dense stripes. General worker/phase runs would also need boundaries. Keep the sparse radix path. Compact 8-byte sequence/index pairs needed reconstruction into another 1.6 MB of references. Four simultaneous byte histograms used 4 KiB of stack versus 1 KiB and paid for constant digits on ordered inputs. Reject both.

### Opaque bins and batch preparation

One phase, shuffled dense random state, µs. Last column uses the sparse changing population. All trials include the ordinary compiler through emission. Geometry is fixed per state in these fixtures so binning preserves logical ties. A geometry tie-breaker in general opaque work would violate the declared order.

| Strategy | Metadata | Batch | Instances | Serial | P95 / P99 | Extra B | Churn serial |
|---|---:|---:|---:|---:|---:|---:|---:|
| [radix](vrx-6d/experiments/radix.csv) | — | 701 | 436 | 2,726 | 2,776 / 2,807 | 0 | 3,132 |
| [count](vrx-6d/experiments/count.csv) | 961 | 697 | 435 | 3,251 | 3,318 / 3,333 | 133,120 | 3,684 |
| [hash](vrx-6d/experiments/hash.csv) | 1,345 | 699 | 434 | 3,635 | 3,699 / 3,719 | 133,120 | 4,107 |
| [persistent](vrx-6d/experiments/persistent.csv) | 1,217 | 702 | 435 | 3,546 | 3,671 / 3,698 | 2,533,120 | 3,983 |
| [ids](vrx-6d/experiments/ids.csv) | 1,065 | 696 | 434 | 3,357 | 3,519 / 3,570 | 133,120 | 3,840 |
| [combined](vrx-6d/experiments/combined.csv) | 1,056 | 3 | 436 | 2,594 | 2,694 / 2,717 | 133,120 | 2,987 |

Counting used a bounded pipeline/material/mesh table with full geometry checks. Hashing used linear probing and sorted live bins. Persistent counts kept synthetic object membership, changed counts on moves and swept stale members each epoch. Object identity used the matrix slot and replacement population. VRX provides no persistent identity in sequence IDs. The dense-ID kernel cleared the map, assigned IDs on first use, wrote them in existing scratch, resolved them and sorted active bins every frame. All rebuilt stable membership in logical order. Reject the extra maps and invalidation. Even the bounded fixture needs 2,048 slots plus active pointers. Four persistent phases charged 10,126,336 extra bytes.

Combined classification checked single-instance compatibility while counting and used bin ends to prepare batches. It cut the separate batch stage to 3 µs but still cost 2,594 µs overall. Instead reuse the original geometry proof and adjacent upper words. The [first integrated sort](vrx-6d/experiments/first.csv) took 2,168 µs. [Classifying inside validation](vrx-6d/experiments/shared.csv) took 1,509 µs but raised validation from 341 to 378 µs. [Moving layout reduction to gathering](vrx-6d/experiments/layout.csv) brought validation back to 334 µs. The final compiler checks the complete frame for single-instance batchable indexed inputs with identical flags, one exact geometry, zero depth and no effects or cuts. Other frames keep general packet checks. Both paths enforce the instance limit per phase.

Execution locality still matters. For constant dense state in one phase, ordered versus shuffled packet access cost 298 versus 693 µs batching and 186 versus 433 gathering instances in 6C. Final batching took 40 versus 40 and instances 182 versus 434. Random-state dense shuffled serial fell from 2,761 to 1,367 µs and four phases from 2,901 to 1,528. The latter P99 was 2,352 µs. Churn used the general path at 3,252 → 2,858 µs. The unique persistent one-worker batch stage rose 402 → 436 µs, while complete serial time fell by over 800 µs.

### Depth buckets and GPU checks

The [depth test](../tests/vrx_overdraw.c) uses a test-only D32 target, less-than depth writes and 64 distinct opaque layers over each of 64 tiles. One opaque phase competes with eight near-to-far phases, each retaining state-first order. Clustered materials change every four layers, cycling materials every layer. The [Vulkan probe](../tests/vrx_gpu_time.c) counts precise depth-passing samples. Divide by 156,160 covered pixels from readback. This measures successful samples per visible pixel. Shader invocations were not counted. Reference, optimized and last-frame images matched all 480,000 pixels. RTX 5080, driver 620.73.04, SDL Vulkan. [808 measured frames](vrx-6d/overdraw/samples.csv), [two runs and tails](vrx-6d/overdraw/percentiles.csv), 101 per group after two checks and three warm-ups. Times in µs. CPU includes submission and waits. GPU timestamps include uploads and queries and can overlap CPU.

| Material order | Policy | Draws | Passed | Layers | Compile | CPU | GPU | GPU P95 / P99 | GPU repeat |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Clustered | State | 8 | 1,249,280 | 8 | 59.29 | 160.25 | 32.54 | 42.78 / 43.26 | 32.90 |
| Clustered | Buckets | 16 | 312,320 | 2 | 64.29 | 166.05 | 33.79 | 43.07 / 44.32 | 34.24 |
| Cycling | State | 8 | 1,249,280 | 8 | 59.99 | 162.14 | 33.02 | 42.27 / 43.30 | 33.73 |
| Cycling | Buckets | 64 | 1,249,280 | 8 | 67.23 | 173.03 | 34.50 | 43.23 / 44.45 | 34.69 |

Keep state-first ordering. Fewer passing samples did not repay the additional draws with these shaders. Results are specific to this workload and device. The [6B regression sweep](vrx-6d/uploads/samples.csv) matched all 6,060 6C frames on counts, bytes and peaks, including untouched gaps. [Run 1](vrx-6d/uploads/percentiles.csv) retained 1 / 2 / 8,192 copies at 5.312 / 6.144 / 7,483 µs for contiguous / alternating / gapped writes. Mixed 1,024 retained three copies at 106.08 µs. [Twelve paced frames](vrx-6d/demo.csv) measured 9,040 ns GPU and 16.29 ms CPU versus 8,928 ns / 15.88 ms in 6C and 10,048 ns / 15.19 ms in M1.

### Standard 6D comparison

Optimized begin-through-compile ns including worker startup. [M1](vrx-baseline.csv) predates backend begin and split timings. All 22 shared rows retain logical results. All 32 [6C](vrx-6c/standard.csv), [fresh](vrx-6d/unchanged-standard.csv), [final](vrx-6d/standard.csv) and [repeat](vrx-6d/standard-repeat.csv) rows match on commands, bytes and peaks. The first measured T2 streams compared byte for byte in both modes with the saved control. [SHA-256 manifest](vrx-6d/replay.sha256). Expanded tests cover dense and sparse cross-worker duplicates, high bits, repeated IDs in different phases, changed geometry, layouts and permissions, limits, rollback, moving boundaries, effects, depth and painter order.

| Scene, workers | M1 | 6C | Fresh | Final | Repeat |
|---|---:|---:|---:|---:|---:|
| empty 1 | 160 | 762 | 511 | 632 | 642 |
| tiny 1 | 350 | 852 | 671 | 832 | 842 |
| sorted 1 | 3,228,142 | 2,642,685 | 2,741,791 | 2,197,002 | 2,204,526 |
| identical 1 | 3,243,440 | 3,208,485 | 3,331,204 | 2,267,754 | 2,312,899 |
| identical 2 | 4,533,866 | 2,921,568 | 2,820,880 | 1,808,044 | 1,764,342 |
| identical 4 | 3,832,944 | 2,398,098 | 2,416,522 | 1,388,127 | 1,370,575 |
| unique 1 | 7,354,486 | 6,581,687 | 6,649,073 | 5,915,901 | 5,892,257 |
| materials 1 | 3,996,490 | 4,011,728 | 4,161,298 | 2,671,920 | 2,643,617 |
| transparent 4 | 54,082 | 53,340 | 54,091 | 53,099 | 69,821 |
| painter 4 | 52,849 | 53,270 | 52,388 | 51,737 | 51,166 |
| uploads 1 | 27,691 | 51,797 | 49,392 | 53,961 | 72,265 |
| mixed_16MiB 1 | — | 133,009 | 136,506 | 177,151 | 141,545 |
| fragmented 1 | — | 90,840 | 91,922 | 89,919 | 95,389 |
| interleaved 1 | — | 90,129 | 91,301 | 89,628 | 92,193 |
| pair_direct 1 | — | 1,021 | 812 | 731 | 741 |
| pair 1 | — | 1,002 | 792 | 711 | 721 |

The five-trial upload and tiny-frame results varied. [101 inline samples per group on CPU 2](vrx-6d/inline.csv) in old/new/new/old order measured contiguous 53.38 / 50.00 / 51.21 / 51.03 µs and mixed 16 MiB 145.45 / 134.00 / 133.46 / 132.36 µs. The short-series upload increase did not persist. Empty and one-draw costs still exceed M1. Retain the [integrated regression controls](../TODO.md#6g-real-gpu-performance-and-integration).

## Milestone 6E parallel phase compilation

**Keep parallel validation in arena order, independent phase jobs and disjoint instance writes.** Use the [caller’s synchronous executor](../vendor/vrx/README.md#parallel-compilation) when a persistent pool is available. The [existing serial call](../vendor/vrx/include/vrx/vrx_frame.h) stays inline. No producer, registry, allocator, copy or emission policy changed. Single phases can split validation and table generation. A single phase still owns its order and batch decisions. See the [implemented pipeline](architecture.md#current-recording-and-ordering).

On 2026-12-15 we captured the [unchanged standard series](vrx-6e/unchanged-standard.csv), [paired controls](vrx-6e/before/percentiles.csv), [traversal and recording probes](vrx-6e/before-probes/percentiles.csv) and [32 T2 hashes](vrx-6e/replay.sha256) on clean `23f646e` before implementation. Linux x86-64, Ryzen 7 7800X3D, eight cores and 16 hardware threads, GCC 15.3.0 GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0 doubles. OS scheduling unless noted. [Runner commands](../vendor/vrx/README.md#parallel-experiments). All extended groups keep 101 samples after warm-up. Independent median, P95 and P99 use ranks 51, 96 and 100.

### Matched 6E results

[Fresh 6D](vrx-6e/before/percentiles.csv), [6E inline](vrx-6e/serial/percentiles.csv) and [6E pool](vrx-6e/after/percentiles.csv) used the same [persistent workloads](#persistent-compiler-workloads). Both new builds use the same test executor for recording. Only the pool build also reuses it for compilation. Startup is separate. All 23,028 observations passed the independent replay oracle and agreed on counts and occupied footprints across builds. The [paired checker](../tests/vrx_percentiles.py) checked all twelve files together.

| Build | On 1 | Off 1 | On 2 | Off 2 |
|---|---|---|---|---|
| 6D | [on](vrx-6e/before/on-1.csv) | [off](vrx-6e/before/off-1.csv) | [on](vrx-6e/before/on-2.csv) | [off](vrx-6e/before/off-2.csv) |
| Inline | [on](vrx-6e/serial/on-1.csv) | [off](vrx-6e/serial/off-1.csv) | [on](vrx-6e/serial/on-2.csv) | [off](vrx-6e/serial/off-2.csv) |
| Pool | [on](vrx-6e/after/on-1.csv) | [off](vrx-6e/after/off-1.csv) | [on](vrx-6e/after/on-2.csv) | [off](vrx-6e/after/off-2.csv) |

Clocks off, 100k inputs. The historical `serial_ns` field times the entire compile call, now including any jobs. Total spans begin through compile. Record and compile rates are pool elapsed ns per input. Other columns are µs, first run except the repeat. One worker always compiles inline under the public policy.

| Scene | Workers | Record | Compile | 6D compile | Inline compile | Pool compile | 6D total | Pool total median / P95 / P99 | Repeat compile 6D → pool |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| identical | 1 | 15.73 | 8.54 | 826 | 881 | 854 | 2,321 | 2,419 / 2,855 / 3,268 | 948 → 908 |
| identical | 2 | 7.15 | 6.28 | 843 | 865 | 628 | 1,681 | 1,359 / 1,561 / 1,718 | 838 → 643 |
| identical | 4 | 4.14 | 5.03 | 870 | 857 | 503 | 1,343 | 944 / 1,213 / 1,292 | 864 → 499 |
| identical | 8 | 3.2 | 5.21 | 870 | 851 | 521 | 1,142 | 860 / 983 / 1,133 | 864 → 523 |
| materials | 1 | 15.97 | 13.17 | 1,364 | 1,329 | 1,317 | 3,078 | 2,937 / 3,120 / 3,193 | 1,263 → 1,326 |
| materials | 2 | 7.26 | 8.78 | 1,232 | 1,218 | 878 | 2,178 | 1,662 / 1,870 / 1,975 | 1,234 → 882 |
| materials | 4 | 4.47 | 7.51 | 1,238 | 1,235 | 751 | 1,718 | 1,207 / 1,557 / 1,595 | 1,243 → 735 |
| materials | 8 | 3.24 | 7.03 | 1,235 | 1,219 | 703 | 1,565 | 1,042 / 1,143 / 1,333 | 1,228 → 707 |
| phases | 1 | 16.16 | 15.86 | 1,426 | 1,586 | 1,586 | 2,959 | 3,203 / 3,503 / 3,732 | 1,604 → 1,450 |
| phases | 2 | 7.25 | 9.32 | 1,402 | 1,378 | 932 | 2,371 | 1,690 / 1,854 / 2,181 | 1,401 → 945 |
| phases | 4 | 4.52 | 6.41 | 1,328 | 1,330 | 641 | 1,817 | 1,114 / 1,507 / 1,597 | 1,328 → 612 |
| phases | 8 | 3.36 | 6.63 | 1,301 | 1,285 | 663 | 1,623 | 1,012 / 1,100 / 1,191 | 1,300 → 601 |
| unique | 1 | 13.59 | 46.87 | 4,635 | 4,615 | 4,687 | 6,335 | 6,084 / 6,421 / 6,537 | 4,717 → 4,689 |
| unique | 2 | 8.7 | 41.59 | 4,663 | 4,576 | 4,159 | 5,596 | 5,051 / 5,451 / 5,928 | 4,677 → 4,212 |
| unique | 4 | 4.48 | 39.31 | 4,685 | 4,647 | 3,931 | 5,173 | 4,395 / 4,867 / 4,888 | 4,704 → 4,009 |
| unique | 8 | 3.59 | 39.25 | 4,714 | 4,669 | 3,925 | 5,029 | 4,293 / 4,484 / 4,687 | 4,762 → 3,979 |
| sorted | 1 | 13.81 | 7.52 | 765 | 783 | 752 | 2,286 | 2,150 / 2,207 / 2,293 | 841 → 749 |

Eight-worker four-phase compilation fell 49% and 54% across runs. Single-phase materials fell 43% and 42%. The one-worker four-phase difference changed sign on repeat. Recording speedups at eight workers were 4.91× / 4.88× identical and 4.81× / 4.14× phases. At 100k, identical, materials, phases and unique retain 80 B T1 per input, 1 / 256 / 1,024 / 100,000 draws, 192 / 28.64 / 28.42 / 68.00 T2 B per emitted draw, one 8 MB transfer and peaks of 19,325,356 / 19,341,676 / 19,391,296 / 29,725,252 B. Empty and one-draw calls stay inline. Empty total medians were 210 / 220 ns before and 210 / 280 ns with the executor. Tiny totals were 7.68 / 7.57 → 6.11 / 7.55 µs including producer dispatch.

### Parallel measurement method

The [compile-only matrix](../tests/vrx_parallel.c) records four contiguous arenas once in descending sequence. IDs select 256 deterministic materials or one constant state. Balanced scenes interleave phases by ID. Skew puts 92,500 packets in phase zero and 2,500 in each remaining phase. The unique fixture varies the vertex slice per packet. Each strategy rotates into the first timing position and rotates job indices across persistent pthreads. Reference and serial warm-ups check an independent comparison sort, expanded logical IDs, geometry, material, interval membership and backend validation. Every measured call poisons generated storage beforehand and compares T2 and the full staging image with serial output afterward. The outer `cpu_ns` here covers **compilation only**, including selection, dispatch and ordered assembly. It excludes pool creation, recording, poisoning and comparisons.

[First summary](vrx-6e/jobs/percentiles.csv) and [repeat](vrx-6e/repeat/percentiles.csv) cover 130,896 final observations. The [checker](../tests/vrx_parallel.py) checks sample IDs, timing bounds and matching outputs and footprints, including across experimental builds. Some host integration checks overlapped the first matrix. The tables below use the repeat for stage attribution. Both runs are retained. The first four-worker unique P99 rose to 15.14 ms versus 9.29 ms inline. On repeat it was 4.51 versus 5.65 ms. The outlier did not reproduce. The tails depend on host scheduling.

| Inputs | First raw | Repeat raw, gzip |
|---|---|---|
| Localized incompatibility and cuts | [mix](vrx-6e/jobs/mix.csv) | [mix](vrx-6e/repeat/mix.csv.gz) |
| Dispersed incompatibility | [spread](vrx-6e/jobs/spread.csv) | [spread](vrx-6e/repeat/spread.csv.gz) |
| Stage isolation and scaling | [scale](vrx-6e/jobs/scale.csv) | [scale](vrx-6e/repeat/scale.csv.gz) |
| Work and dispatch sweep | [sweep](vrx-6e/jobs/sweep.csv) | [sweep](vrx-6e/repeat/sweep.csv.gz) |

### Compatibility by frame, phase and interval

One mesh change invalidated the old global proof and forced comparisons for every otherwise compatible run. Compare 100,000 inputs at fixed packet count. **Mix** assigns a second mesh to the first K packets in phase-major logical order, **separate** moves just one packet to a fifth phase, and **cuts** subdivides each original phase into four 6,250-packet intervals. **Spread** permutes ranks by multiplication by 7,919 modulo 25,000 and distributes exactly K changes across phases. K of 1,000 / 5,000 / 10,000 / 50,000 means 1 / 5 / 10 / 50%.

Serial compiler medians in µs including all proof costs. The three experimental columns use the original frame test, a second phase scan for uncut frames, then a scan per logical interval for cut frames. [Frame](vrx-6e/experiments/frame.csv.gz), [phase](vrx-6e/experiments/phase.csv.gz), [interval](vrx-6e/experiments/interval.csv.gz), [spread frame](vrx-6e/experiments/spread-frame.csv.gz), [spread phase](vrx-6e/experiments/spread-phase.csv.gz), [spread interval](vrx-6e/experiments/spread-interval.csv.gz), [experiment percentiles](vrx-6e/experiments/percentiles.csv). Final validation includes geometry reuse. Ordering includes local classification, and batch includes all general comparisons. The last column gives total compile with four workers.

| Pattern | K | Draws | Frame | Phase | Interval | Final validate | Order | Batch | Inline | Pool median / P95 / P99 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| mix | 0 | 1024 | 1,444 | 1,428 | 1,444 | 346 | 248 | 41 | 1,441 | 775 / 1,071 / 1,082 |
| mix | 1 | 1025 | 2,130 | 1,961 | 1,973 | 346 | 576 | 199 | 1,951 | 1,067 / 1,389 / 1,432 |
| mix | 1,000 | 1280 | 2,038 | 1,907 | 1,927 | 347 | 566 | 197 | 1,938 | 1,075 / 1,327 / 1,419 |
| mix | 5,000 | 1280 | 2,056 | 1,959 | 1,934 | 374 | 550 | 197 | 1,945 | 1,107 / 1,307 / 1,352 |
| mix | 10,000 | 1280 | 2,098 | 1,994 | 1,994 | 424 | 568 | 197 | 2,024 | 1,129 / 1,385 / 1,510 |
| mix | 50,000 | 1024 | 2,204 | 2,060 | 2,041 | 547 | 650 | 40 | 2,055 | 937 / 1,327 / 1,370 |
| separate | 1 | 1025 | 2,018 | 1,842 | 1,844 | 341 | 646 | 40 | 1,854 | 881 / 1,244 / 1,256 |
| cuts | 0 | 4096 | 2,304 | 2,358 | 2,051 | 341 | 345 | 49 | 1,645 | 890 / 1,170 / 1,251 |
| cuts | 1 | 4097 | 2,314 | 2,349 | 2,068 | 340 | 712 | 89 | 2,042 | 1,044 / 1,380 / 1,403 |
| cuts | 1,000 | 4352 | 2,326 | 2,369 | 2,096 | 353 | 711 | 90 | 2,075 | 1,075 / 1,386 / 1,471 |
| cuts | 5,000 | 4352 | 2,351 | 2,433 | 2,134 | 379 | 733 | 90 | 2,108 | 1,103 / 1,439 / 1,506 |
| cuts | 10,000 | 4352 | 2,401 | 2,451 | 2,175 | 427 | 730 | 91 | 2,161 | 1,114 / 1,409 / 1,468 |
| cuts | 50,000 | 4096 | 2,506 | 2,563 | 2,259 | 538 | 738 | 50 | 2,231 | 1,065 / 1,476 / 1,529 |
| spread | 0 | 1024 | 1,443 | 1,438 | 1,427 | 341 | 249 | 41 | 1,453 | 768 / 1,024 / 1,056 |
| spread | 1 | 1025 | 2,135 | 1,977 | 1,968 | 353 | 575 | 197 | 1,944 | 1,058 / 1,318 / 1,394 |
| spread | 1,000 | 3001 | 2,211 | 2,263 | 2,244 | 344 | 252 | 674 | 2,158 | 1,007 / 1,299 / 1,392 |
| spread | 5,000 | 9789 | 2,316 | 2,328 | 2,464 | 360 | 254 | 640 | 2,309 | 1,239 / 1,566 / 1,696 |
| spread | 10,000 | 17971 | 2,525 | 2,573 | 2,688 | 378 | 256 | 654 | 2,544 | 1,431 / 1,771 / 1,822 |
| spread | 50,000 | 66010 | 3,774 | 3,885 | 3,879 | 440 | 261 | 655 | 3,793 | 2,613 / 3,023 / 3,042 |

**Keep a global proof first and recheck only where it can recover a run.** With one changed packet, three unaffected phases retain 768 state runs. In the cut case 15 unaffected intervals retain 3,840. A separate incompatible phase preserves all 1,024. The frame-only mix batch scan rose from 45 to 707 µs with one change. The final scan costs 199 µs there, but ordering rises from 248 to 576 µs. A late mismatch can still cost nearly a full proof. The homogeneous case avoids that second pass. Keep exact comparisons, including both slice lengths and generations, layout, permissions and count. A failed proof leaves general batching intact.

Reject storing end markers in every reference. After sorting, only one descriptor per interval is needed in the existing inactive span. With a global proof, an explicit cut can keep state comparisons inside each interval. Effects occupy isolated intervals. This reduced the homogeneous cut total from 2,304 to 1,645 µs. At 50% localized changes, two entire phases use each mesh and all four remain uniform. Dispersing the same share breaks runs throughout the schedule. The resulting 66,010 draws still need 3,793 µs inline and 2,613 µs with four workers. Local proof cannot recreate adjacency.

### Validation locality and phase scaling

[Contiguous slices](vrx-6e/experiments/scale.csv.gz) versus [phase validation](vrx-6e/experiments/phasevalidate.csv.gz), same preliminary compiler with only validation dispatched on four workers. The alternative partitioned first and validated each phase in stable, unsorted order. Both compute bulk coverage once. Times in µs include dispatch. Loop is the longest timed worker validation loop. When there is only one phase, phase validation stays inline.

| 100k | Serial arena / phase | Parallel arena / phase | Loop arena / phase | Compile arena / phase |
|---|---:|---:|---:|---:|
| One random | 333 / 338 | 116 / 337 | 103 / inline | 1,003 / 1,228 |
| Balanced random | 333 / 465 | 116 / 157 | 103 / 146 | 1,253 / 1,285 |
| Skewed random | 337 / 350 | 119 / 400 | 105 / 387 | 1,590 / 1,872 |
| Balanced unique | 734 / 755 | 217 / 221 | 203 / 206 | 4,686 / 4,563 |

**Reject phase-based validation.** Balanced phase traversal lost locality and skew left workers idle. At balanced random, launch and join were 5.3 and 5.2 µs for arena slices versus 5.3 and 4.9 µs by phase. The unique total favored the phase experiment in this run despite slightly slower validation. Only contiguous slices also split a single large phase. The coordinator checks the first geometry of each uniform slice against the others, so different meshes cannot pass a frame proof just because each arena is uniform.

The [6C fixed-packet probe](#fixed-packet-traversal) includes coverage preparation in both builds. Shared sequential validation measured 3.35 / 3.38 → 3.54 / 3.48 ns per draw, material order 6.91 / 6.92 → 6.72 / 6.76. Unique sequential measured 7.81 / 7.83 → 7.48 / 7.73. [Before](vrx-6e/before-probes/percentiles.csv), [after](vrx-6e/after-probes/percentiles.csv), [eight runs pinned to CPU 2](vrx-6e/pinned/percentiles.csv). Raw trials are adjacent to the summaries in the [before](vrx-6e/before-probes/), [after](vrx-6e/after-probes/) and [pinned](vrx-6e/pinned/) directories. Pinned shared medians ranged 3.53–3.68 old and 3.60–3.73 new. There is a small possible serial cost from the changed validation interface. The sequential locality advantage persists. The ordinary inline materials validator measured 3.35 / 3.34 versus 4.18 / 3.36 before. No cache counter attribution.

**Stage isolation.** With four workers on four balanced phases, inline took 1,459 µs. Dispatching only validation, ordering, batch planning or instance writes took 1,241 / 1,296 / 1,459 / 1,172 µs respectively. On unique geometry the same sequence was 5,061 inline and 4,529 / 4,873 / 4,632 / 4,714. Avoid repeated writes to neighboring phase headers. [Direct updates](vrx-6e/experiments/local-scale.csv.gz) versus [local counters](vrx-6e/experiments/private.csv.gz) reduced four-worker unique batch time from 582 to 225 µs and total from 4,028 to 3,659. Local copies publish even on failure to preserve ownership after vector growth.

The table reports 100k inputs in µs with the retained policy. Phase jobs stripe whole phases. Validation and instance jobs divide contiguous packet ranges. One worker is inline. Dispatch measures coordinator release to first worker start. Join measures last worker finish to coordinator return from the barrier. Imbalance sums longest minus shortest active job durations per stage. These diagnostics are nested in stage times and do not account for every scheduling delay. Do not add them to the total. Allocation is the ordered table assignment interval. Copy planning and serial emission are included in totals and detailed in the raw files.

| Scene | Phases | Workers | Calls | Validate | Order | Batch | Allocate | Instances | Dispatch | Join | Imbalance | Median / P95 / P99 | First median |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| constant | 1 | 1 | 0 | 336.3 | 129.5 | 30.5 | 0.1 | 173.5 | 0.0 | 0.0 | 0.0 | 800 / 831 / 871 | 822 |
| constant | 1 | 2 | 2 | 220.3 | 133.3 | 30.6 | 0.1 | 109.9 | 10.8 | 11.3 | 50.8 | 626 / 692 / 757 | 625 |
| constant | 1 | 4 | 2 | 116.5 | 141.5 | 30.9 | 0.1 | 60.8 | 10.4 | 9.6 | 23.1 | 485 / 596 / 636 | 485 |
| constant | 1 | 8 | 2 | 116.3 | 146.6 | 30.6 | 0.1 | 58.7 | 11.0 | 10.1 | 72.9 | 485 / 552 / 606 | 485 |
| random | 1 | 1 | 0 | 340.4 | 254.6 | 34.2 | 1.7 | 442.7 | 0.0 | 0.0 | 0.0 | 1,214 / 1,264 / 1,313 | 1,207 |
| random | 1 | 2 | 2 | 219.1 | 255.7 | 34.6 | 1.7 | 266.0 | 9.1 | 11.3 | 46.2 | 917 / 1,062 / 1,174 | 931 |
| random | 1 | 4 | 2 | 117.1 | 258.1 | 34.1 | 1.7 | 147.9 | 10.4 | 10.4 | 41.1 | 712 / 930 / 950 | 711 |
| random | 1 | 8 | 2 | 116.4 | 259.6 | 33.8 | 1.8 | 150.0 | 10.8 | 11.2 | 121.2 | 707 / 764 / 785 | 716 |
| random | 4 | 1 | 0 | 342.7 | 245.7 | 40.2 | 6.7 | 445.9 | 0.0 | 0.0 | 0.0 | 1,452 / 1,597 / 1,777 | 1,441 |
| random | 4 | 2 | 4 | 215.5 | 142.1 | 30.7 | 9.1 | 241.9 | 16.2 | 21.9 | 46.7 | 1,004 / 1,138 / 1,345 | 1,033 |
| random | 4 | 4 | 4 | 116.8 | 87.9 | 23.6 | 10.3 | 147.2 | 16.9 | 19.3 | 51.3 | 763 / 1,036 / 1,205 | 765 |
| random | 4 | 8 | 4 | 116.4 | 93.0 | 27.6 | 10.7 | 143.8 | 20.1 | 20.1 | 139.6 | 775 / 859 / 1,021 | 813 |
| skew | 4 | 1 | 0 | 337.9 | 709.3 | 36.9 | 5.6 | 436.3 | 0.0 | 0.0 | 0.0 | 1,809 / 2,034 / 2,109 | 1,803 |
| skew | 4 | 2 | 2 | 216.4 | 710.6 | 36.7 | 5.5 | 242.7 | 9.8 | 11.4 | 34.3 | 1,493 / 1,871 / 1,966 | 1,497 |
| skew | 4 | 4 | 2 | 118.1 | 718.7 | 37.0 | 5.6 | 148.5 | 10.0 | 11.5 | 46.8 | 1,332 / 1,639 / 1,824 | 1,405 |
| skew | 4 | 8 | 2 | 116.9 | 719.4 | 37.3 | 5.5 | 147.5 | 11.1 | 12.2 | 129.6 | 1,304 / 1,416 / 1,527 | 1,296 |
| unique | 4 | 1 | 0 | 763.4 | 247.9 | 695.8 | 615.5 | 522.5 | 0.0 | 0.0 | 0.0 | 5,063 / 5,513 / 5,711 | 5,079 |
| unique | 4 | 2 | 4 | 420.7 | 156.7 | 427.0 | 619.6 | 278.9 | 17.9 | 23.4 | 100.1 | 4,133 / 4,501 / 4,842 | 4,153 |
| unique | 4 | 4 | 4 | 222.3 | 91.1 | 228.6 | 617.7 | 174.4 | 19.2 | 21.1 | 92.1 | 3,607 / 4,136 / 4,507 | 3,708 |
| unique | 4 | 8 | 4 | 218.1 | 102.0 | 246.8 | 620.5 | 173.7 | 23.7 | 24.3 | 252.6 | 3,629 / 3,901 / 4,088 | 3,605 |

**Keep parallel instance writes after ordered allocation.** A single 100k run shrank from 178 to 61 µs with four workers. In the one-phase random case generation fell from 444 to 148 µs. The full-frame single-record proof permits arbitrary packet cuts within a table. General batches belong to the job owning the first packet, including multiple splits of that packet. Large indivisible general batches can still dominate one job. Four to eight threads showed little extra benefit here. The budget caps at eight, the largest tested pool. Eight can improve the paired workload when recording is included. Pool startup was 98.8 µs for four workers in this repeat. Avoid creating a pool per frame.

Peak occupied compiler scratch is 3,200,124 B constant, 3,205,224 B random single, 3,220,788 B balanced or skewed and 5,200,308 B four-phase unique. This includes both reference arrays, offsets, phase and batch plans and physical copy commands. Corresponding occupied peaks are 19,325,356 / 19,341,676 / 19,391,032 / 27,333,664 B. No added per-packet or per-worker heap scratch. The historical peak excludes spare capacity, pool infrastructure and stacks. GCC `-fstack-usage` reported static frames of 816 B for compile, 192 B for batch planning and 1,088 B per concurrent radix invocation. Full call-chain peaks were not measured.

### Dispatch thresholds

**Reject unconditional dispatch.** On four workers, forcing all available stages at 4,096 random packets increased elapsed time for one, four and 16 phases. At 8,192 the random crossover depended on shape and constant state still lost. Use 16,384 total packets for validation and instance generation. For ordering count packets off the busiest stripe, with 8,192 as the minimum. The cheaper state batch scan needs 49,152 off-stripe packets. This defers balanced four-worker batching until 65,536 inputs. For skew, only 7,500 of 100k packets can overlap. Forcing both phase stages cost 1,448 versus 1,332 µs for automatic selection and raised summed imbalance from 47 to 890 µs. Recheck these conservative thresholds on other hosts.

Four-worker µs including the choice itself. Forced runs include a join per available stage and no dispatch for a single indivisible phase. The [full matrix](vrx-6e/repeat/percentiles.csv) includes 1, 2, 4 and 8 workers. At 256 inputs with four phases, automatic selection cost 0.27 µs over inline in this comparison. The rotated trials include residual scheduling effects from adjacent strategies.

| State | Phases | Packets | Auto calls | Inline | Forced | Auto median | P95 | P99 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| random | 1 | 4,096 | 0 | 49.91 | 55.36 | 50.40 | 56.22 | 76.60 |
| random | 1 | 8,192 | 0 | 99.29 | 85.12 | 99.52 | 138.68 | 240.22 |
| random | 1 | 16,384 | 2 | 210.49 | 144.98 | 145.37 | 183.75 | 217.08 |
| random | 4 | 1 | 0 | 0.50 | 16.53 | 0.59 | 0.95 | 0.98 |
| random | 4 | 256 | 0 | 10.27 | 39.90 | 10.54 | 12.90 | 16.62 |
| random | 4 | 1,024 | 0 | 36.34 | 64.52 | 37.00 | 45.22 | 53.37 |
| random | 4 | 4,096 | 0 | 78.59 | 91.98 | 80.34 | 98.82 | 132.78 |
| random | 4 | 8,192 | 0 | 137.18 | 131.80 | 139.77 | 167.91 | 175.22 |
| random | 4 | 16,384 | 3 | 257.89 | 176.64 | 174.93 | 206.01 | 233.78 |
| random | 4 | 32,768 | 3 | 499.93 | 295.83 | 297.97 | 371.31 | 395.56 |
| random | 4 | 65,536 | 4 | 981.59 | 533.86 | 534.65 | 718.96 | 725.31 |
| random | 4 | 100,000 | 4 | 1,437.19 | 746.12 | 749.75 | 985.14 | 1,057.34 |
| random | 16 | 4,096 | 0 | 144.15 | 152.71 | 147.00 | 182.42 | 254.21 |
| random | 16 | 8,192 | 0 | 219.60 | 215.72 | 222.67 | 238.72 | 276.03 |
| random | 16 | 16,384 | 3 | 340.07 | 261.45 | 265.83 | 370.71 | 386.79 |
| constant | 4 | 4,096 | 0 | 45.09 | 62.17 | 47.43 | 55.87 | 74.23 |
| constant | 4 | 8,192 | 0 | 90.90 | 98.67 | 94.77 | 101.46 | 103.32 |
| constant | 4 | 16,384 | 3 | 207.99 | 145.88 | 142.90 | 185.65 | 226.94 |

### 6E regression checks

The [planning suite](../tests/vrx_planning.c) rotates and delays actual jobs. It covers opposite sides of a validation cut, an untyped hole inside useful storage, invalid trailing spans, released pins, distinct locally uniform geometries, duplicate IDs, batch overflow after vector growth, allocation and late emission failures. It injects failure after each joined stage and checks the sealed producer heads and retry bytes. Both modes compare full staging and T2, including splits, array inputs, binding changes and empty phases. A single encoder crosses the public decision threshold at 16,384 with a boundary and an isolated effect. The [25 ordering groups](vrx-6e/ordering.csv) matched [6D counts and peaks](vrx-6e/ordering-summary.csv).

[Standard](vrx-6e/standard.csv) and [repeat](vrx-6e/standard-repeat.csv), optimized begin-through-compile ns. Same [historical boundaries](#sources-and-measurement-boundaries) as 6D. Standard compilation stays inline and multiple producers include thread startup. All 32 reference and optimized T2 streams matched the unchanged binary byte for byte. All 22 shared [M1](vrx-baseline.csv) rows retain inputs, draws, instances and useful payload. M1 lacks backend begin and has different stage boundaries.

| Scene | Workers | M1 | Archived 6D | Fresh 6D | Final | Repeat |
|---|---:|---:|---:|---:|---:|---:|
| empty | 1 | 160 | 632 | 511 | 632 | 632 |
| tiny | 1 | 350 | 832 | 671 | 832 | 852 |
| sorted | 1 | 3,228,142 | 2,197,002 | 2,135,231 | 2,182,338 | 2,171,588 |
| identical | 1 | 3,243,440 | 2,267,754 | 2,182,449 | 2,243,673 | 2,281,023 |
| identical | 2 | 4,533,866 | 1,808,044 | 1,768,403 | 1,826,582 | 1,763,283 |
| identical | 4 | 3,832,944 | 1,388,127 | 1,357,042 | 1,362,833 | 1,382,951 |
| unique | 1 | 7,354,486 | 5,915,901 | 6,064,601 | 6,008,056 | 6,018,125 |
| materials | 1 | 3,996,490 | 2,671,920 | 2,570,305 | 2,613,216 | 2,641,599 |
| transparent | 4 | 54,082 | 53,099 | 53,470 | 53,420 | 54,201 |
| painter | 4 | 52,849 | 51,737 | 51,576 | 52,859 | 50,735 |
| uploads | 1 | 27,691 | 53,961 | 48,902 | 48,952 | 49,062 |
| mixed_16MiB | 1 | — | 177,151 | 143,148 | 159,719 | 172,102 |
| fragmented | 1 | — | 89,919 | 92,624 | 94,667 | 98,955 |
| interleaved | 1 | — | 89,628 | 93,015 | 94,327 | 91,140 |
| pair_direct | 1 | — | 731 | 732 | 752 | 751 |
| pair | 1 | — | 711 | 711 | 732 | 711 |

Short frames remain above M1. Mixed 16 MiB varied in the five-trial series. [CPU 2, 101 samples per group](vrx-6e/inline.csv) in old/new/new/old order gave 134.74 / 132.96 / 133.34 / 134.04 µs mixed and 51.69 / 50.41 / 50.53 / 51.73 µs contiguous. The short-series increase did not persist.

On RTX 5080, driver 620.73.04, SDL Vulkan, the [6B regression sweep](vrx-6e/uploads/samples.csv) matched 6D on draw, transfer and occupied-memory counts across 6,060 observations. All readbacks including gaps passed. [Run 1](vrx-6e/uploads/percentiles.csv) retained 1 / 2 / 8,192 copies at 5.312 / 6.240 / 7,655 µs GPU. Alternating CPU rose to 147.41 µs then returned to 79.19 in unprobed run 3 versus 78.87 in 6D. Mixed 1,024 retained three copies at 106.30 µs GPU. [Twelve swapchain frames](vrx-6e/demo.csv) measured 8,576 ns GPU and 16.27 ms CPU including waits. The comparison matched all 480,000 pixels. These GPU checks use the serial API. Keep the [integrated controls](../TODO.md#6g-real-gpu-performance-and-integration) for later evaluation.

## Milestone 6F allocation planning and T2 emission

**Keep the single-pass inline writer, one reservation for all instance tables, direct single-record gathering and parallel emission for large draw lists.** On the persistent eight-worker unique 100k scene the two compiler-clock-free medians fell from 3.83 / 3.99 ms to 1.66 / 1.66 ms. The two-pass emitter trades aggregate CPU for latency. The [inline API](../vendor/vrx/README.md#parallel-compilation) remains available when CPU capacity matters more.

### Matched 6F results

On 2026-12-16 we captured the [unchanged standard series](vrx-6f/unchanged-standard.csv), both persistent controls and the standard streams before changing VRX. Code revision `ffc3bcf` with the roadmap edits subsequently committed in `6ceabca`. Linux 7.3.0-15-generic x86-64, Ryzen 7 7800X3D, 8 cores and 16 threads, GCC 15.3.0 GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0 doubles. OS placement except where specified. Each extended group has one warm-up and 101 measured frames. Median, P95 and P99 are independent nearest ranks 51, 96 and 100.

| Compiler | Normal stages | Compiler clocks off | Percentiles |
|---|---|---|---|
| 6E inline | [1](vrx-6f/before-inline/on-1.csv), [2](vrx-6f/before-inline/on-2.csv) | [1](vrx-6f/before-inline/off-1.csv), [2](vrx-6f/before-inline/off-2.csv) | [inline control](vrx-6f/before-inline/percentiles.csv) |
| 6E pool | [1](vrx-6f/before-pool/on-1.csv), [2](vrx-6f/before-pool/on-2.csv) | [1](vrx-6f/before-pool/off-1.csv), [2](vrx-6f/before-pool/off-2.csv) | [parallel control](vrx-6f/before-pool/percentiles.csv) |
| 6F inline | [1](vrx-6f/after-inline/on-1.csv), [2](vrx-6f/after-inline/on-2.csv) | [1](vrx-6f/after-inline/off-1.csv), [2](vrx-6f/after-inline/off-2.csv) | [inline result](vrx-6f/after-inline/percentiles.csv) |
| 6F pool | [1](vrx-6f/after-pool/on-1.csv), [2](vrx-6f/after-pool/on-2.csv) | [1](vrx-6f/after-pool/off-1.csv), [2](vrx-6f/after-pool/off-2.csv) | [parallel result](vrx-6f/after-pool/percentiles.csv) |

All 30,704 observations passed independent replay and the [paired checks](../tests/vrx_percentiles.py) across the 16 files, including command counts, bytes and occupied peaks. Same [persistent workloads](#matched-6e-results) and timer boundaries. Eight recording workers, compiler clocks off, first run in µs except rates. Compile is the outer call including all worker activity. Total includes frame setup, matrix writes, recording and synchronization.

| 100k scene | Inline compile 6E → 6F | Pool compile 6E → 6F | 6F pool record / compile ns per input | 6E total | 6F total median / P95 / P99 | Repeat pool compile 6E → 6F |
|---|---:|---:|---:|---:|---:|---:|
| Identical | 851 → 774 | 528 → 497 | 3.20 / 4.97 | 866 | 837 / 997 / 1,125 | 517 → 496 |
| Materials | 1,217 → 935 | 699 → 636 | 3.19 / 6.36 | 1,038 | 976 / 1,136 / 1,255 | 704 → 637 |
| Four phases | 1,293 → 1,000 | 658 → 575 | 3.34 / 5.75 | 998 | 926 / 1,010 / 1,090 | 659 → 545 |
| Unique | 4,723 → 3,044 | 3,833 → 1,657 | 3.29 / 16.57 | 4,214 | 2,009 / 2,186 / 2,282 | 3,987 → 1,664 |

First pool run with clocks on, unique allocation / gathering / emission medians were 448 / 122 / 2,174 µs in a 3,855 µs call, then 109 / 44 / 415 µs in 1,679 µs. The original allocation and emission medians amount to about 68% of compilation. Clock-on minus clock-off unique compilation changed by +22 / −124 µs before and +22 / +21 µs after. Empty compilation with the original pool cost 390 vs 90 ns. No per-draw clocks or fixed adjustments. Eight-worker recording speedups in 6F were 4.36× / 4.77× for identical and 4.14× / 4.24× for four phases. The first identical and material total P99s rose from 1,011 and 1,182 µs. Repeat P99s were 939 → 939 and 1,258 → 1,208 µs. Keep both runs when assessing scheduling noise.

### Emission costs and serial choices

[Separate kernels](vrx-6f/kernels.csv) used the original compiler's ordered 100k distinct-geometry plan. Each draw changes both buffer slices and pushes a logical base. One warm-up, then 101 whole loops with the output checked outside the timers. The repeated group has four operands of 24, 8, 24 and 12 bytes. The first draw's extra binds and pass commands are outside this microbenchmark. These medians describe separate loops with different memory access patterns and cannot be summed to predict compilation.

| Kernel | Median µs | Scope |
|---|---:|---|
| Binding comparisons | 202.13 | Previous packet, layout, pipeline, material and two complete slice and element comparisons, check change count |
| Opcode construction | 222.49 | Build 100k aligned command groups from batches, requests and geometry into temporary memory |
| Incremental reservation | 380.93 | 400k out-of-line checked cursor advances in retained capacity |
| One reservation | 0.03 | One advance for the known size, near timer resolution, excludes discovering that size |
| Variable-size serialization | 958.74 | Four out-of-line copies per group into 6.8 MB |
| Fixed-size serialization | 153.84 | Same bytes and operand boundaries with sizes visible at the copy site |

The old append function coupled overflow checks, growth and a variable-length copy. Moving growth off the hot path lets the compiler inline constant-size copies even at unaligned T2 offsets. **Keep checked incremental writes inline.** A separate full counting walk repeats all state tracking and sampler comparisons. Reserving once saves little on a reused list. Grouping fixed draw operands behind one check duplicated sizing rules and lost on mixed and fragmented inputs.

The [compile-only runner](../vendor/vrx/README.md#allocation-and-emission-experiments) timed the following serial candidates first, with original table allocation and generation. Values are emission / whole compilation in µs. All comparisons include setup inside the compile call, growth checks, state tracking, copy prefix, transitions and accounting. Warm-up pays initial allocation. The [experiment percentiles](vrx-6f/percentiles.csv) include tails and process CPU. The temporary kernels and rejected strategies are absent from production.

| Candidate | Distinct 100k | Mixed 100k | Fragmented 100k |
|---|---:|---:|---:|
| [6E incremental](vrx-6f/original.csv.gz) | 2,236 / 4,598 | 337 / 2,651 | 4,066 / 6,089 |
| [Fixed-size inline copies](vrx-6f/inline.csv.gz) | 1,279 / 3,581 | 207 / 2,498 | 2,660 / 4,662 |
| [Exact sizing, one reservation, bounded writes](vrx-6f/exact.csv.gz) | 1,941 / 4,227 | 410 / 2,725 | 5,204 / 7,188 |
| [Grouped draw operands](vrx-6f/grouped.csv.gz) | 1,180 / 3,521 | 237 / 2,531 | 2,787 / 4,806 |

The [unchanged clock-free build](vrx-6f/original-off.csv.gz) took 4,596 µs serial and 3,826 µs with the pool for distinct, compared with 4,598 / 3,765 µs instrumented. One draw took 0.21 vs 0.47 µs. The full process clock brackets wall timing in both builds. Its call overhead dominates sub-microsecond CPU samples. The persistent controls omit process timing entirely.

### Table planning and locality

**Keep one sealed reservation.** Producer locking remains necessary for concurrent writes. After sealing the coordinator already knows total bytes and table counts. A checked 64-bit reduction precedes one claim for the log and both aligned extents. A forward scan writes every logical request. With identical inline emission, [per-table](vrx-6f/inline.csv.gz) → [bulk](vrx-6f/bulk.csv.gz) cut serial allocation from 447 → 117 µs distinct, 119 → 21 µs mixed and 443 → 113 µs fragmented. Complete compilation fell from 3,581 → 3,227, 2,498 → 2,425 and 4,662 → 4,384 µs. Batch construction includes the count metadata. The 64-byte phase plan now stores two bounded 32-bit quantities in the previous 64-bit field. Requests still cost 16 B each, including 1.6 MB for 100k tables. No payload repack or extra heap range array.

**Keep direct gathering by ordered rank for all-indexed, one-instance inputs.** Gathering establishes the layout fact and validation checks every count. Geometry and depth do not alter record cardinality. The old gatherer repeated a batch lookup, followed table and packet pointers and expanded each packet. It could assign an entire depth-sorted batch to one worker. The new walk reads the ordered references and writes one consecutive output record per packet. Variable counts and array mixtures retain batch ownership and split handling.

Same 100k single-instance geometry in ascending arena order, either unchanged, sorted by 256 materials or front-to-back by a deterministic 32-bit depth permutation. Times in µs include index and logical sequence extraction. Each serial cell gives gathering / full compilation. The last column shows gathering with eight workers.

| Access | [Batch traversal](vrx-6f/bulk.csv.gz) | [Direct](vrx-6f/direct.csv.gz) | [Compact references](vrx-6f/compact.csv.gz) | Pool batch / direct / compact |
|---|---:|---:|---:|---:|
| Sequential | 184 / 768 | 96 / 675 | 137 / 720 | 60 / 39 / 50 |
| Material | 444 / 1,148 | 149 / 849 | 188 / 882 | 150 / 66 / 77 |
| Depth | 442 / 2,245 | 147 / 1,909 | 186 / 1,948 | 535 / 68 / 79 |

Reject the second stream. Constructing 8-byte index/sequence pairs used 800,000 B of existing inactive scratch, adding 800,000 B of stores and another 800,000 B of reads before the same 1.6 MB output. Both approaches traverse 1.6 MB of references into an 8 MB recording. These are logical extents. Hardware traffic and cache misses were unavailable under the [host counter restrictions](#hardware-counters).

### Parallel emission

The [initial parallel experiment](vrx-6f/initial.csv.gz) followed the serial experiments. [Reducing the inherited state](vrx-6f/refined.csv.gz) to the prior packet and immutable slot count also avoids comparing a known equal slot twice after a changed run. Eight-worker fragmented inline emission fell from 2,619 to 2,264 µs. The [final design](architecture.md#current-recording-and-ordering) uses at most eight range starts plus the end sentinel. A worker counts or encodes its range using the same logic. Prefix sums and capacity checks finish before any writer runs. No worker reallocates the shared buffer or publishes the list.

[Final on](vrx-6f/final.csv.gz), [off](vrx-6f/final-off.csv.gz), [repeat on](vrx-6f/repeat/emission-on.csv.gz), [repeat off](vrx-6f/repeat/emission-off.csv.gz), [first percentiles](vrx-6f/percentiles.csv) and [repeat percentiles](vrx-6f/repeat/percentiles.csv). Each final file has 14,544 observations over 2, 4 and 8 persistent workers. Strategies rotate in both directions. The normal build rotates worker assignments and times dispatch and joins. The off build removes compiler and worker profiling. Earlier candidates used eight workers, smaller sweeps and forward rotation until the refined run. Final trials additionally poison T2 before every call. Reference and optimized warm-ups use the independent logical ordering and SDL validation oracle. All timed calls compare the complete staging image and T2 against serial after timing. This excludes recording, poisoning, comparison and pool creation.

Distinct changes both geometry slices per input. Mixed uses the [6E spread](#compatibility-by-frame-phase-and-interval) fixture with 10% incompatible geometry in four phases. Fragmented alternates two materials across 16 strict physical passes. Each change replaces two nonadjacent pairs among four sampler slots. In this series fragmentation refers to render commands. The standard fragmented upload workload remains separate.

First normal run, eight workers, medians in µs. Both strategies use the same earlier automatic stages. Inline emission is `front`. Policy is `auto`. Assembly sums allocation, gathering and emission **within each trial**. Copy planning is separate and included in full compilation. Dispatch through join for each parallel sizing and writing pass is nested in emission.

| Scene | Allocate | Gather | Inline emit | Policy size / write | Policy emit | Assembly inline → policy | Policy copy |
|---|---:|---:|---:|---:|---:|---:|---:|
| One | 0.03 | 0.03 | 0.08 | — | 0.07 | 0.15 → 0.14 | 0.04 |
| Linear | 0.04 | 39.50 | 0.25 | — | 0.25 | 39.72 → 39.76 | 0.09 |
| Material | 0.29 | 65.67 | 5.25 | — | 5.28 | 70.71 → 70.89 | 0.74 |
| Depth | 0.04 | 69.64 | 0.29 | — | 0.28 | 69.87 → 69.91 | 0.10 |
| Mixed | 23.12 | 62.90 | 230.51 | 68.39 / 76.87 | 146.70 | 312.02 → 231.47 | 26.48 |
| Distinct | 108.76 | 41.36 | 1,188.14 | 181.62 / 233.66 | 416.93 | 1,336.76 → 568.81 | 144.51 |
| Fragmented | 103.50 | 55.66 | 2,256.92 | 583.97 / 618.64 | 1,198.82 | 2,416.98 → 1,365.01 | 146.93 |

For distinct the whole-compile dispatch / join medians were 11.74 / 11.87 µs with inline emission and 21.36 / 24.61 µs with both emission dispatches. Per-trial emission minus those two dispatch intervals left 0.62 µs at median for coordinator work including cut construction, prefix calculation, reservation, reduction and executor bookkeeping. Mixed and fragmented left 0.66 and 0.65 µs. Stages are wall intervals. Never sum independently chosen medians.

First clock-free run in µs. Process CPU is the sum of coordinator and pool CPU reported by Linux `CLOCK_PROCESS_CPUTIME_ID`, including barrier activity. Both clock reads lie outside the wall interval. CPU can exceed elapsed time. The repeat column reports both wall medians.

| Scene | Inline emit strategy, full wall | Policy full wall median / P95 / P99 | Process CPU inline → policy | Repeat wall inline → policy | Draws | T2 B per draw | Occupied peak B |
|---|---:|---:|---:|---:|---:|---:|---:|
| One | 0.19 | 0.19 / 0.20 / 0.21 | 0.84 → 0.84 | 0.2 → 0.2 | 1 | 192 | 125,548 |
| Linear | 391 | 392 / 435 / 521 | 1,122 → 1,109 | 384 → 382 | 1 | 192 | 19,325,356 |
| Material | 542 | 543 / 661 / 764 | 1,431 → 1,443 | 543 → 542 | 256 | 28.64 | 19,341,676 |
| Depth | 1,636 | 1,634 / 1,737 / 1,945 | 2,438 → 2,459 | 1,572 → 1,571 | 1 | 192 | 19,325,356 |
| Mixed | 1,145 | 1,056 / 1,284 / 1,367 | 2,827 → 3,425 | 1,108 → 1,030 | 17,971 | 43.34 | 20,751,160 |
| Distinct | 2,330 | 1,558 / 1,732 / 1,981 | 3,581 → 5,039 | 2,279 → 1,502 | 100,000 | 68.00 | 29,725,252 |
| Fragmented | 3,062 | 2,087 / 2,198 / 2,280 | 4,406 → 8,927 | 3,056 → 1,891 | 100,000 | 60.02 | 28,927,916 |

All 100k cases use 80 T1 bytes per input, one optimized 8 MB transfer and 100,000 instances. The one-draw fixture retains a 125,000-byte transform coverage array for the maximum workload. Compiler scratch peaks at 5,201,124 B fragmented. The reference warm-up retains 16 MiB list capacity for distinct and fragmented and 8 MiB for mixed. Spare capacity, test buffers and stacks are outside occupied peaks. GCC `-fstack-usage` reported 1,216 B bounded for the emitter entry, 128 B bounded per range callback and 320 B for its encoding walk. No per-draw emission metadata or additional heap scratch. These figures describe individual stack frames. Full call-chain peaks were unavailable.

**Keep a conservative 16,384 planned draws and four workers.** With eight workers, forced parallel vs inline at 256 draws took 26.6 vs 7.4 µs. At 4,096 it saved 6 µs but increased P99 from 132 to 146 µs. At 8,192 it took 203 vs 243 µs at 464 vs 244 µs CPU. At 16,384 automatic selection took 298 vs 410 µs and repeated at 298 vs 405. A 100k material scene emits only 256 draws and forcing cost 575 vs 542 µs. One draw never splits. At two workers forcing distinct 100k saved 110 µs but added 842 µs CPU. Fragmented regressed from 3,285 to 3,432 µs and mixed changed direction on repeat. Four-worker policy improved distinct 2,342 → 1,721 µs and fragmented 3,127 → 2,118 µs. The threshold favors predictable gains across streams. Extra CPU is substantial for sampler-heavy work. Pool contention remains an [integration consideration](../TODO.md#6g-real-gpu-performance-and-integration).

### Standard 6F comparison and correctness

Optimized begin-through-compile ns including producer startup, [historical timing boundaries](#sources-and-measurement-boundaries). [M1](vrx-baseline.csv) lacks backend begin and split timings. All 22 shared rows retain input and emitted draws, instances and useful payload. All 32 [6E](vrx-6e/standard.csv), [unchanged](vrx-6f/unchanged-standard.csv), [final](vrx-6f/standard.csv) and [repeat](vrx-6f/standard-repeat.csv) rows match on command and transfer counts, T2 sizes and peaks.

| Scene and workers | M1 | [M5](vrx-milestone-5.csv) | 6E | Fresh | 6F | Repeat |
|---|---:|---:|---:|---:|---:|---:|
| empty 1 | 160 | 632 | 632 | 511 | 641 | 641 |
| tiny 1 | 350 | 872 | 832 | 671 | 812 | 831 |
| sorted 1 | 3,228,142 | 3,644,221 | 2,182,338 | 2,162,294 | 2,027,632 | 2,013,175 |
| identical 1 | 3,243,440 | 4,338,200 | 2,243,673 | 2,212,869 | 2,088,947 | 2,093,786 |
| identical 2 | 4,533,866 | 3,776,840 | 1,826,582 | 1,828,129 | 1,668,741 | 1,675,724 |
| identical 4 | 3,832,944 | 3,636,065 | 1,362,833 | 1,376,094 | 1,292,077 | 1,261,980 |
| unique 1 | 7,354,486 | 7,606,117 | 6,008,056 | 6,010,952 | 4,295,083 | 4,260,468 |
| materials 1 | 3,996,490 | 5,942,062 | 2,613,216 | 2,634,106 | 2,208,641 | 2,262,201 |
| transparent 4 | 54,082 | 53,430 | 53,420 | 51,877 | 49,623 | 51,326 |
| painter 4 | 52,849 | 52,578 | 52,859 | 50,214 | 49,583 | 52,649 |
| uploads 1 | 27,691 | 67,697 | 48,952 | 51,467 | 48,641 | 49,212 |
| mixed_16MiB 1 | — | 139,621 | 159,719 | 175,939 | 153,718 | 142,156 |
| fragmented 1 | — | 109,535 | 94,667 | 93,104 | 92,262 | 93,906 |
| interleaved 1 | — | 104,455 | 94,327 | 90,669 | 100,387 | 93,175 |
| pair_direct 1 | — | 852 | 752 | 741 | 701 | 691 |
| pair 1 | — | 842 | 732 | 721 | 692 | 691 |

[Short inline controls](vrx-6f/short.csv) on CPU 2, 101 samples after one warm-up in old/new/new/old order, gave interleaved 91.50 / 91.77 / 92.17 / 93.45 µs. The five-trial spike did not repeat. Contiguous 51.69 / 49.70 / 53.11 / 50.43 µs varied around the old medians. Empty 531 / 511 / 511 / 511 ns and one draw 701 / 651 / 651 / 671 ns still cost more than M1.

The first measured standard trial in both modes compared byte for byte with the original executable for all 32 streams. [SHA-256 manifest](vrx-6f/replay.sha256). [Planning tests](../tests/vrx_planning.c) delay and rotate workers, including cuts across phases, array uniforms, layout changes, split draws, sampler deltas, pipeline resets and empty passes. They verify exact T2 capacity, checked prefix overflow, exact and excessive suffix budgets in both staging layouts, preserved gaps, failed workers, rollback at both emission joins and successful retries. Submission still validates individual tables against the frozen request log.

The standard SDL Vulkan demo on RTX 5080, driver 620.73.04, matched 480,000 pixels. [Twelve paced frames](vrx-6f/demo.csv) gave 9,152 ns GPU and 16.58 ms CPU including waits vs 8,576 ns and 16.27 ms in 6E. This short serial smoke test cannot establish a GPU performance change.

## Milestone 6G.1 GPU scaling and measurement boundaries

**The largest cost at 100k unique inputs was recording SDL commands during replay.** It took 14.80 / 14.81 ms in two continuous runs. Vulkan measured 2.19 ms of GPU work per frame. The identical scene rendered the same instance count with one draw and sustained 279 / 276 completed frames per second versus 43 / 43 for unique geometry. No VRX algorithm, execution policy or resource contract changed.

### Reproducing the draw measurements

2026-12-16, code at `344ea8c` plus the test changes here. `a08c9be` changed the roadmap only. Linux 7.3.0-15-generic x86-64, Ryzen 7 7800X3D (8 cores, 16 threads), GeForce RTX 5080, NVIDIA 620.73.04, SDL 3.5.0 Vulkan with debug mode off. GPU in use by the desktop, OS thread placement, no fixed clocks. GCC 15.3.0, GNU C11, `-O2 -Wall -Wextra -Werror -pthread`, normal compiler clocks. The [runner](../tests/vrx_baseline.sh) builds a temporary Bake application from the same translation units and headers as the other tests. Its explicit `-O2` follows Bake's debug defaults, without LTO. The [fragment shader](../tests/vrx_gpu_scaling.frag) uses glslc (shaderc 2026.3-1, SPIR-V 1.0). Run from the repository root with [Vulkan and display access](../vendor/vrx/README.md#gpu-scaling). Use fresh directories.

```sh
# Before editing, on the 6F source tree
bash tests/vrx_baseline.sh --gpu-controls /tmp/vrx-before
bash tests/vrx_baseline.sh > /tmp/vrx-before.csv

# With the scaling harness
bash tests/vrx_baseline.sh --gpu-scaling /tmp/vrx-scaling
bash tests/vrx_baseline.sh --gpu-controls /tmp/vrx-controls
bake rebuild
bake rebuild -r
bake run apps/demo1 -- --frames 4
bash tests/vrx_baseline.sh --gpu > /tmp/vrx-gpu.log
bash tests/vrx_baseline.sh --extended > /tmp/vrx-extended.csv
python3 -B tests/vrx_percentiles.py /tmp/vrx-extended.csv
```

[8,080 scaling samples](vrx-6g1/scaling/samples.csv) and [80 summaries](vrx-6g1/scaling/percentiles.csv). Launch order was latency, throughput, throughput, latency, with a fresh process for each. For every scene and size, check one reference and one optimized image, warm three optimized frames, retain 101 optimized frames, then download the last result. No logging or readback inside the measured series. Independent nearest ranks 51, 96 and 100 give the median, P95 and P99. Each row in the tables uses the first run unless marked otherwise. Do not add independent percentiles.

| Field | Measurement |
|---|---|
| Prepare | Reserve and populate dynamic vertices, indices and matrices |
| Record | Obtain the encoder, select geometry, phase and material and encode all T1 packets on one thread |
| Compile | Entire inline compile call, including validation, ordering, table generation, copy planning and T2 emission |
| Validation, replay, submit | [6B probes](../tests/vrx_upload_times.c) around backend T2 validation while mapped, SDL command recording and the SDL submit call returning a fence |
| Slot wait, CPU | Wait call on the earlier use of the slot. CPU spans backend begin through successful submit including that wait, all preceding stages, mapping, setup, command acquisition and accounting |
| Completion wait, latency | In serialized runs only, explicitly wait for the **current** submitted slot's fence. Latency spans just before begin through this wait returning. The backend still releases fences and retires pins on reuse |
| GPU | [Vulkan timestamp pair](../tests/vrx_gpu_time.c) from top to bottom of the same command buffer, including copies, render and device scheduling. Query results are read after device completion. GPU and CPU time can overlap |
| Completion interval, FPS | In continuous runs only, use all three slots with ordinary reuse waits. Subtract consecutive Vulkan bottom timestamps starting with the last warm-up. Divide 101 by the sum of those 101 intervals in seconds. This includes queue gaps. CPU submit-to-submit intervals give a separate rate within 0.12% in all 40 groups |

The [checker](../tests/vrx_gpu_scaling.py) pairs every render buffer by frame number, including verification and warm-up. It checks copy counts and bytes against native regions, T2 draw and instance totals against intercepted `vkCmdDrawIndexed` calls and material runs against independent per-material counts. CPU stages must fit inside the CPU interval. CPU plus completion wait must fit inside latency. Unmeasured fields are `NA`. The current-fence wait includes host wake-up and queue delay. It never substitutes for GPU execution.

### Matched 6A draws

The original 64 × 64 grid, demo shaders, 800 × 600 offscreen target, shared staging, three slots, timings and 101-sample groups remain intact. Each optimized frame has 4,096 instances and three copies totaling 598,016 B. All 2,424 rows of the complete control series matched the archived counts, transfer sizes, command bytes and peaks in each new capture. [6A observations](vrx-6a/gpu/samples.csv) and [summary](vrx-6a/gpu/percentiles.csv), [unchanged observations](vrx-6g1/before/samples.csv) and [summary](vrx-6g1/before/percentiles.csv), [final observations](vrx-6g1/controls/samples.csv) and [summary](vrx-6g1/controls/percentiles.csv).

Times in µs. GPU and CPU cells give median / P95. CPU ends at submission.

| Control | Draws | 6A GPU | Unchanged GPU | Final GPU | Final GPU repeat | 6A CPU | Final CPU | Final CPU repeat |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Batched | 1 | 36.03 / 52.74 | 36.26 / 52.74 | 35.78 / 54.56 | 36.00 / 54.37 | 200.30 / 210.12 | 133.48 / 142.76 | 132.53 / 139.56 |
| Unique | 4,096 | 104.77 / 120.45 | 105.31 / 114.43 | 105.34 / 121.41 | 105.09 / 115.97 | 827.62 / 843.21 | 711.49 / 1,157.33 | 703.99 / 729.54 |
| Four phases | 4 | 36.32 / 54.37 | 37.12 / 54.43 | 36.48 / 53.54 | 36.35 / 52.86 | 216.29 / 224.98 | 142.54 / 179.46 | 140.39 / 152.15 |

First-run CPU medians fell 33%, 14% and 34% from 6A. Compilation fell from 86.97 to 26.73, 230.41 to 131.43 and 104.27 to 34.84 µs respectively. This gain was already present before the harness changes. GPU medians moved less than 1%. The elevated unique CPU P95 did not persist on repeat. There is no evidence here of a comparable GPU speedup.

The 6A CSV retained no pixels. For a direct comparison, we rebuilt the 6A source and captured the three images per grid again, outside timing. All nine current images matched the nine historical renders byte for byte, including all 4,096 centers. Each 1,920,000-byte image had SHA-256 `f8f71e0c03f038c81586a09e8607411bdc7785c9f64298e009c513bdd3b70db0`. Reproduce the comparison in disposable copies with the first three scenes only.

```sh
set -euo pipefail
tmp=$(mktemp -d)
mkdir "$tmp/old" "$tmp/current"
git archive 9e80722 vendor/vrx apps/demo1/src tests | tar -x -C "$tmp/old"
cp -R --parents vendor/vrx/{include,src} apps/demo1/src tests "$tmp/current"
for tree in old current; do
    (
        cd "$tmp/$tree"
        sed -i '/const uint32_t \*pixels =/a\        if (s->kind <= PHASES) CHECK(fwrite(pixels, 4, PIXELS, stdout) == PIXELS);' tests/vrx_gpu_controls.c
        sed -i 's/i < (experiment ? SDL_arraysize(experiments) : SDL_arraysize(scenes))/i < 3/;s/i < SDL_arraysize(scenes)/i < 3/; s/printf("frame=/fprintf(stderr, "frame=/' tests/vrx_gpu_controls.c
        cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include tests/vrx_gpu_controls.c vendor/vrx/src/{*,recording/*,resources/*,compiler/*,backend/sdlgpu/*}.c $(pkg-config --cflags --libs sdl3) -o check
        ./check > images 2>frames.log
        test "$(wc -c < images)" = 17280000
        split -b 1920000 images image-
        sha256sum image-*
    )
done
cmp "$tmp/old/images" "$tmp/current/images"
```

### Scaling results

The [new grid](../tests/vrx_gpu_scaling.c) uses 40 × 25, 125 × 80, 250 × 200 or 400 × 250 triangles. Every input has one distinct transform and one visible center. A single opaque clear/store pass targets the same resolution without swapchain acquisition or presentation. Each input supplies 60 vertex, 6 index and 64 matrix bytes, plus a generated 16-byte instance record. All five scenes upload equal bytes, including intentionally redundant geometry for shared meshes. All use the same sampled shader. These inputs differ from 6A in shader, geometry colors, grid, budgets and preparation loop. Use only the preceding table for historical GPU comparisons.

| Scene | Geometry and state |
|---|---|
| Identical | One indexed slice, texture and phase |
| Unique | Different vertex and index slices per input, one texture |
| Materials | Shared geometry, 256 sampled one-texel textures with one common sampler. Select by the high byte of sequence × 2,654,435,761 modulo 2³² |
| Mixed | Same 256 materials. Every tenth input has its own mesh. Shared runs split around these meshes after material ordering |
| Phases | Shared geometry and texture, phase = sequence modulo four, one physical pass |

The reference issues one indexed draw per input and N + 3 copies. Optimized frames issue three copies for 146 × N useful bytes, with N instances regardless of draw count. Each of the 240 readbacks checked all center colors against the expected texture and mesh shade. The 160 optimized images also matched their reference across all 480,000 pixels. Mesh shades repeat every 255 slices. The grid checks visibility and binding selection, with separate CPU regression tests for exact identity and ordering.

Median / P95 in **ms**. GPU is from continuous runs. Latency and completion wait are from serialized runs. FPS gives aggregate completed frames per second in run 1 / repeat.

| Scene | Inputs | Vulkan draws | GPU | Completion wait | Latency | Completion interval | FPS |
|---|---:|---:|---:|---:|---:|---:|---:|
| Identical | 1k | 1 | 0.013 / 0.013 | 0.070 / 0.079 | 0.112 / 0.124 | 0.042 / 0.051 | 23,553.0 / 24,009.8 |
| Unique | 1k | 1,000 | 0.032 / 0.034 | 0.095 / 0.103 | 0.271 / 0.290 | 0.175 / 0.185 | 5,691.9 / 5,638.1 |
| Materials | 1k | 256 | 0.016 / 0.018 | 0.078 / 0.083 | 0.190 / 0.201 | 0.115 / 0.120 | 8,688.8 / 8,716.6 |
| Mixed | 1k | 408 | 0.021 / 0.022 | 0.085 / 0.098 | 0.223 / 0.303 | 0.139 / 0.148 | 7,142.7 / 7,166.3 |
| Phases | 1k | 4 | 0.013 / 0.014 | 0.075 / 0.080 | 0.116 / 0.128 | 0.044 / 0.049 | 16,963.8 / 16,367.8 |
| Identical | 10k | 1 | 0.086 / 0.089 | 0.143 / 0.200 | 0.469 / 0.536 | 0.362 / 0.390 | 2,769.9 / 2,720.0 |
| Unique | 10k | 10,000 | 0.246 / 0.259 | 0.330 / 0.343 | 2.078 / 2.142 | 1.849 / 1.928 | 541.5 / 542.4 |
| Materials | 10k | 256 | 0.081 / 0.091 | 0.143 / 0.158 | 0.557 / 0.611 | 0.454 / 0.487 | 2,195.4 / 2,193.9 |
| Mixed | 10k | 2,202 | 0.109 / 0.118 | 0.178 / 0.189 | 0.904 / 1.032 | 0.786 / 0.824 | 1,270.0 / 1,284.4 |
| Phases | 10k | 4 | 0.081 / 0.090 | 0.144 / 0.192 | 0.492 / 0.563 | 0.391 / 0.426 | 2,546.2 / 2,563.0 |
| Identical | 50k | 1 | 0.303 / 0.313 | 0.384 / 0.444 | 1.973 / 2.057 | 1.804 / 1.885 | 554.2 / 552.4 |
| Unique | 50k | 50,000 | 1.165 / 1.179 | 1.261 / 1.594 | 10.998 / 11.664 | 9.805 / 10.405 | 101.2 / 100.7 |
| Materials | 50k | 256 | 0.311 / 0.319 | 0.388 / 0.436 | 2.148 / 2.214 | 1.971 / 2.071 | 501.8 / 498.6 |
| Mixed | 50k | 10,206 | 0.458 / 0.471 | 0.544 / 0.599 | 4.249 / 4.568 | 3.892 / 3.983 | 256.9 / 257.1 |
| Phases | 50k | 4 | 0.306 / 0.315 | 0.380 / 0.433 | 2.086 / 2.390 | 1.905 / 1.944 | 524.4 / 518.5 |
| Identical | 100k | 1 | 0.584 / 0.594 | 0.667 / 0.726 | 3.894 / 4.299 | 3.587 / 3.656 | 278.7 / 276.3 |
| Unique | 100k | 100,000 | 2.187 / 2.395 | 2.335 / 2.483 | 25.396 / 26.207 | 23.105 / 24.151 | 43.0 / 43.1 |
| Materials | 100k | 256 | 0.593 / 0.610 | 0.682 / 0.709 | 4.117 / 4.204 | 3.853 / 3.926 | 259.6 / 257.8 |
| Mixed | 100k | 20,204 | 0.901 / 0.919 | 0.975 / 1.005 | 8.246 / 8.426 | 7.729 / 7.932 | 129.1 / 128.5 |
| Phases | 100k | 4 | 0.588 / 0.600 | 0.669 / 0.681 | 4.063 / 4.116 | 3.803 / 3.861 | 261.8 / 260.2 |

Continuous CPU measurements in **µs**, median / P95. The total is measured through submission. The CSV also reports every stage in the serialized runs.

| Scene | Inputs | Prepare | Record | Compile | Backend validation | SDL replay | Submit | Slot wait | Total CPU |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Identical | 1k | 9.28 / 13.06 | 13.82 / 14.52 | 7.02 / 8.59 | 3.67 / 3.82 | 3.15 / 4.97 | 1.98 / 2.38 | 0.25 / 0.30 | 41.45 / 51.16 |
| Unique | 1k | 9.11 / 9.79 | 13.60 / 14.33 | 31.50 / 33.62 | 27.05 / 28.90 | 86.84 / 95.32 | 2.21 / 2.38 | 0.31 / 0.33 | 174.60 / 185.58 |
| Materials | 1k | 9.06 / 9.60 | 13.62 / 14.19 | 12.86 / 13.38 | 8.46 / 8.83 | 64.41 / 68.28 | 2.18 / 2.52 | 0.94 / 1.00 | 114.63 / 119.26 |
| Mixed | 1k | 9.02 / 9.63 | 13.53 / 13.71 | 18.50 / 20.19 | 12.88 / 14.56 | 77.92 / 85.37 | 2.27 / 2.54 | 0.94 / 1.00 | 138.00 / 147.62 |
| Phases | 1k | 9.06 / 9.57 | 13.44 / 13.71 | 9.42 / 9.98 | 3.72 / 3.81 | 3.38 / 3.56 | 2.02 / 2.33 | 0.26 / 0.31 | 43.48 / 47.87 |
| Identical | 10k | 113.62 / 122.03 | 133.08 / 138.03 | 66.61 / 71.27 | 33.99 / 35.69 | 4.48 / 4.63 | 2.41 / 2.58 | 0.34 / 0.37 | 358.26 / 376.76 |
| Unique | 10k | 123.35 / 129.44 | 133.67 / 138.88 | 330.97 / 346.06 | 286.49 / 298.58 | 967.00 / 999.97 | 3.11 / 6.27 | 0.46 / 0.76 | 1,849.47 / 1,908.20 |
| Materials | 10k | 121.28 / 126.92 | 133.54 / 139.65 | 84.61 / 90.24 | 39.34 / 42.46 | 67.25 / 71.13 | 2.54 / 3.15 | 0.98 / 1.09 | 453.83 / 469.76 |
| Mixed | 10k | 123.81 / 129.07 | 133.50 / 137.80 | 182.17 / 189.07 | 92.33 / 96.91 | 248.95 / 256.26 | 2.69 / 3.55 | 1.02 / 1.17 | 788.33 / 806.92 |
| Phases | 10k | 119.29 / 125.80 | 132.97 / 138.85 | 92.02 / 100.57 | 35.50 / 37.59 | 4.82 / 8.34 | 2.48 / 3.27 | 0.34 / 0.44 | 391.17 / 407.37 |
| Identical | 50k | 615.76 / 638.13 | 667.13 / 673.54 | 340.40 / 351.77 | 169.56 / 180.58 | 4.95 / 11.55 | 2.58 / 4.61 | 0.37 / 0.69 | 1,806.16 / 1,829.18 |
| Unique | 50k | 608.04 / 628.20 | 674.94 / 681.03 | 1,581.12 / 1,621.86 | 1,376.05 / 1,470.43 | 5,558.23 / 6,011.39 | 4.82 / 7.82 | 0.98 / 1.36 | 9,808.43 / 10,408.61 |
| Materials | 50k | 617.03 / 641.66 | 668.02 / 674.12 | 415.53 / 433.27 | 185.42 / 200.95 | 76.94 / 84.00 | 3.12 / 5.36 | 1.05 / 1.33 | 1,975.31 / 2,016.98 |
| Mixed | 50k | 615.84 / 636.39 | 667.07 / 677.64 | 970.66 / 998.55 | 461.26 / 469.90 | 1,167.30 / 1,223.30 | 3.88 / 6.89 | 1.26 / 1.54 | 3,890.82 / 3,952.95 |
| Phases | 50k | 616.85 / 641.93 | 660.06 / 665.75 | 443.65 / 458.51 | 169.71 / 180.30 | 5.38 / 12.55 | 3.01 / 5.20 | 0.37 / 0.65 | 1,904.64 / 1,940.15 |
| Identical | 100k | 1,225.07 / 1,273.81 | 1,331.62 / 1,346.32 | 668.94 / 694.12 | 341.94 / 355.74 | 5.61 / 12.56 | 2.98 / 5.45 | 0.42 / 0.70 | 3,584.56 / 3,644.16 |
| Unique | 100k | 979.51 / 1,267.39 | 1,342.84 / 1,455.35 | 3,203.48 / 3,292.56 | 2,744.69 / 2,878.00 | 14,802.43 / 15,311.79 | 8.56 / 13.12 | 2.20 / 4.12 | 23,110.31 / 24,082.38 |
| Materials | 100k | 1,229.33 / 1,283.69 | 1,335.34 / 1,346.72 | 816.32 / 850.63 | 378.00 / 397.65 | 78.70 / 83.70 | 3.23 / 4.42 | 1.12 / 1.20 | 3,849.99 / 3,914.33 |
| Mixed | 100k | 1,228.80 / 1,272.03 | 1,334.42 / 1,369.66 | 1,917.34 / 1,969.83 | 895.92 / 932.02 | 2,327.65 / 2,396.38 | 4.49 / 6.88 | 1.41 / 1.75 | 7,730.95 / 7,883.80 |
| Phases | 100k | 1,240.98 / 1,282.22 | 1,320.87 / 1,335.09 | 875.32 / 896.95 | 343.64 / 365.78 | 5.44 / 6.94 | 3.01 / 5.39 | 0.39 / 0.65 | 3,800.92 / 3,847.07 |

100k continuous medians normalized by input. Each input uses 80 B T1. Peak follows the [occupied memory definition](../vendor/vrx/README.md#measurements).

| Scene | Record ns/input | Compile ns/input | Inputs/draw | T2 B | T2 B/draw | Peak B |
|---|---:|---:|---:|---:|---:|---:|
| Identical | 13.32 | 6.69 | 100,000.00 | 272 | 272.00 | 25,931,632 |
| Unique | 13.43 | 32.03 | 1.00 | 6,800,204 | 68.00 | 36,331,528 |
| Materials | 13.35 | 8.16 | 390.62 | 11,492 | 44.89 | 25,952,032 |
| Mixed | 13.34 | 19.17 | 4.95 | 1,370,452 | 67.83 | 28,029,120 |
| Phases | 13.21 | 8.75 | 25,000.00 | 332 | 83.00 | 25,932,004 |

### Scaling interpretation and limits

- **Unique.** Replay rose from 86.84 µs at 1k to 14.80 ms at 100k, about 87 to 148 ns per draw. At 100k the median of replay's per-frame CPU share was 64%. Backend validation and compilation also grew with draws. The 8.56 µs submission call and 2.20 µs slot wait were small. This identifies the cost of constructing SDL commands, without attributing it to a particular driver operation.
- **Identical and phases.** In both cases the record loop and data preparation together accounted for about 68–71% of CPU time at 100k. GPU time still grew from about 13 µs to 0.59 ms with increasing transfer bytes and vertex work. Four phases increased compilation from 669 to 875 µs. They retained four draws without four render passes.
- **Materials and mixed.** With 256 texture binds, total replay took 64 µs at 1k and 79 µs at 100k. The latter is about 2% of CPU time. In mixed frames 10,000 distinct slices split runs into 20,204 draws. Replay reached 2.33 ms and compilation 1.92 ms. This mixture sustained about half the material-only rate. Texture size and shader complexity were deliberately small.
- **Latency and throughput.** GPU execution was shorter than the CPU frame in all median comparisons. Continuous 100k unique completion spacing was 23.10 ms compared with 25.40 ms serialized latency. The two modes also changed preparation cost. For identical input, preparation was 1.23 ms continuous versus 0.81 ms serialized. The timings cannot isolate the cause. Short series are sensitive to pauses. At 1k four-phase, sample 46 had a 1.573 ms completion interval with only 13.47 µs of GPU execution. Aggregate FPS includes that pause.
- **Instrumentation.** A separate [throughput diagnostic](vrx-6g1/counter.csv) repeated the same Bake binary with the layer built with, without, without and with `-DVRX_BENCH_SCALING`. Both variants retained GPU timestamps, region checks and backend clocks. Native draw counts were unavailable in the off runs. Unique 100k replay medians were 15.159 / 14.772 / 15.101 / 14.782 ms, P95 15.456 / 15.343 / 15.553 / 15.330 ms. The difference reversed sign. We applied no correction. This does not isolate all clock and layer overhead.
- **Practical limits.** The 100k run fills the configured packet and reference request limits (100,003 requests). Per slot, 15 MiB staging mirrors 6 / 1 / 8 MiB vertex, index and storage budgets. The 14.6 MB payload fits across all three slots independently. The grid leaves as little as two pixels of horizontal spacing. Going higher requires revisiting capacities and the image oracle. Each process stays below the layer's 4,096 recording limit. No second architecture, display latency, isolated copy or rendering time, cache traffic or driver memory measurement is available. These are whole-buffer, single-threaded, offscreen results.

### 6G.1 regression checks

The [unchanged](vrx-6g1/unchanged-standard.csv) and [final](vrx-6g1/standard.csv) standard CPU series matched [6F](vrx-6f/standard.csv) across all 32 rows for commands, transfer counts, T1, T2 and peaks. [M5](vrx-milestone-5.csv) matched except for 12 additional peak bytes in optimized mixed 16 MiB, already present in 6F. The 22 shared [M1](vrx-baseline.csv) rows retained draws, instances and useful payload. Optimized one-worker medians in ns, five trials after warm-up, [historical boundaries](#sources-and-measurement-boundaries). These SDL doubles stop at compilation.

| Scene | M1 | M5 | 6F | Unchanged | Final |
|---|---:|---:|---:|---:|---:|
| Empty | 160 | 632 | 641 | 641 | 641 |
| One draw | 350 | 872 | 812 | 821 | 821 |
| Identical 100k | 3,243,440 | 4,338,200 | 2,088,947 | 2,080,922 | 2,163,606 |
| Unique 100k | 7,354,486 | 7,606,117 | 4,295,083 | 4,360,746 | 4,453,750 |
| Materials 100k | 3,996,490 | 5,942,062 | 2,208,641 | 2,256,250 | 2,344,024 |

Large five-trial times rose 4–6% from 6F despite unchanged library code. Empty and one-draw totals still exceed M1. These short series cannot establish a new regression. All eight CPU suites, 808 extended observations, both Bake rebuilds, installed header comparisons and standalone compilation, four demo frames, Clang warning and analysis checks, ASan, UBSan, leak detection, formatting, Bash syntax, strict mypy, SPIR-V validation and Doxygen passed. The original 808-frame 6D depth regression passed with the shared pipeline setup. The demo matched all 480,000 pixels. [Twelve paced frames](vrx-6g1/demo.csv) gave 8,848 ns GPU and 15.86 ms CPU medians including startup, compared with 9,152 ns / 16.58 ms in 6F and 10,048 ns / 15.19 ms in M1.

The [6G.2 comparison](#milestone-6g2-upload-strategies-and-staging-budgets) retains both synchronization modes, independent native counters and the [6B controls](#6b-controls-for-6g). Whole-buffer time cannot isolate bandwidth.

## Milestone 6G.2 upload strategies and staging budgets

**Keep static meshes resident, reserve equal writes in blocks and mirror destination offsets when capacity allows.** Only one library change survived this experiment. [Copy planning](../vendor/vrx/src/compiler/coalesce.c) now consumes the sealed table reservation in one step. The physical commands and logical validation are unchanged. Repacking and changing source quotas remain experiments.

### Reproducing the upload measurements

2026-12-16 on `80b54b3` plus this change. Linux 7.3.0-15-generic x86-64, Ryzen 7 7800X3D, SDL 3.5.0 Vulkan, GeForce RTX 5080 with NVIDIA 620.73.04 and the integrated Radeon with Mesa RADV 26.2.4 (Raphael/Mendocino). Both are physical devices. Same desktop host and ordinary scheduling, no fixed clocks. GNU C11, GCC 15.3.0, `-O2 -Wall -Wextra -Werror -pthread`, compiler clocks enabled, glslc and the [6G.1 Bake target and shader settings](#reproducing-the-draw-measurements). The test layer asserts the device type and records its name.

```sh
# Unchanged source, before touching the probes or compiler
bash tests/vrx_baseline.sh > /tmp/unchanged-standard.csv
bash tests/vrx_baseline.sh --uploads /tmp/unchanged-uploads
bash tests/vrx_baseline.sh --gpu-scaling /tmp/unchanged-scaling
for v in bulk shared conditional; do
    VRX_UPLOAD_EXPERIMENT="$v" bash tests/vrx_baseline.sh --uploads "/tmp/unchanged-$v"
done

# Run once with the original coalesce.c for the planner control.
# Run on each available physical device with the final planner.
bash tests/vrx_baseline.sh --gpu-staging /tmp/rtx
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json \
    bash tests/vrx_baseline.sh --gpu-staging /tmp/amd
```

| Series | Raw frames | Median, P95, P99 | Cold geometry setup |
|---|---|---|---|
| Original 6G.1 harness | [8,080](vrx-6g2/unchanged-scaling/samples.csv) | [Scaling](vrx-6g2/unchanged-scaling/percentiles.csv) | — |
| First RTX probe, discarded fill loop | [42,420](vrx-6g2/pilot/samples.csv.gz) | [Pilot](vrx-6g2/pilot/percentiles.csv) | [Setup](vrx-6g2/pilot/setup.csv) |
| RTX matched planner control | [42,420](vrx-6g2/control/samples.csv.gz) | [Control](vrx-6g2/control/percentiles.csv) | [Setup](vrx-6g2/control/setup.csv) |
| RTX sealed span | [42,420](vrx-6g2/rtx/samples.csv.gz) | [RTX](vrx-6g2/rtx/percentiles.csv) | [Setup](vrx-6g2/rtx/setup.csv) |
| Radeon sealed span | [42,420](vrx-6g2/amd/samples.csv.gz) | [Radeon](vrx-6g2/amd/percentiles.csv) | [Setup](vrx-6g2/amd/setup.csv) |

The pilot used the grouped producer even for a single geometry array. Full identical fill took about 1.8 ms continuous. Sharing the [original grid loop](../tests/vrx_gpu_grid.h) restored about 1.28 ms. Only the latter control is paired with the new planner. Workload order within each process is fixed. The [runner](../tests/vrx_gpu_staging.c) starts four processes in latency, throughput, throughput, latency order. Each covers 105 groups, one reference and one optimized check, three warm-ups and 101 measured frames. The [checker](../tests/vrx_gpu_staging.py) requires all combinations, reconciles every render buffer including warm-ups against Vulkan regions, bytes, draws and instances, and checks CPU stage bounds. No logging or readback inside the sampled loop. Use independent nearest ranks 51, 96, 100. Tables show first-run continuous medians unless labeled otherwise. Times are µs except where marked.

| Field | Scope |
|---|---|
| Reserve, fill, record | Reserve staging and destination ranges including log, zero tails and matrix ownership. Then populate mapped payloads, then encode T1. The split producer retains slice results. Legacy 6B interleaves those steps |
| Select, repack | Preflight the source budget or decide placement, then time any additional CPU copies and request reordering. Both are in CPU total |
| Compile | Outer compile call. Allocation of generated tables, instance filling and copy planning are nested counters. Planning includes freezing and stable producer ordering |
| CPU and latency | [6B probes](../tests/vrx_upload_times.c) separate validation, SDL replay, submission and earlier slot wait within begin through submit. Serialized latency extends through the current fence. Continuous mode uses ordinary three-slot reuse, with no added wait |
| Device | A separate [Vulkan timestamp pair](../tests/vrx_gpu_time.c) at TRANSFER before the first buffer copy and at TRANSFER before render pass begin measures the upload interval, including intervening barriers and scheduling. For setup the end is before command buffer end. TOP to BOTTOM covers the entire command buffer. No-copy intervals are unavailable. Neither interval measures pure bus traffic |
| Rates | Decimal GB/s uses sum of transferred bytes divided by summed copy nanoseconds or, separately, summed intervals between consecutive device completions. Completed FPS includes idle time starting with the last warm-up. CPU submission intervals give a separate rate. Do not add CPU and GPU intervals |
| Capacity | Staging and each destination capacity are per slot. Multiply by three for retained buffer bytes. Occupied staging sums active partition heads or uses the shared head, including any disjoint repack. High is the largest addressed end. Peak follows [VRX accounting](../vendor/vrx/README.md#measurements) plus active reordered-log scratch. Summary counters are maxima, which can occur on different budget frames. Raw samples retain the actual values |
| Scratch | Repacking retains the original and the new mapped ranges and uses 16 B of log scratch per producer, backed by a reusable 128 KiB array. Producer result arrays outside VRX hold up to 8,192 × 24 B or three arrays of 1,024 × 24 B for draws. CPU stacks, unused metadata, offscreen textures, test downloads and driver allocations are outside occupied VRX bytes |

### Resident geometry and dynamic updates

Use the [five 6G.1 scenes](#scaling-results) at 100k with one inline encoder. Prefill one external library of all 100k meshes once per process, import the buffers and keep them alive through all fences. The same geometry indices, shader, material order, matrices, table contents and draws address either this library or new frame slices. The persistent option requires 6,600,000 extra resident bytes even in the one-mesh case. The test keeps that allocation live across both paths and outside the per-frame peak. Both paths retain the same 15 MiB source and 6/1/8 MiB GPU budgets per slot. This isolates an existing application choice. It does not measure a minimal one-mesh store or deforming meshes.

Setup including creation, import, packing, two uploads, submission, wait and transfer-buffer release took 2.01–2.11 ms on RTX, including 1.08–1.10 ms filling and 185–246 µs of separately measured GPU copying. Radeon took 2.14–3.19 ms with 248–360 µs of copying. Four individual setup observations per device are unsuitable for tail estimates. No asset I/O, device or pipeline creation is included.

Full frames use 14,600,000 B and three native copies. Resident geometry leaves 6,400,000 B of matrices and 1,600,000 B of generated records in one copy, saving 45.2% of transfer bytes. Logical requests are draws plus three or draws plus one, respectively. All inputs have one instance. RTX times in **ms**, latency from serialized runs.

| Scene | Path | Draws | Fill | Record | CPU median / P95 / P99 | GPU copy | GPU whole | Latency | FPS / repeat |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| identical | full | 1 | 1.273 | 1.333 | 3.628 / 3.681 / 3.764 | 0.531 | 0.588 | 3.998 | 275.8 / 279.5 |
| identical | static | 1 | 0.709 | 1.615 | 3.337 / 3.382 / 3.463 | 0.283 | 0.340 | 3.349 | 299.9 / 323.4 |
| unique | full | 100,000 | 1.093 | 1.342 | 22.842 / 23.305 / 23.491 | 0.414 | 2.204 | 25.211 | 44.1 / 43.6 |
| unique | static | 100,000 | 0.636 | 1.658 | 22.094 / 22.687 / 22.870 | 0.241 | 2.031 | 23.966 | 45.2 / 44.9 |
| materials | full | 256 | 1.254 | 1.336 | 3.880 / 3.937 / 4.071 | 0.527 | 0.594 | 4.302 | 258.0 / 256.2 |
| materials | static | 256 | 0.710 | 1.572 | 3.558 / 3.599 / 3.617 | 0.283 | 0.351 | 3.636 | 281.3 / 299.7 |
| mixed | full | 20,204 | 1.248 | 1.337 | 7.773 / 7.887 / 7.938 | 0.525 | 0.891 | 8.404 | 128.6 / 130.1 |
| mixed | static | 20,204 | 0.707 | 1.619 | 7.338 / 7.443 / 7.497 | 0.289 | 0.655 | 7.634 | 136.3 / 141.5 |
| phases | full | 4 | 1.246 | 1.320 | 3.815 / 3.859 / 3.878 | 0.523 | 0.582 | 4.245 | 262.0 / 260.0 |
| phases | static | 4 | 0.682 | 1.612 | 3.542 / 3.593 / 3.622 | 0.279 | 0.339 | 3.588 | 282.4 / 301.2 |

For identical input, the per-frame sum of reservation, filling and recording had a median of 2.610 / 2.603 ms with dynamic geometry (71.8% of CPU in both runs). With static geometry it fell to 2.323 / 2.076 ms (69.6 / 67.3%). That removes 11.0 / 20.2% of this combined stage. Filling alone saved 0.56 / 0.55 ms. Static recording cost 1.61 / 1.36 ms versus 1.33 / 1.33 ms. The total CPU saving was 0.29 / 0.52 ms, with a larger improvement in serialized latency. Static references still require live checks and pinning. This comparison cannot assign the variable recording difference to pinning alone. Unique input retained about 15 ms of replay. A smaller upload does little to change its frame rate. Radeon identical went from 294 to 325 FPS and unique from 48 to 50 FPS in run one.

### Isolated upload scaling

One storage reservation filled with a changing byte, the same clear/store pass even for zero copies and no draws. Each slot retains 64 MiB staging and 1/1/64 MiB destinations. Staging occupancy ranges from 0 to 100%. The largest case retains 390 MiB across slots plus a 64 MiB test download. RTX copy and latency columns give median / P95 / P99 in **µs**. Rates are aggregate **GB/s**. The second device uses the same source and destination sizes.

| MiB | RTX fill | RTX CPU | RTX copy | RTX whole | RTX latency | RTX copy GB/s | RTX completed GB/s | Radeon copy µs | Radeon copy GB/s | Radeon completed GB/s |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | 0.0 | 19.0 | — | 1.5 | 73.0 / 88.3 / 196.4 | — | — | — | — | — |
| 1 | 43.7 | 65.2 | 40.5 / 41.0 / 41.2 | 42.1 | 151.3 / 173.5 / 272.6 | 26.16 | 15.47 | 40.5 | 25.80 | 15.39 |
| 4 | 173.2 | 192.8 | 150.0 / 151.6 / 151.8 | 151.6 | 287.8 / 339.5 / 345.9 | 27.89 | 21.76 | 169.5 | 24.76 | 23.88 |
| 16 | 694.9 | 716.5 | 589.3 / 591.8 / 598.1 | 590.9 | 860.1 / 981.2 / 1034.3 | 28.46 | 23.35 | 617.0 | 27.26 | 23.07 |
| 32 | 1549.5 | 1587.7 | 1112.3 / 1266.5 / 1293.2 | 1113.9 | 1758.8 / 2224.6 / 2331.7 | 29.80 | 20.54 | 1336.2 | 23.81 | 23.50 |
| 64 | 2759.8 | 2810.3 | 2000.3 / 2277.5 / 2406.0 | 2001.9 | 3554.7 / 4361.4 / 5076.3 | 33.15 | 23.75 | 3338.0 | 20.23 | 19.58 |

RTX effective copy bandwidth rose from about 26 to 33 GB/s. Sustained completed bandwidth reached about 23–24 GB/s at 16 and 64 MiB. At 64 MiB host filling alone took 2.76 ms continuous versus 1.94 ms serialized. The device interval also changed with cadence. Radeon peaked near 27 GB/s at 16 MiB and fell to 20 GB/s at 64 MiB in run one. These are host-visible staging workloads, with different memory systems and possible overlap. No bus, cache or DRAM counters were measured.

### Placement boundary and small writes

The unchanged [6B commands](../vendor/vrx/README.md#upload-experiments) retained 6,060 samples each for [direct](vrx-6g2/unchanged-uploads/samples.csv), [bulk](vrx-6g2/unchanged-bulk/samples.csv), [shared](vrx-6g2/unchanged-shared/samples.csv) and [conditional](vrx-6g2/unchanged-conditional/samples.csv), including the eight fixed counts at 64 KiB. Interleaved CPU in probed run two was 77.0 / 50.7 / 6,704.6 / 113.4 µs in that order. The [6B direct result](#destination-and-mixed-results) was 78.76 µs in its first run. Legacy GPU measurements cover whole command buffers.

The new timed grid uses 4,096 unique triangles and 4, 64 or 1,024 alternating groups of vertex, index and matrix writes before 4,096 logical tables. It uses the sampled scaling shader and split producer clocks. Compare strategies within that grid. Vertex/index/storage use 245,760 / 24,576 / 327,680 B including tables. Small cases reserve 8,192 × 5 useful bytes with three owned tail bytes each. Contiguous uses 65,536 storage bytes. Interleaved uses 32,768 each of vertex and storage. Sparse occupies 131,064 B of storage because each write starts 16 bytes apart. All three transfer 65,536 B.

Hold destinations at 262,144 / 65,536 / 524,288 B. **851,968 B** is the exact sum. The nearest valid neighbors differ by 256 B. Below it a shared cursor serves all destinations. At and above it each source partition mirrors its destination. The extra 256 B is unused. RTX times in µs.

| Work | Staging B | Occupied % | Requests → copies | CPU median / P95 / P99 | GPU copy median / P95 / P99 | Peak B |
| --- | --- | --- | --- | --- | --- | --- |
| contiguous | 851,712 | 7.69 | 8192 → 1 | 83.5 / 93.4 / 96.5 | 3.1 / 3.1 / 3.1 | 204,980 |
| contiguous | 851,968 | 7.69 | 8192 → 1 | 84.1 / 92.1 / 101.6 | 3.1 / 3.1 / 3.1 | 204,980 |
| contiguous | 852,224 | 7.69 | 8192 → 1 | 83.9 / 93.2 / 96.4 | 3.1 / 3.2 / 3.2 | 204,980 |
| interleaved | 851,712 | 7.69 | 8192 → 8192 | 6577.9 / 6843.6 / 8842.0 | 6570.5 / 6627.2 / 6648.8 | 729,204 |
| interleaved | 851,968 | 7.69 | 8192 → 2 | 93.7 / 99.8 / 115.4 | 3.9 / 3.9 / 4.1 | 237,812 |
| interleaved | 852,224 | 7.69 | 8192 → 2 | 93.1 / 99.6 / 116.3 | 3.9 / 3.9 / 4.1 | 237,812 |
| sparse | 851,712 | 15.39 | 8192 → 8192 | 7419.1 / 7640.9 / 9912.4 | 7435.4 / 7477.9 / 7487.1 | 794,732 |
| sparse | 851,968 | 15.38 | 8192 → 8192 | 7412.8 / 7954.4 / 8644.8 | 7438.7 / 7491.1 / 7496.4 | 794,732 |
| sparse | 852,224 | 15.38 | 8192 → 8192 | 7435.0 / 7876.2 / 8749.8 | 7431.2 / 7481.6 / 7515.1 | 794,732 |
| Grid 1024 | 851,712 | 76.95 | 7168 → 3072 | 3547.1 / 3805.6 / 3869.6 | 3470.2 / 3484.2 / 3500.8 | 1,794,252 |
| Grid 1024 | 851,968 | 70.19 | 7168 → 3 | 845.9 / 885.5 / 898.5 | 32.0 / 41.6 / 42.7 | 1,552,780 |
| Grid 1024 | 852,224 | 70.17 | 7168 → 3 | 831.9 / 861.9 / 939.4 | 32.0 / 39.3 / 41.1 | 1,552,780 |

The transition eliminates source fragmentation only. Radeon interleaved went from 9,161 to 6.08 µs of copy work. The sparse case still transfers exactly the initialized words. Readback checks all eight preserved bytes per stride, including the final gap, after priming every slot with 0xcd. Padding cannot be used to overwrite another owner's data.

Original 6B budgets below are paired within each comparison. Direct versus bulk uses 1 MiB staging and the above destinations. Shared versus conditional uses 2 MiB staging and 256/2,048/512 KiB destinations, providing scratch but preventing full mirroring. Each cell compares two RTX strategies in µs. Bulk reserves equal vertex and index writes together on the grid, with separate typed matrix reservations.

| Work | Reserve direct → bulk | CPU direct → bulk | Copies shared → conditional | Decision + repack¹ | CPU shared → conditional | GPU copy shared → conditional |
| --- | --- | --- | --- | --- | --- | --- |
| contiguous | 35.16 → 6.99 | 83.82 → 56.13 | 1 → 1 | 0.02 + 0.00 | 83.44 → 83.44 | 3.10 → 3.10 |
| interleaved | 36.40 → 7.26 | 93.86 → 65.85 | 8192 → 2 | 13.30 + 28.47 | 6562.49 → 124.86 | 6568.35 → 3.90 |
| sparse | 42.05 → 8.52 | 7416.40 → 7436.36 | 8192 → 8192 | 0.06 + 0.00 | 7405.14 → 7392.20 | 7440.67 → 7424.54 |
| Grid 4 | 0.13 → 0.14 | 794.02 → 806.35 | 12 → 12 | 0.07 + 0.00 | 794.05 → 790.28 | 32.86 → 32.64 |
| Grid 64 | 1.01 → 0.71 | 792.31 → 789.76 | 192 → 3 | 0.37 + 9.49 | 866.39 → 803.91 | 215.97 → 30.21 |
| Grid 1024 | 16.37 → 10.17 | 831.21 → 832.07 | 3072 → 3 | 4.99 + 20.82 | 3575.39 → 875.61 | 3467.55 → 31.42 |

¹ The two figures are separate medians. Direct and bulk need zero repacking. The interleaved repack moves 65,536 B into the suffix and occupies 131,072 B of extra log scratch. Grid repacking moves 532,480 B before reserving 65,536 B of tables. It uses 3,072 / 49,152 B of extra log scratch for 64 / 1,024 groups. At four groups nine saved commands do not meet the 6B condition. Bulk reservation reduces lock and metadata work, but the improvement can disappear under replay or genuine destination fragmentation.

### Repacking crossover

Alternate dense storage and vertex writes. Each destination receives half the payload. Keep 16 MiB staging and 8/1/8 MiB destinations fixed. Compare untouched shared placement, forced packing and the [6B condition](#placement-and-coalescing-decisions). The condition requires dense destinations, space for both images and at least 64 saved commands. It selects 128 and 1,024 requests in this sweep. Packing emits two regions and copies the full payload a second time on the host. The extra log uses 64 B to 16 KiB. At 8 MiB the two mapped images fill the entire slot.

Each row compares shared with **forced** repacking so the cost is visible even where the condition declined. Serialized latency in µs, CPU repack in continuous µs, completed FPS change in percent for both runs. Positive means packing sustained more frames.

| Payload | Requests | RTX repack | RTX GPU copy shared → packed | RTX latency shared → packed | RTX FPS Δ % | Radeon FPS Δ % |
| --- | --- | --- | --- | --- | --- | --- |
| 64 KiB | 4 | 0.9 | 5.50 → 3.97 | 71.19 → 70.99 | +77.2 / +67.7 | -2.5 / +0.1 |
| 64 KiB | 16 | 0.9 | 15.42 → 3.97 | 88.22 → 71.60 | +321.3 / +303.1 | +23.5 / +42.8 |
| 64 KiB | 64 | 1.0 | 55.17 → 3.90 | 155.87 → 71.82 | +459.3 / +466.1 | +291.6 / +288.7 |
| 64 KiB | 128 | 1.2 | 109.09 → 3.90 | 239.22 → 72.66 | +868.8 / +906.0 | +621.7 / +477.3 |
| 64 KiB | 1024 | 4.0 | 1094.94 → 3.90 | 1622.28 → 84.68 | +4844.4 / +4409.1 | +3199.1 / +3405.6 |
| 1 MiB | 4 | 50.7 | 56.90 → 43.42 | 139.14 → 157.30 | -13.5 / -14.1 | -22.8 / -23.2 |
| 1 MiB | 16 | 51.5 | 54.02 → 43.36 | 144.52 → 151.70 | -15.0 / -20.0 | -1.2 / -4.0 |
| 1 MiB | 64 | 53.5 | 99.04 → 45.09 | 213.09 → 158.74 | +65.0 / +65.4 | +62.9 / +63.5 |
| 1 MiB | 128 | 52.9 | 148.51 → 44.93 | 289.24 → 151.87 | +108.9 / +111.0 | +150.2 / +155.3 |
| 1 MiB | 1024 | 38.8 | 1120.93 → 44.99 | 1639.10 → 162.65 | +1191.3 / +1232.9 | +1212.9 / +1173.7 |
| 8 MiB | 4 | 133.5 | 319.10 → 299.49 | 461.57 → 589.83 | -27.0 / -27.4 | -26.8 / -26.6 |
| 8 MiB | 16 | 134.5 | 410.82 → 300.58 | 573.45 → 582.75 | -14.6 / -15.7 | -26.4 / -29.5 |
| 8 MiB | 64 | 140.6 | 359.97 → 300.77 | 525.96 → 661.53 | -25.7 / -25.9 | -2.7 / -5.8 |
| 8 MiB | 128 | 141.8 | 424.22 → 300.77 | 622.91 → 614.56 | -14.2 / -14.3 | +45.7 / +13.4 |
| 8 MiB | 1024 | 185.3 | 1436.19 → 307.52 | 2073.66 → 621.40 | +148.1 / +167.6 | +227.7 / +235.6 |

The first tested count improving both latency and throughput in both runs on both devices was 16 at 64 KiB, 64 at 1 MiB and 1,024 at 8 MiB. These are observations at discrete points. At 8 MiB and 128 writes the conditional policy itself reduced RTX throughput 17.0 / 17.2% despite slightly lower serialized latency. Radeon throughput improved 45.2 / 15.9%. Even two unchanged copy plans can vary significantly in a short throughput run. Keep repacking experimental. A count alone cannot represent bytes, spare space, memory type and submission cadence.

### Changing source budgets

The exact manifest alternates balanced demand (1 MiB each) with vertex, index then storage dominant frames (2 MiB for one and 256 KiB for each other). Repeat that four-frame cycle 25 times and end balanced. Both policies use 64 aligned writes per destination in round-robin order, the same 3 MiB mapping and three 2 MiB destination budgets. Retained source capacity is 9 MiB and GPU capacity 18 MiB across slots. No repacking. After slot retirement and before writing, fixed placement tests three 1 MiB quotas. On a partition allocation failure it records the rejection and executes the original shared cursor for all 192 writes. Adaptive placement computes exclusive source bases from the known extents. It requires no prediction. Both can place balanced frames in three copies.

Each fixed series rejected 75 of 101 partition plans, all on 2.5 MiB frames with 512 KiB total slack. Adaptive rejected zero. No backend allocation failed and no frame was dropped. Both averaged 389,323 B unused with 100% peak utilization. Median budget selection took 30–40 ns including the clock boundary. Completion intervals and latency in µs. A spike exceeds twice that group's median interval or latency. Maxima include spikes.

| GPU | Budget | Completed FPS / repeat | Completion median / P95 / P99 | Latency median / P95 / P99 | Continuous spikes / worst µs |
| --- | --- | --- | --- | --- | --- |
| RTX | fixed | 4,000.8 / 3,986.9 | 264.7 / 274.0 / 486.8 | 432.0 / 471.1 / 531.1 | 1 / 1438 |
| RTX | adaptive | 6,832.4 / 7,145.7 | 132.1 / 169.5 / 182.8 | 209.5 / 243.4 / 267.8 | 1 / 1396 |
| AMD | fixed | 3,114.2 / 3,125.0 | 362.6 / 371.8 / 665.0 | 499.8 / 799.4 / 908.7 | 1 / 1426 |
| AMD | adaptive | 6,780.8 / 6,736.0 | 130.0 / 156.8 / 197.7 | 178.3 / 216.6 / 237.1 | 1 / 1423 |

All four continuous comparisons retained a large outlier, including with adaptive quotas. Neither serialized repeat had a twofold spike. Use known demand to group reservations before publishing writes. This test assumes an exact manifest and measures the price of falling back to interleaved shared writes. It does not justify changing the allocator for unknown counts, resizing an in-flight buffer or adopting a historical predictor.

### Planning the sealed suffix

The compiler already guarantees one aligned allocation, complete 16-byte records, joined writers and a frozen revision. The old planner rediscovered contiguity by scanning every table. The new planner takes the first offset and the exact useful-byte delta, and checks both source and destination adjacency to the final producer. No new retained metadata. Reference mode, logical requests, per-table backend coverage, binding and revision checks, failure rollback and pin lifetimes remain unchanged. RTX continuous before and after, in µs, each cell showing both runs.

| Work | Tables | Planning before | Planning after | Compile before | Compile after |
| --- | --- | --- | --- | --- | --- |
| unique full | 100000 | 141.59 / 142.11 | 0.17 / 0.20 | 3,192.67 / 3,192.78 | 3,034.62 / 3,029.94 |
| unique static | 100000 | 141.53 / 140.64 | 0.09 / 0.10 | 2,840.30 / 2,831.95 | 2,681.45 / 2,693.27 |
| mixed full | 20204 | 28.61 / 28.25 | 0.10 / 0.13 | 1,973.79 / 1,918.75 | 1,901.81 / 1,905.39 |
| materials full | 256 | 0.50 / 0.49 | 0.10 / 0.11 | 842.38 / 811.01 | 809.56 / 814.98 |
| identical full | 1 | 0.12 / 0.14 | 0.10 / 0.11 | 657.76 / 686.01 | 664.33 / 659.01 |
| contiguous direct | 0 | 11.95 / 11.87 | 11.85 / 12.00 | 12.34 / 12.26 | 12.26 / 12.43 |

Keep the sealed-span planner. Unique compilation fell by about 5% in both runs. Physical copies, T2 size, transferred bytes and occupied memory did not change. Mixed is a smaller win. A single table offers little opportunity. An [early version](vrx-6g2/noninline-standard.csv) let GCC outline the physical-copy helper, raising contiguous planning from 11.43 to 21.55 µs in the standard suite. Marking that private helper inline restored the repeated control range. Individual planning intervals below a microsecond are sensitive to clock overhead.

### 6G.2 verification and comparison

All eight CPU suites passed with warnings as errors, including the [new source and destination gap tests](../tests/vrx_coalesce.c), exact capacity, an invalid interior table mapping, stale revisions, overflow, worker failure, rollback and retry. The [planning suite](../tests/vrx_planning.c) retains shuffled worker completion and byte comparisons. All 32 standard T2 streams from trial zero matched the [6F hashes](vrx-6f/replay.sha256). The [808 extended trials](vrx-6g2/extended.csv) and [summary](vrx-6g2/extended-summary.csv) passed.

Run the [shared commands](../vendor/vrx/README.md#tests), `bash tests/vrx_baseline.sh --extended`, `bake run apps/demo1 -- --frames 4`, `bash tests/vrx_baseline.sh --gpu`, `--gpu-scaling` and `--uploads` with fresh directories. Both Bake rebuilds, standalone installed headers, demo and README example compilation, four demo frames and 480,000 equal demo pixels passed. The [twelve paced frames](vrx-6g2/demo.csv) measured 8,544 ns GPU and 16.59 ms CPU medians including startup, versus 8,848 ns / 15.86 ms in 6G.1. Clang 19 warnings and static analysis on changed units, clang-format, Bash syntax, strict mypy, SPIR-V validation, ASan, UBSan, leak detection, Doxygen and seven Mermaid renders passed.

The [final scaling series](vrx-6g2/scaling/samples.csv) and [summaries](vrx-6g2/scaling/percentiles.csv) retained counts and footprints of all 8,080 original-harness observations. The first continuous unique 100k compile median moved from 3.192 to 3.039 ms. All 6,060 [direct 6B samples](vrx-6g2/uploads/samples.csv) retained counts and footprints. In [probed run two](vrx-6g2/uploads/percentiles.csv) contiguous CPU moved from 64.62 to 65.40 µs with unchanged 5.312 µs GPU. For the new upload suite, readbacks compare every written byte, zero tails, sparse sentinels, absolute instance indices and all record words. All rendered groups check expected centers and 480,000 reference pixels. Static groups use the matching full-frame reference. Only selected frames are downloaded. The checker reconciles every measured and warm-up frame with native counts.

Standard one-worker optimized CPU in ns, five trials except short pair controls. The 22 shared [M1](vrx-baseline.csv) rows agree on draws, instances and useful payload. All 32 rows retain [M5](vrx-milestone-5.csv) counts, T1 and T2. The existing extra 12 peak bytes in optimized mixed 16 MiB remain. All [6G.1](vrx-6g1/standard.csv), [unchanged](vrx-6g2/unchanged-standard.csv) and [final](vrx-6g2/standard.csv) counts and peaks agree.

| Scene | M1 | M5 | 6G.1 | Unchanged | Final |
|---|---:|---:|---:|---:|---:|
| Empty | 160 | 632 | 641 | 641 | 641 |
| One draw | 350 | 872 | 821 | 831 | 821 |
| Identical | 3,243,440 | 4,338,200 | 2,163,606 | 2,096,120 | 2,212,267 |
| Unique | 7,354,486 | 7,606,117 | 4,453,750 | 4,312,235 | 4,186,109 |
| Materials | 3,996,490 | 5,942,062 | 2,344,024 | 2,244,578 | 2,324,467 |
| Contiguous | 27,691 | 67,697 | 51,246 | 48,590 | 49,693 |
| Shared interleaved | — | 104,455 | 91,391 | 88,927 | 91,271 |

Identical rose 5.5% and materials 3.6% from the short unchanged run. The two longer full-frame compile comparisons above move in both directions. Keep those controls for [integrated regression checks](../TODO.md#6g6-integrated-regression-evaluation). Single-worker small writes still exceed M1 CPU despite the reduction in bytes. Compare against the original [measurement boundaries](#sources-and-measurement-boundaries).

For [6G.3](../TODO.md#6g3-scheduling-backend-replay-and-application-contention), retain the full and resident unique cases, equal native work and both timestamp domains. Measure direct SDL recording against VRX replay with the same geometry and bindings. Retain the shared sparse case to distinguish replay, queue saturation and slot waits. Replay code was untouched here.

## Milestone 6G.3A backend replay and validation

**Most of the increase with unique geometry also occurs in direct SDL recording.** On the RTX 5080, changing vertex and index offsets raised recording cost with draw count even without a T2 interpreter. Fixed bindings showed little change. Preserve validation and the current replay path. The evidence supports measuring ways to reduce physical binding work before rewriting dispatch.

### Reproducing the replay comparison

2026-12-16 on `4e2589c` plus the test changes, same [RTX host, SDL Vulkan, flags and slot budgets](#reproducing-the-upload-measurements). Run from the repository root with fresh directories.

```sh
bash tests/vrx_baseline.sh --gpu-replay /tmp/replay
VRX_REPLAY_AUDIT=1 bash tests/vrx_baseline.sh --gpu-replay /tmp/bindings
```

[12,726 measured frames](vrx-6g3a/samples.csv.gz) and [nearest-rank medians, P95 and P99](vrx-6g3a/percentiles.csv) cover 126 groups of 101. The [runner](../tests/vrx_gpu_staging.c) uses two checked frames and three warm-ups before each group. It checks all 480,000 pixels against the first reference in each pair, expected triangle centers, buffer contents and instance records before timing and on the last frame outside its timer. Sparse readback checks payloads, padding and untouched sentinels. The [checker](../tests/vrx_gpu_replay.py) reconciles every frame including warm-ups with Vulkan copy regions, bytes, draws and instances. The separate [binding audit](vrx-6g3a/bindings.csv) adds Vulkan pipeline, descriptor set, vertex and index counters for one forward sweep, checking five optimized frames per group. Discard its timings.

Ordinary processes run serialized, continuous, continuous, serialized. Run 2 reverses each geometry pair and the continuous sweep reverses both size and recording path order. State order stays fixed. Two additional continuous processes repeat the five staging controls with validation probes. Use [6G.2 timing boundaries](#reproducing-the-upload-measurements). Cadence applies only to continuous runs and current completion waits only to serialized runs. No presentation or concurrent simulation. CPU clocks and scheduling can vary. The host denied `perf stat -e cache-misses true` with `perf_event_paranoid=4`. These data cannot distinguish cache effects, SDL allocation behavior or driver costs.

### Geometry residency and queue waits

100k inputs, continuous medians in ms except serialized latency. Slashes separate runs. Fill excludes reservation and T1. GPU copy sits inside whole-buffer timestamps. See the [original pairs](#resident-geometry-and-dynamic-updates) for the identical resource budgets and 6.6 MB resident allocation.

| Geometry | Fill | T1 | Replay | CPU through submit | GPU copy / whole (run 1) | Latency |
|---|---:|---:|---:|---:|---:|---:|
| Identical full | 1.143 / 1.245 | 1.338 / 1.349 | .006 / .007 | 3.544 / 3.641 | .514 / .572 | 3.939 / 3.983 |
| Identical resident | .706 / .789 | 1.360 / 1.367 | .004 / .005 | 3.107 / 3.208 | .283 / .341 | 3.569 / 3.487 |
| Unique full | .904 / .991 | 1.351 / 1.353 | 14.824 / 15.936 | 22.835 / 24.074 | .435 / 2.231 | 25.175 / 25.253 |
| Unique resident | .582 / .690 | 1.373 / 1.382 | 14.874 / 15.376 | 21.926 / 22.748 | .216 / 2.012 | 24.598 / 24.167 |

Residency again reduced fill, copy and total CPU. The earlier roughly 0.3 ms T1 gap shrank to 18–29 µs in continuous runs. Replay differences changed sign. Both unique paths issued 100k draws, 200,002 T2 buffer bindings and one pipeline and sampler selection. Identical used one draw and four buffer bindings. Physical copies fell from three to one.

Shared sparse issued 8,192 uploads for 65,536 transferred bytes. In run 1, continuous replay took 3.312 ms, submission .219 ms and prior slot wait 3.890 ms. GPU copy took 7.588 ms of 7.592 ms whole, close to the 7.597 ms completion interval. Serialized replay took 3.224 ms with a .4 µs slot wait and 7.604 ms current wait. This queue was transfer limited. Unique full spent only 3.4 µs on slot reuse with a 22.838 ms completion interval, leaving the GPU idle between submissions.

### Direct SDL recording

The [direct loop](../tests/vrx_direct_sdl.h) derives three uploads and the storage base from producer ranges, then records the clear, bindings, uniform pushes and indexed draws without traversing T2. Both paths still record T1, compile, validate and submit normally. Compare only the replay interval for recording overhead. Strict ordering and disabled merging preserve one draw per transform. Fixed uses one mesh, material and pipeline. Geometry changes both offsets, material varies one texture among 256, and pipeline alternates two equivalent pipeline objects, forcing all bindings to be reissued. Each case uploads 146 bytes per input and uses the same shaders. At 100k, pipeline changes produced 400k T2 buffer binds but Vulkan recorded one vertex bind and 100k index binds on both paths. All four cases bound 400k descriptor sets.

Geometry replay in **ns per draw** including pass and copy recording. Tails are frame times divided by physical draws.

| Draws | VRX median / P95 / P99 | SDL median / P95 / P99 | Reverse VRX / SDL medians |
|---:|---:|---:|---:|
| 1k | 102.6 / 122.7 / 143.1 | 96.3 / 106.8 / 121.3 | 112.5 / 102.3 |
| 10k | 104.2 / 119.7 / 126.6 | 95.1 / 98.2 / 102.3 | 113.5 / 104.8 |
| 25k | 113.8 / 124.9 / 130.7 | 102.5 / 109.0 / 112.4 | 121.0 / 111.2 |
| 50k | 123.7 / 130.1 / 138.1 | 113.4 / 116.9 / 122.1 | 135.1 / 123.7 |
| 75k | 135.9 / 140.6 / 142.7 | 126.7 / 133.3 / 137.8 | 147.0 / 136.7 |
| 100k | 149.7 / 158.9 / 164.6 | 137.6 / 144.5 / 147.9 | 160.2 / 148.1 |

The [6G.1](#scaling-interpretation-and-limits) 87→148 ns trend recurs with a higher starting point. The strict sweep follows 100k controls and changes grid dimensions and ordering policy. Within this sweep direct SDL rises by 41.3 / 45.8 ns versus VRX by 47.1 / 47.7 ns. The gap at 100k is about 1.21 ms per frame in both orders. Fixed went from 69.8 / 69.2 to 68.5 / 66.2 ns (VRX / SDL, first run), material from 191.2 / 180.4 to 203.1 / 190.3 and pipeline from 340.2 / 317.9 to 570.9 / 549.5. Reverse 100k pipeline measured 573.9 / 589.0, so its path ranking is unstable. The comparison includes differences in loop and resource lookup costs. It cannot isolate opcode decoding alone.

### Validation cost and probe overhead

The [validator](../vendor/vrx/src/backend/sdlgpu/validate.c) clocks each successful command from header decode through checks. Pass includes copy and render begin/end. Bindings include material selection, samplers and uniform pushes. Run 1 continuous unique full medians follow. Total divided by count gives the instrumented average per command.

| Class | Count | Total ns | ns per command |
|---|---:|---:|---:|
| Upload | 3 | 101,460 | 33,820 |
| Pass | 4 | 180 | 45 |
| Binding | 300,005 | 7,679,754 | 25.6 |
| Draw | 100,000 | 2,794,826 | 27.9 |

The storage upload checks 100,001 logical requests. Resident unique still spent 98,394 ns on its single copy. Sparse spent 278,314 ns on 8,192 independent uploads (34 ns each). The single identical draw checked 100k records in 361,687 ns. Command count alone misses both forms of nested work.

Ordinary versus instrumented validation in ms was 2.647 → 20.060 for unique full, 2.346 → 19.859 for resident unique, .066 → .522 for sparse and .358 → .363 for identical full. Clock reads and accumulation dominate short commands. The outer timer includes bookkeeping outside individual intervals. Use ordinary totals for budgeting and keep per-command probes out of normal builds. No checks were relaxed.

### Replay regression checks

The [unchanged](vrx-6g3a/unchanged.csv), [final](vrx-6g3a/standard.csv) and [6G.2](vrx-6g2/standard.csv) standard series matched all 32 rows on counts, useful and transferred bytes, T1, T2 and peak. Optimized single-worker identical / unique CPU in ms was 3.243 / 7.354 in [M1](vrx-baseline.csv), 2.212 / 4.186 in 6G.2, 2.101 / 4.132 before and 2.176 / 4.490 after. The five-trial unique increase and second-run GPU replay drift warrant the [6G.6 repeat](../TODO.md#6g6-integrated-regression-evaluation). Normal library code is unchanged.

Both Bake rebuilds, installed header comparison and compilation, four demo frames, all eight warnings-as-errors suites, 808 extended trials, instrumented backend rejection tests, 480,000 equal demo pixels and twelve timestamped frames passed. Use the [shared commands](../vendor/vrx/README.md#tests), `bash tests/vrx_baseline.sh --extended`, `bash tests/vrx_baseline.sh --gpu` and `bake run apps/demo1 -- --frames 4`. Clang 19 syntax and warnings, clang-format, Bash syntax and strict mypy on both changed Python files passed.

## Milestone 6G.3B parallel scheduling and Flecs contention

**Keep automatic dispatch available alongside inline compilation.** With a fast pool, four workers still paid off at 16,384 random packets under load. An extra 20 µs per dispatch usually reversed the median result there. Neither sampler complexity nor estimated bytes consistently justified earlier emission. In the mixed GPU scene, limiting compilation to two workers improved concurrent throughput despite slower compilation.

### Reproducing the contention measurements

2026-12-16 on `0ff34fc` plus test changes. Ryzen 7 7800X3D, eight cores and 16 hardware threads, Linux, GCC 15.3, SDL 3.5.0, Vulkan, RTX 5080 driver 620.73.04. GNU C11, `-O2`, pthreads, warnings as errors for the harness. No thread pinning. Flecs 4.2.0 distribution at `fa6554710d0ddf8b87282aadcad574202493f580`, compiled with `FLECS_NDEBUG`. Use fresh directories from the repository root.

```sh
# Before the harness changes
bash tests/vrx_baseline.sh > /tmp/unchanged.csv
bash tests/vrx_baseline.sh --emission /tmp/control

# With the scheduling fixtures
export FLECS_DIR=../flecs
bash tests/vrx_baseline.sh --scheduling /tmp/cpu
bash tests/vrx_baseline.sh --gpu-scheduling /tmp/gpu
bash tests/vrx_baseline.sh > /tmp/standard.csv
```

The [runner](../tests/vrx_schedule_runs.py) brackets each series with two seconds of simulation alone. Rendering order is idle, busy, busy, idle. Busy means a separate [Flecs process](../tests/vrx_simulation.c) running without pacing on eight threads. After 100 warm-up ticks it signals readiness. One multithreaded system accelerates 100k entities toward the origin, integrates positions and writes 4×4 matrices each tick. On shutdown it checks all velocities, positions and matrices against scalar integer trajectories for 64 starting speeds. No ECS data enters VRX. This tests CPU competition across pools. It excludes shared task queues, scheduling dependencies and extraction.

[CPU samples](vrx-6g3b/cpu/) and [GPU samples](vrx-6g3b/gpu/) include `ticks-{alone,busy}-{1,2}.csv.gz`. The [checker](../tests/vrx_scheduling.py) uses nearest ranks. Tick duration brackets only `ecs_progress`. Rates include logging, polling and scheduling gaps. Whole-process busy rates include renderer setup and untimed checks. GPU group rates count only ticks fully inside the monotonic interval from the last warm-up submission to the last measured submission. CPU trials interleave policies, so the [CPU simulation totals](vrx-6g3b/cpu/simulation.csv) cover the entire sweep. To regenerate summaries, copy each directory to scratch, decompress only the GPU `*.log.gz` files and run `python3 -B tests/vrx_scheduling.py DIR` with `--gpu` for the GPU directory. The archived logs keep device and paired frame lines.

### Dispatch latency and imbalance

The [sealed fixture](../tests/vrx_parallel.c) retains [6E timing and replay checks](#parallel-measurement-method). Each of the [first idle](vrx-6g3b/cpu/idle-1.csv.gz), [first busy](vrx-6g3b/cpu/busy-1.csv.gz), [second busy](vrx-6g3b/cpu/busy-2.csv.gz) and [second idle](vrx-6g3b/cpu/idle-2.csv.gz) sweeps contains 39,116 observations in 316 groups. Rotate strategies and lane assignments after reference and optimized checks and one warm-up per strategy. Compare poisoned and rewritten T2 and staging bytes after every compile. Test 2, 4 and 8 persistent workers and an additional four-worker pool with 20 µs of coordinator spinning before each launch. This synthetic cost consumes CPU. A blocked queue may behave differently.

[Full percentiles](vrx-6g3b/cpu/percentiles.csv) include outer wall (`cpu_ns`), process CPU, summed pool thread CPU via `pthread_getcpuclockid`, each stage, launch to first worker, last worker to return and summed longest minus shortest job per dispatch. Worker clocks bracket process clocks outside wall time and can include barrier activity. Never add nested intervals or independent percentiles. Host scheduling and adjacent strategies affect tails.

Four balanced random phases and four workers. Values in µs are automatic median / P95 / P99, first runs. [6E repeat](vrx-6e/repeat/percentiles.csv) used 101 trials throughout, before 6F and 6G.2. Compare inside a row against its own inline control for policy effects.

| Packets | Trials per group | Calls | 6E | Idle | Concurrent | Concurrent inline |
|---:|---:|---:|---:|---:|---:|---:|
| 8,192 | 101 | 0 | 140 / 168 / 175 | 104 / 125 / 146 | 106 / 169 / 174 | 106 / 162 / 176 |
| 10,922 | 101 | 0 | — | 136 / 148 / 159 | 197 / 226 / 233 | 196 / 226 / 236 |
| 10,923 | 101 | 1 | — | 129 / 152 / 193 | 143 / 210 / 219 | 145 / 236 / 244 |
| 16,383 | 501 | 1 | — | 184 / 210 / 242 | 195 / 279 / 299 | 206 / 325 / 344 |
| 16,384 | 501 | 3 | 175 / 206 / 234 | 145 / 176 / 185 | 175 / 209 / 261 | 209 / 335 / 358 |
| 65,535 | 101 | 3 | — | 462 / 588 / 600 | 555 / 624 / 655 | 801 / 1,257 / 1,339 |
| 65,536 | 101 | 4 | 535 / 719 / 725 | 463 / 606 / 668 | 489 / 604 / 631 | 784 / 1,172 / 1,273 |
| 100,000 | 101 | 4 | 750 / 985 / 1,057 | 647 / 768 / 788 | 752 / 897 / 905 | 1,255 / 1,780 / 1,974 |

Ordering starts at 8,192 packets off the largest stripe, validation and instance generation at 16,384 total, batching at 49,152 off-stripe. The inline jump at 10,922 illustrates why adjacent sizes alone cannot establish a crossover. At 16,384 the repeat idle and busy automatic results were 150 / 184 / 226 and 174 / 219 / 283. First busy launch and join totaled about 24 µs across three calls. Worker CPU was 254 µs and process CPU rose from inline 210 to 362 µs. Two and eight workers took 218 and 187 µs wall, consuming 200 and 366 µs of worker CPU.

With the slower executor, busy automatic took 238 / 277 / 351 µs and repeated at 236 / 277 / 343 versus inline medians 216 and 207. Launch alone rose to 72 µs. Even idle, delayed automatic lost 209 vs 201 and 220 vs 203. At 100k the same delayed pool still won under contention at 831 and 826 vs 1,182 and 1,165 µs. A [second full sweep](vrx-6g3b/repeat/) after simplifying the untimed record check verified another 156,464 compilations. Busy medians at 16,384 were 177 and 175 vs inline 209 and 211. The delayed case won once, 239 vs 275, and lost once, 235 vs 208. The higher inline median did not persist. Prefer inline for marginal work if the executor is expensive, then measure both on the actual pool.

- **Skew.** With 92,500 of 100k packets in one phase, four-worker automatic dispatched validation and gathering only. First busy median / P95 / P99 was 1,375 / 1,787 / 1,835 µs. Forcing all stages including both emission walks took 1,456 / 1,706 / 1,798. Imbalance grew from 69 to 899 µs, repeating at 65 vs 975. The forced median lost despite somewhat better tails.
- **Indivisible draw.** One packet owns 83,617 instances and the other 16,383 own one each. All forbid splitting. With four workers the first job owns 87,712 records and each other job owns 4,096. Automatic took 289 / 368 / 390 µs idle and 355 / 454 / 495 busy versus busy inline 396 / 615 / 648. Busy imbalance reached 91 µs and process CPU rose from 397 to 749 µs. Peak was 10,877,812 B with 327,852 B T2. [Planning tests](../tests/vrx_planning.c) also lower the limit by one and require joined rejection with the producer log intact in both modes.

### Emission policy under load

The [unchanged timed](vrx-6g3b/control/emission-on.csv.gz) and [clock-free](vrx-6g3b/control/emission-off.csv.gz) controls repeat [6F](#parallel-emission). Eight-worker 100k distinct / fragmented automatic medians were 1,392 / 1,886 µs timed, 1,376 / 1,860 clock-free and 1,350 / 1,829 in the first idle scheduling run. See [control percentiles](vrx-6g3b/control/percentiles.csv). Occupied peaks remained 29,725,252 / 28,927,916 B at 68.00 / 60.02 B T2 per draw.

Serial runs everything inline. Front uses automatic preparation and inline emission. Automatic enables parallel emission from four workers and 16,384 planned draws. Forced enables it regardless of worker budget in the stream sweep. The [test-only emission probe](../tests/vrx_estimate.h) samples 32 evenly spaced adjacent pairs from the planned batches, inside emission time. Both candidates require four workers. Complexity weights each draw by one plus half the incoming sampler count on material change and compares the extrapolation to 16,384. Bytes estimates indexed draw, offset, changed geometry, material and changed sampler runs using private command sizes, with a 512 KiB cutoff. It excludes pass edges, initial binds and copies. These are exploratory thresholds on homogeneous binding patterns. Sampling can miss irregular changes.

101 trials per group. Complete compile medians in µs. Pairs separate runs. CPU is first busy process CPU. Estimates include their own clocks and sample reads.

| Work and workers | Candidate | Idle auto → candidate | Busy auto → candidate | Busy CPU auto → candidate | First busy estimate cost |
|---|---|---:|---:|---:|---:|
| Distinct 8,192 × 4 | Bytes | 230 / 226 → 211 / 192 | 309 / 225 → 303 / 197 | 309 → 457 | 0.4 |
| Same with 20 µs extra | Bytes | 228 / 226 → 235 / 233 | 231 / 303 → 241 / 302 | 232 → 428 | 0.3 |
| Fragmented 8,192 × 8 | Complexity | 298 / 295 → 243 / 237 | 297 / 341 → 306 / 303 | 299 → 857 | 0.3 |
| Fragmented 12,288 × 8 | Complexity | 447 / 452 → 357 / 361 | 601 / 462 → 431 / 415 | 633 → 1,301 | 0.4 |
| Fragmented 12,288 × 8 | Bytes | 447 / 452 → 354 / 355 | 601 / 462 → 431 / 420 | 633 → 1,280 | 1.1 |

At 8,192 fragmented draws, complexity raised first busy P99 from 574 to 992 µs and reduced it from 564 to 482 on repeat. Earlier dispatch at 12,288 paid on eight workers but more than doubled CPU in the first busy group. The delayed four-worker case regressed from 460 to 497 µs with complexity. Keep both candidates experimental. At 100k fragmented draws with eight workers, automatic improved first busy front 3,212 / 4,614 / 4,790 to 2,106 / 2,642 / 2,903 µs while process CPU rose from 4,638 to 9,424 µs. With two workers forced emission took 4,760 and 4,669 µs vs front 3,295 and 3,406. Preserve the worker floor.

### Real frames with competing simulation

[4,848 measured frames](vrx-6g3b/gpu/frames.csv.gz), [percentiles and overlapping ticks](vrx-6g3b/gpu/percentiles.csv), [simulation totals](vrx-6g3b/gpu/simulation.csv). Use [6G.1 continuous boundaries](#reproducing-the-draw-measurements) and its single recording thread, dynamic uploads, offscreen target and independent Vulkan counters. Run 2 reverses policy order. Each group checks a serial reference and optimized image, warms three slots and measures 101 frames. Recheck the last image after timing. All 144 readbacks passed, including expected centers and byte equality against each group's reference. The checker pairs all 5,088 render submissions with native counts. No presentation or serialized latency measurement.

100k inputs, 8 MB T1 and 14.6 MB useful and transferred in three copies. Phases / mixed / unique emitted 4 / 20,204 / 100,000 draws and 332 / 1,370,452 / 6,800,204 B T2. Occupied peaks were 25.93 / 28.03 / 36.33 MB excluding pool stacks, driver and simulation. Front and auto use eight workers. Restricted uses the public policy with two workers. CPU covers begin through submission, including slot wait. FPS uses consecutive GPU completion timestamps including idle gaps. Times in ms, first run except the paired rates.

| Scene | Policy | Idle CPU | Busy compile | Busy CPU median / P95 / P99 | Busy GPU | Busy completed FPS, both orders |
|---|---|---:|---:|---:|---:|---:|
| Phases | Serial | 3.87 | .92 | 3.93 / 4.22 / 5.24 | .58 | 250.8 / 238.8 |
| Phases | Front | 3.69 | .63 | 4.04 / 4.70 / 4.83 | .58 | 243.7 / 246.8 |
| Phases | Auto | 3.66 | .66 | 3.94 / 4.63 / 4.84 | .57 | 249.8 / 244.6 |
| Phases | Restricted | 3.69 | .85 | 3.91 / 4.82 / 4.96 | .58 | 243.9 / 243.6 |
| Mixed | Serial | 7.53 | 1.94 | 7.53 / 10.98 / 11.40 | .84 | 121.4 / 118.4 |
| Mixed | Front | 7.65 | 1.79 | 8.39 / 10.43 / 10.88 | .87 | 114.7 / 115.5 |
| Mixed | Auto | 7.50 | 1.59 | 8.14 / 10.02 / 10.51 | .86 | 119.3 / 116.9 |
| Mixed | Restricted | 7.57 | 1.87 | 7.71 / 10.31 / 12.42 | .86 | 123.7 / 126.3 |
| Unique | Serial | 23.34 | 3.04 | 23.63 / 31.49 / 33.19 | 2.16 | 39.8 / 38.2 |
| Unique | Front | 22.52 | 2.45 | 24.17 / 31.85 / 33.88 | 2.16 | 39.3 / 38.8 |
| Unique | Auto | 21.78 | 1.56 | 23.39 / 32.23 / 33.46 | 2.17 | 40.9 / 40.3 |
| Unique | Restricted | 22.95 | 2.89 | 23.46 / 31.96 / 33.02 | 2.16 | 40.2 / 40.2 |

In the first busy unique group, serial → automatic recording held at 1.41 ms, validation rose 2.69 → 2.78 and replay 15.22 → 15.69. Automatic submission took 12.6 µs, prior slot wait 3.0 µs. The [6G.3A full unique control](#geometry-residency-and-queue-waits) had 1.35 ms recording and 14.82 ms replay in its first continuous run. Small changes in replay can absorb compile savings. Mixed replay rose 2.06 → 2.42 ms. Restricted improved mixed throughput in both orders but lost first-run P99 to automatic. Four physical draws never trigger parallel emission, so front and auto there expose run variability.

Alone the simulation took 84.9 / 89.8 / 104.5 µs median / P95 / P99 over 23,249 ticks and 83.6 / 88.9 / 103.3 over 27,498. During automatic rendering, first-run tick distributions in µs were 85.4 / 163.8 / 286.9 for phases (4,175 ticks), 85.3 / 99.1 / 248.7 for mixed (9,324) and 85.1 / 90.3 / 126.8 for unique (28,468). Repeat P99 was 277, 249 and 138 µs. Phase rendering also raised tick P99 to 278 and 282 µs with serial compilation. The shorter frames compete more frequently. The data cannot isolate cache, memory bandwidth, CPU frequency or scheduler effects. Size pools against both jobs' tails and completed frames.

### Scheduling regression checks

The [unchanged](vrx-6g3b/unchanged.csv), [final](vrx-6g3b/standard.csv) and [6G.3A](vrx-6g3a/standard.csv) standard runs agree on counts, traffic, T1, T2 and peak for all 32 rows. All 22 shared [M1](vrx-baseline.csv) rows match on inputs, draws and instances. Optimized single-worker identical / unique CPU in ms was 3.243 / 7.354 in M1, 2.176 / 4.490 in 6G.3A, 2.100 / 4.136 before and 2.153 / 4.201 after. Final unique recording / compilation was 13.81 / 28.18 ns per input. Five trials cannot settle the [6G.6 regression questions](../TODO.md#6g6-integrated-regression-evaluation).

Both Bake rebuilds, installed header comparison and consumer compilation, four demo frames, the eight CPU suites, 808 extended trials, 480,000 matching demo pixels and twelve timestamped frames passed. Use the [shared commands](../vendor/vrx/README.md#tests), `bash tests/vrx_baseline.sh --extended` and `bake run apps/demo1 -- --frames 4`. Clang 19 warnings and syntax, clang-format, Bash syntax and strict mypy passed. No production code or execution contract changed.

## Milestone 6G.4 mixed scenes and rendering policies

**Both geometry bindings cost time on the packed grid.** Keep zero-offset VRX draws until the compiler and backend can preserve shader-visible indices and validate the addressed ranges. Keep state-first opaque ordering as the default. Explicit depth bands paid off when they removed expensive fragment work. The existing per-phase and per-interval batching checks recovered most of the shared-geometry gain in mixed frames.

### Reproducing the policy experiments

2026-12-16 on `3b3e012` plus the test changes. Same [RTX 5080, driver 620.73.04, Ryzen 7 7800X3D, SDL Vulkan, GCC and build flags](#reproducing-the-draw-measurements). No fixed clocks or presentation. Run from the repository root with fresh output directories.

```sh
# Unchanged source
bash tests/vrx_baseline.sh > /tmp/unchanged.csv
bash tests/vrx_baseline.sh --overdraw /tmp/unchanged-depth
bash tests/vrx_baseline.sh --gpu-replay /tmp/unchanged-replay

# Policy experiments
bash tests/vrx_baseline.sh --depth-policies /tmp/depth
bash tests/vrx_baseline.sh --gpu-policies /tmp/policies
bash tests/vrx_baseline.sh --gpu-policies /tmp/repeat
```

[Unchanged depth samples](vrx-6g4/unchanged-depth/samples.csv) and [tails](vrx-6g4/unchanged-depth/percentiles.csv) reproduce the [6D control](#depth-buckets-and-gpu-checks). The complete [unchanged replay series](vrx-6g4/unchanged-replay/samples.csv.gz) and [summaries](vrx-6g4/unchanged-replay/percentiles.csv) include both direct and VRX paths. The new [policy fixture](../tests/vrx_gpu_policies.h) and [checker](../tests/vrx_gpu_policies.py) cover 4,848 measured frames per sweep, split between 1,616 direct and 3,232 mixed frames. See [first samples](vrx-6g4/policies/samples.csv.gz), [first percentiles](vrx-6g4/policies/percentiles.csv), [repeat samples](vrx-6g4/repeat/samples.csv.gz) and [repeat percentiles](vrx-6g4/repeat/percentiles.csv). The first sweep checked eligibility on the optimized verification frame and repeated it as group metadata. The repeat counts eligible packets after every submission and strengthens the independent address audit below.

All new groups have one reference and one optimized image check, three warm-ups, 101 continuous samples and a final readback after timing. Use nearest ranks 51, 96 and 100. Compare full images within each workload, including all binding or batching alternatives. One encoder, inline compilation and three fenced slots. CPU measures begin through submission including slot waits. Replay includes recording uploads and the render pass. GPU timestamps include uploads and rendering and can overlap CPU. Completed FPS uses consecutive GPU end timestamps including idle gaps. Native region, byte, draw and instance counts matched throughout. Validation, ordering and batching within compilation are nested timings. Backend validation is separate. Report occupied working bytes from VRX, excluding fixture arrays, attachment storage, retained capacity and driver allocations.

### Vertex and index rebinding

Use the [direct SDL loop](../tests/vrx_direct_sdl.h) on the same unique 100 × 10 or 400 × 250 grid as [6G.3A](#direct-sdl-recording). Strict sequence, one transform and uniform push per draw, no combining, one material, one pipeline and three uploads totaling 146 B per input. The first mesh is at the current slot's upload offset. Mesh j advances by 60 vertex bytes and 6 index bytes. Each fixed binding instead advances the corresponding draw argument by 3j elements. All four cases still build and validate the same T2, including 200,002 buffer bindings at 100k. This measures replacing only replay. T2 remains 6,800,204 B and peak 36,331,528 B at 100k.

The [separate audit](vrx-6g4/policies/bindings.csv) and [repeat](vrx-6g4/repeat/bindings.csv) check five direct frames per group and their VRX references. The [Vulkan probe](../tests/vrx_gpu_time.c) checked effective addresses relative to the first binding, then against the actual upload destinations and buffer identities in the repeat. Every mesh has the same local triangle indices, so image comparison alone would miss a stale first index. Each frame bound one pipeline and four descriptor sets per draw. Each changing buffer had N native binds and each fixed buffer had one. Audit timings are excluded.

The first run increases size, then the second process reverses both size and policy order. Forward / reverse medians from the first sweep. Replay tails divide whole-frame recording times by draw count.

| Draws | Rebind | Replay ns/draw | Replay P99 ns/draw | CPU µs | GPU µs |
|---:|---|---:|---:|---:|---:|
| 1k | Both | 81.7 / 90.8 | 107 / 102 | 169 / 180 | 32.4 / 59.4 |
| 1k | Vertex | 74.3 / 81.0 | 159 / 96 | 163 / 171 | 31.1 / 54.0 |
| 1k | Index | 68.5 / 77.1 | 86 / 85 | 157 / 167 | 26.9 / 56.1 |
| 1k | Neither | 56.0 / 67.4 | 67 / 76 | 146 / 157 | 26.3 / 51.1 |
| 100k | Both | 131.1 / 140.3 | 155 / 149 | 21,521 / 22,317 | 2,172 / 2,175 |
| 100k | Vertex | 106.0 / 105.8 | 154 / 113 | 18,835 / 18,770 | 2,038 / 2,028 |
| 100k | Index | 101.1 / 100.8 | 108 / 106 | 18,320 / 18,275 | 1,629 / 1,621 |
| 100k | Neither | 67.1 / 55.1 | 73 / 59 | 14,949 / 13,751 | 1,559 / 1,557 |

Unchanged direct SDL with both bindings measured 97.0 / 97.7 ns at 1k and 138.8 / 139.3 ns at 100k. The focused run omits earlier state, residency and sparse controls. The 1k GPU median moved substantially after 100k, so compare policies within an order. At 100k, removing vertex changes saved more GPU time than removing index changes. Fixing both raised completed FPS from 46.0 / 44.6 to 66.7 / 72.3. GPU tails still varied, including a 5.16 ms reverse P99 for both bindings.

The repeat retained the median lead for neither binding in both orders at both sizes. At 100k, replay in ns/draw was 128.0 / 141.7 for both, 104.7 / 105.7 vertex, 100.4 / 107.1 index and 67.0 / 56.6 neither. The two single-bind CPU rankings therefore depend on run order. Fixing both reduced CPU from 21.13 / 22.41 to 15.07 / 13.92 ms and GPU from 2.16 / 2.17 to 1.57 / 1.58 ms. At 1k, reverse GPU time for both fell back to 32.9 µs in the repeat.

**Keep the [VRX draw contract](../vendor/vrx/README.md#draw-contract).** A nonzero base vertex can change a shader's vertex ID. Packed triangles with one stride and index format do not establish equivalence for arbitrary slice offsets, strides, generations or formats. First index alone looks promising and leaves vertex IDs intact. A production candidate must preserve slice validation and prove a common binding, account for encoding costs and test nonuniform indices and offsets. Keep the direct loop as a control for [renderer comparisons](../TODO.md#6i-external-renderer-comparisons).

### Depth bands and fragment cost

The [depth fixture](../tests/vrx_overdraw.c) retains 64 opaque layers on each of 64 tiles, a D32 less-than test with writes and precise occlusion queries. State groups by material then depth. Bands use eight consecutive near-to-far phases with state order inside each. The [heavy fragment shader](../tests/vrx_overdraw.frag) performs 32 dependent vector iterations, writes the result into red and blue and preserves green to verify the nearest layer. Reference, optimized and last-frame images matched byte for byte across both patterns and both policies for each size and shader. Run 2 reverses the four groups. GPU time includes the query commands. The queries count depth successes. Shader invocation counts are unavailable.

Clustered material changes every four layers. Bands raise draws from 8 to 16 and reduce passing layers from 8 to 2. Passing samples fell from 1,249,280 to 312,320 at 800 × 600, 4,915,200 to 1,228,800 at 1600 × 1200 and 19,660,800 to 4,915,200 at 3200 × 2400. Cycling changes every layer. Bands raise draws from 8 to 64 and leave all eight passing layers. Each optimized frame copies 328,168 B in three regions. Peak VRX bytes rise from 796,272 to 797,452 clustered or 801,676 cycling.

Each row links 808 raw samples and the corresponding percentiles. State → bands, medians in µs. CPU columns use the forward run.

| Resolution | Shader | Cluster CPU | Cluster GPU | Cluster GPU reverse | Cycle CPU | Cycle GPU | Cycle GPU reverse |
|---|---|---:|---:|---:|---:|---:|---:|
| 800 × 600 | [Simple](vrx-6g4/depth/1x-simple/samples.csv) · [tails](vrx-6g4/depth/1x-simple/percentiles.csv) | 153 → 158 | 33.8 → 35.0 | 33.8 → 35.2 | 154 → 165 | 35.3 → 35.0 | 35.1 → 34.3 |
| 800 × 600 | [Heavy](vrx-6g4/depth/1x-heavy/samples.csv) · [tails](vrx-6g4/depth/1x-heavy/percentiles.csv) | 152 → 159 | 61.3 → 36.2 | 61.3 → 35.7 | 153 → 164 | 62.2 → 60.1 | 62.4 → 60.7 |
| 1600 × 1200 | [Simple](vrx-6g4/depth/2x-simple/samples.csv) · [tails](vrx-6g4/depth/2x-simple/percentiles.csv) | 154 → 161 | 49.4 → 43.8 | 48.8 → 44.2 | 155 → 166 | 46.2 → 55.5 | 45.3 → 56.1 |
| 1600 × 1200 | [Heavy](vrx-6g4/depth/2x-heavy/samples.csv) · [tails](vrx-6g4/depth/2x-heavy/percentiles.csv) | 156 → 158 | 160.1 → 68.3 | 160.3 → 67.1 | 157 → 168 | 160.3 → 167.8 | 161.1 → 167.0 |
| 3200 × 2400 | [Simple](vrx-6g4/depth/4x-simple/samples.csv) · [tails](vrx-6g4/depth/4x-simple/percentiles.csv) | 153 → 159 | 122.2 → 86.3 | 122.3 → 86.2 | 155 → 167 | 116.3 → 133.5 | 116.4 → 134.3 |
| 3200 × 2400 | [Heavy](vrx-6g4/depth/4x-heavy/samples.csv) · [tails](vrx-6g4/depth/4x-heavy/percentiles.csv) | 565 → 202 | 555.9 → 194.9 | 558.9 → 194.8 | 566 → 602 | 557.1 → 592.8 | 556.1 → 589.5 |

The original small shader result holds at 800 × 600. With more pixels or heavier shading, the clustered GPU ranking reverses. Only the largest heavy case also clearly lowers CPU through submission, which includes slot waits. GPU P99 there fell from 564 / 565 to 199 / 200 µs. Cycling GPU P99 rose from 565 / 566 to 600 / 593 µs. Keep bands explicit where order is legal and measurements justify them. VRX cannot infer depth rejection or shader cost from material count.

### Shared geometry in mixed frames

Use four opaque phases of 25,000 inputs each and 256 deterministic materials. Replace the last one or eight meshes of phase zero with a second mesh. Leave them in the same interval, insert a boundary before them or give them a separate phase. The other three phases stay identical. Like the [6E comparison](#compatibility-by-frame-phase-and-interval), this tests how far a failed frame proof propagates. Here the changed packets come late, the encoder records in phase order and the full frame runs on real hardware. All optimized variants upload 14.6 MB in three regions. Each vertex and index array contains all 100k triangles to hold preparation and transfer size fixed even when most draws select mesh zero.

The [fixture](../tests/vrx_gpu_policies.h) compares normal local checks with a test-only control that clears interval eligibility **after** ordering. Both pay for classification and form the same legal batches. This isolates savings in the batch scan. It does not measure deleting the proof stage. Before timing, an independent comparison sort checks every expanded matrix index and verifies that batches stay inside the intended phase, interval, mesh and material. A separate count checks native draws. Center pixels and full reference images agree. The two processes reverse both scene and policy order.

First sweep forward medians in µs except for counts. Fast inputs use the state-only batch scan. Each pair compares local / full checks, with ordinary ordering, validation and GPU shown for local.

| Scene | Fast inputs | Draws | Validate | Order | Batch | Compile | CPU | GPU |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Shared | 100,000 | 1,024 | 336 | 186 | 46 / 673 | 857 / 1,487 | 3,824 / 4,425 | 602 |
| Same interval, 1 | 75,000 | 1,025 | 336 | 446 | 203 / 682 | 1,277 / 1,755 | 4,236 / 4,699 | 600 |
| Cut, 1 | 99,999 | 1,025 | 336 | 524 | 46 / 681 | 1,197 / 1,833 | 4,167 / 4,771 | 599 |
| Separate phase, 1 | 99,999 | 1,025 | 337 | 446 | 46 / 679 | 1,119 / 1,755 | 4,079 / 4,700 | 602 |
| Same interval, 8 | 75,000 | 1,032 | 339 | 447 | 204 / 682 | 1,279 / 1,759 | 4,237 / 4,691 | 599 |
| Cut, 8 | 100,000 | 1,032 | 338 | 524 | 46 / 680 | 1,196 / 1,834 | 4,153 / 4,767 | 601 |
| Separate phase, 8 | 100,000 | 1,032 | 335 | 445 | 46 / 679 | 1,116 / 1,754 | 4,059 / 4,680 | 599 |
| World | 92,000 | 8,770 | 380 | 444 | 84 / 659 | 1,303 / 1,872 | 5,370 / 5,931 | 730 |

**Unaffected phases keep the fast scan.** Isolating one exception restores the shared batch time but still costs about 260–338 µs extra ordering. A singleton cannot form a run. Eight exceptions share the second mesh and qualify together even though their distinct materials prevent merging. The repeat gave 204–205 µs for the affected-interval batch scan and 45–46 µs after isolation. Preserve declared cuts and phases. Introducing a cut just for speed can also block legal merges.

World keeps 90k shared inputs in three opaque phases. A fourth adds 4,000 draws on 16 meshes with 1,024 depth keys. Then come 2,000 back-to-front alpha inputs, 2,000 strict UI inputs and 2,000 strict debug inputs alternating meshes. Each alpha pair records near before far and blends at 50% over black. Each UI pair writes the higher material first. Reversing either visible order fails the center check. This grid uses depth for sorting, with hardware depth tested separately above. The three shared phases plus UI account for the 92k eligible packets. T2 occupied 536,452 B and peak work 26,783,904 B, equal for both scans.

World compilation P95 / P99 was 1.35 / 1.37 ms local versus 1.91 / 1.94 ms full, and 1.46 / 1.64 versus 1.91 / 1.95 in reverse. Completed FPS rose from 168 to 186 and 166 to 184. Repeat CPU medians fell from 5.98 to 5.42 ms and 5.94 to 5.40 ms. GPU differences changed sign. These results concern batching on a deterministic grid with precomputed object descriptions, small triangles and 1 × 1 textures. They exclude scene extraction and do not predict the cost of a production world.

### Rendering policy regression checks

The [unchanged CPU control](vrx-6g4/unchanged.csv), [final standard rows](vrx-6g4/standard.csv) and [6G.3B](vrx-6g3b/standard.csv) agreed on work, traffic, T1, T2 and peak across 32 rows. All 22 shared [M1](vrx-baseline.csv) rows agreed on inputs, draws and instances. Optimized single-worker identical / unique 100k CPU medians in ms were 3.243 / 7.354 in M1, 2.153 / 4.201 in 6G.3B, 2.263 / 4.179 before and 2.102 / 4.159 after. Final unique recording / compilation cost 12.94 / 28.64 ns per input. The five-trial standard measurements leave [6G.6](../TODO.md#6g6-integrated-regression-evaluation) regression questions open.

Both Bake rebuilds, installed header comparisons and consumer compilation, all eight CPU suites, 808 extended trials, four demo frames, 480,000 matching pixels and twelve timestamped frames passed. Use the [shared commands](../vendor/vrx/README.md#tests), `bash tests/vrx_baseline.sh --extended`, `bake run apps/demo1 -- --frames 4` and `VRX_REPLAY_AUDIT=1 bash tests/vrx_baseline.sh --gpu-replay /tmp/audit`. The latter reproduced the [6G.3A binding audit](vrx-6g3a/bindings.csv) byte for byte. Clang 19 warnings, syntax and static analysis on the new paths, formatting, Bash syntax, strict mypy 2.4.1 and Doxygen passed. The experiment leaves production code and execution contracts unchanged.

## Future comparisons

- Follow the [roadmap metrics](../TODO.md#performance-and-regression-tracking). Keep existing snapshots immutable. Record revision, hardware, driver, compiler flags, backend, warm-up, sample count and timing boundaries with each new snapshot.
- Match input sizes, ordering guarantees and expected output. Check correctness first. Alternate old and new builds when investigating timing changes. Record new workloads separately when no matching baseline exists.
- Retain individual post-warm-up observations for extended runs. Report median and, with sufficient samples, nearest-rank P95 and P99. Record the sample count and repeat runs to assess tail stability. The existing five-trial summaries and twelve-frame demo medians cannot establish historical tail latency.
- Report undefined ratios as unavailable when the denominator is zero. Keep absolute counts beside ratios so empty frames and copy-only workloads remain interpretable.
- Track open questions in Milestone 6 of the [roadmap](../TODO.md). Update this history with measured outcomes and link to completed investigations when they move to the archive.
