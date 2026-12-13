# VRX benchmark history

[Milestone 6A](#milestone-6a-controls) establishes paired CPU and offscreen GPU controls. [Stage rankings](#timer-cost-and-stage-ranking) show where compiler time goes and how much short-frame timings change when the clocks are removed. See the [GPU controls](#gpu-controls-for-6g) for draw and upload comparisons.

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

The M4 demo shares one physical pass across two phases. Median command-buffer time fell 24.2% from M3 and 18.3% from M1. Median CPU frame time including waits rose from both. The twelve normal frames include the first frame with no warm-up discarded. These measurements cannot establish isolated transfer throughput or the cause of the timing change. [6A](#gpu-controls-for-6g) establishes the larger transfers. Isolating copy throughput and CPU waits remains in 6G.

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

Times in **µs**. GPU top-to-bottom command-buffer timestamps include copies, rendering and device scheduling. CPU time spans begin through submit including slot waits, validation and replay. The intervals can overlap. The [per-run summary](vrx-6a/gpu/percentiles.csv) includes compilation, CPU and GPU tails and occupied bytes. Isolated copy throughput and separate submission and wait timings remain in [6G](../TODO.md#6g-real-gpu-performance-and-integration).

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

The 8,192-copy cases took 6.61–7.47 ms at the median versus 5.34 µs for one contiguous copy. Preserve the controls for [6F](../TODO.md#6f-upload-allocation-and-fragmentation) and 6G. The normal [twelve-frame swapchain series](vrx-6a/demo.csv) separately measured 8,512 ns GPU and 14.61 ms CPU including waits, versus 9,088 ns / 15.00 ms in M5 and 10,048 ns / 15.19 ms in M1. Those small samples include startup and presentation pacing. The new offscreen cases have no historical GPU counterparts.

## Future comparisons

- Follow the [roadmap metrics](../TODO.md#performance-and-regression-tracking). Keep existing snapshots immutable. Record revision, hardware, driver, compiler flags, backend, warm-up, sample count and timing boundaries with each new snapshot.
- Match input sizes, ordering guarantees and expected output. Check correctness first. Alternate old and new builds when investigating timing changes. Record new workloads separately when no matching baseline exists.
- Retain individual post-warm-up observations for extended runs. Report median and, with sufficient samples, nearest-rank P95 and P99. Record the sample count and repeat runs to assess tail stability. The existing five-trial summaries and twelve-frame demo medians cannot establish historical tail latency.
- Report undefined ratios as unavailable when the denominator is zero. Keep absolute counts beside ratios so empty frames and copy-only workloads remain interpretable.
- Track open questions in Milestone 6 of the [roadmap](../TODO.md). Update this history with measured outcomes and link to completed investigations when they move to the archive.
