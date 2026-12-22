# Original controls, resource registry and uploads

[Benchmark index and measurement boundaries](../benchmarks.md)

## 1. Establish correctness and performance baselines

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

The [full CPU snapshot](../data/vrx-baseline.csv) includes sort, batch and compile times, T2 sizes, binding counts, copy counts and peak working bytes. Instrumentation has a measurable cost. The small-upload frame increased from 23.0 to 27.7 µs and the unique-mesh frame from 6.92 to 7.35 ms. Use repeated runs on the same host when interpreting changes.

The 800 × 600 SDL Vulkan demo ran on an NVIDIA GeForce RTX 5080, driver 620.73.04. Median GPU command-buffer time across twelve frames was 10,096 ns originally and 10,048 ns after instrumentation. Median CPU frame time was 15.19 ms including waits. The final demo emitted two draws, 33 instances, two pipeline binds, two material binds and five buffer binds. Four reservations carried 146 useful bytes. Three uploads transferred 624 bytes. T2 occupied 272 bytes and the measured frame working set was 756 bytes. See the [repeatable commands](../../benchmarks/README.md#gpu-verification).

## 2. Establish resource identity, ownership and lifetimes

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0. Optimized CPU time in nanoseconds is the median of five begin-through-compile samples after one warm-up. The new run includes backend and stream begin with SDL test doubles. Cancellation and the independent oracle are outside the timed interval. Compare the [original snapshot](../data/vrx-baseline.csv) and [full new snapshot](../data/vrx-milestone-2.csv) for reference mode and per-stage results.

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

## 3. Replace replicated uploads with destination-aware copies

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0. The [new snapshot](../data/vrx-milestone-3.csv) uses the [same CPU measurement interval](../../benchmarks/README.md#cpu-baseline) as [Milestone 2](../data/vrx-milestone-2.csv). Compare the [original snapshot](../data/vrx-baseline.csv) for the pre-registry measurements. Optimized medians below use five begin-through-compile samples after one warm-up. CPU workloads use SDL test doubles. Transfer counts describe encoded T2 copies. The mixed workload was also measured against an isolated build of `4a3797c` with the same three writes and the old allocation API.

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
