# Allocation planning and command emission

Use the [historical runner](../../benchmarks/README.md#historical-experiments) at `ff6a675` for the experiment commands below.

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6F allocation planning and T2 emission

**Keep the single-pass inline writer, one reservation for all instance tables, direct single-record gathering and parallel emission for large draw lists.** On the persistent eight-worker unique 100k scene the two compiler-clock-free medians fell from 3.83 / 3.99 ms to 1.66 / 1.66 ms. The two-pass emitter trades aggregate CPU for latency. The [inline API](../../vendor/vrx/README.md#parallel-compilation) remains available when CPU capacity matters more.

### Matched 6F results

On 2026-12-16 we captured the [unchanged standard series](../data/vrx-6f/unchanged-standard.csv), both persistent controls and the standard streams before changing VRX. Code revision `ffc3bcf` with the roadmap edits subsequently committed in `6ceabca`. Linux 7.3.0-15-generic x86-64, Ryzen 7 7800X3D, 8 cores and 16 threads, GCC 15.3.0 GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0 doubles. OS placement except where specified. Each extended group has one warm-up and 101 measured frames. Median, P95 and P99 are independent nearest ranks 51, 96 and 100.

| Compiler | Normal stages | Compiler clocks off | Percentiles |
|---|---|---|---|
| 6E inline | [1](../data/vrx-6f/before-inline/on-1.csv.gz), [2](../data/vrx-6f/before-inline/on-2.csv.gz) | [1](../data/vrx-6f/before-inline/off-1.csv.gz), [2](../data/vrx-6f/before-inline/off-2.csv.gz) | [inline control](../data/vrx-6f/before-inline/percentiles.csv) |
| 6E pool | [1](../data/vrx-6f/before-pool/on-1.csv.gz), [2](../data/vrx-6f/before-pool/on-2.csv.gz) | [1](../data/vrx-6f/before-pool/off-1.csv.gz), [2](../data/vrx-6f/before-pool/off-2.csv.gz) | [parallel control](../data/vrx-6f/before-pool/percentiles.csv) |
| 6F inline | [1](../data/vrx-6f/after-inline/on-1.csv.gz), [2](../data/vrx-6f/after-inline/on-2.csv.gz) | [1](../data/vrx-6f/after-inline/off-1.csv.gz), [2](../data/vrx-6f/after-inline/off-2.csv.gz) | [inline result](../data/vrx-6f/after-inline/percentiles.csv) |
| 6F pool | [1](../data/vrx-6f/after-pool/on-1.csv.gz), [2](../data/vrx-6f/after-pool/on-2.csv.gz) | [1](../data/vrx-6f/after-pool/off-1.csv.gz), [2](../data/vrx-6f/after-pool/off-2.csv.gz) | [parallel result](../data/vrx-6f/after-pool/percentiles.csv) |

All 30,704 observations passed independent replay and the [paired checks](../../benchmarks/tools/vrx_percentiles.py) across the 16 files, including command counts, bytes and occupied peaks. Same [persistent workloads](parallelism.md#matched-6e-results) and timer boundaries. Eight recording workers, compiler clocks off, first run in µs except rates. Compile is the outer call including all worker activity. Total includes frame setup, matrix writes, recording and synchronization.

| 100k scene | Inline compile 6E → 6F | Pool compile 6E → 6F | 6F pool record / compile ns per input | 6E total | 6F total median / P95 / P99 | Repeat pool compile 6E → 6F |
|---|---:|---:|---:|---:|---:|---:|
| Identical | 851 → 774 | 528 → 497 | 3.20 / 4.97 | 866 | 837 / 997 / 1,125 | 517 → 496 |
| Materials | 1,217 → 935 | 699 → 636 | 3.19 / 6.36 | 1,038 | 976 / 1,136 / 1,255 | 704 → 637 |
| Four phases | 1,293 → 1,000 | 658 → 575 | 3.34 / 5.75 | 998 | 926 / 1,010 / 1,090 | 659 → 545 |
| Unique | 4,723 → 3,044 | 3,833 → 1,657 | 3.29 / 16.57 | 4,214 | 2,009 / 2,186 / 2,282 | 3,987 → 1,664 |

First pool run with clocks on, unique allocation / gathering / emission medians were 448 / 122 / 2,174 µs in a 3,855 µs call, then 109 / 44 / 415 µs in 1,679 µs. The original allocation and emission medians amount to about 68% of compilation. Clock-on minus clock-off unique compilation changed by +22 / −124 µs before and +22 / +21 µs after. Empty compilation with the original pool cost 390 vs 90 ns. No per-draw clocks or fixed adjustments. Eight-worker recording speedups in 6F were 4.36× / 4.77× for identical and 4.14× / 4.24× for four phases. The first identical and material total P99s rose from 1,011 and 1,182 µs. Repeat P99s were 939 → 939 and 1,258 → 1,208 µs. Keep both runs when assessing scheduling noise.

### Emission costs and serial choices

[Separate kernels](../data/vrx-6f/kernels.csv) used the original compiler's ordered 100k distinct-geometry plan. Each draw changes both buffer slices and pushes a logical base. One warm-up, then 101 whole loops with the output checked outside the timers. The repeated group has four operands of 24, 8, 24 and 12 bytes. The first draw's extra binds and pass commands are outside this microbenchmark. These medians describe separate loops with different memory access patterns and cannot be summed to predict compilation.

| Kernel | Median µs | Scope |
|---|---:|---|
| Binding comparisons | 202.13 | Previous packet, layout, pipeline, material and two complete slice and element comparisons, check change count |
| Opcode construction | 222.49 | Build 100k aligned command groups from batches, requests and geometry into temporary memory |
| Incremental reservation | 380.93 | 400k out-of-line checked cursor advances in retained capacity |
| One reservation | 0.03 | One advance for the known size, near timer resolution, excludes discovering that size |
| Variable-size serialization | 958.74 | Four out-of-line copies per group into 6.8 MB |
| Fixed-size serialization | 153.84 | Same bytes and operand boundaries with sizes visible at the copy site |

The old append function coupled overflow checks, growth and a variable-length copy. Moving growth off the hot path lets the compiler inline constant-size copies even at unaligned T2 offsets. **Keep checked incremental writes inline.** A separate full counting walk repeats all state tracking and sampler comparisons. Reserving once saves little on a reused list. Grouping fixed draw operands behind one check duplicated sizing rules and lost on mixed and fragmented inputs.

The [compile-only runner](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/README.md#allocation-and-emission-experiments) timed the following serial candidates first, with original table allocation and generation. Values are emission / whole compilation in µs. All comparisons include setup inside the compile call, growth checks, state tracking, copy prefix, transitions and accounting. Warm-up pays initial allocation. The [experiment percentiles](../data/vrx-6f/percentiles.csv.gz) include tails and process CPU. The temporary kernels and rejected strategies are absent from production.

| Candidate | Distinct 100k | Mixed 100k | Fragmented 100k |
|---|---:|---:|---:|
| [6E incremental](../data/vrx-6f/original.csv.gz) | 2,236 / 4,598 | 337 / 2,651 | 4,066 / 6,089 |
| [Fixed-size inline copies](../data/vrx-6f/inline.csv.gz) | 1,279 / 3,581 | 207 / 2,498 | 2,660 / 4,662 |
| [Exact sizing, one reservation, bounded writes](../data/vrx-6f/exact.csv.gz) | 1,941 / 4,227 | 410 / 2,725 | 5,204 / 7,188 |
| [Grouped draw operands](../data/vrx-6f/grouped.csv.gz) | 1,180 / 3,521 | 237 / 2,531 | 2,787 / 4,806 |

The [unchanged clock-free build](../data/vrx-6f/original-off.csv.gz) took 4,596 µs serial and 3,826 µs with the pool for distinct, compared with 4,598 / 3,765 µs instrumented. One draw took 0.21 vs 0.47 µs. The full process clock brackets wall timing in both builds. Its call overhead dominates sub-microsecond CPU samples. The persistent controls omit process timing entirely.

### Table planning and locality

**Keep one sealed reservation.** Producer locking remains necessary for concurrent writes. After sealing the coordinator already knows total bytes and table counts. A checked 64-bit reduction precedes one claim for the log and both aligned extents. A forward scan writes every logical request. With identical inline emission, [per-table](../data/vrx-6f/inline.csv.gz) → [bulk](../data/vrx-6f/bulk.csv.gz) cut serial allocation from 447 → 117 µs distinct, 119 → 21 µs mixed and 443 → 113 µs fragmented. Complete compilation fell from 3,581 → 3,227, 2,498 → 2,425 and 4,662 → 4,384 µs. Batch construction includes the count metadata. The 64-byte phase plan now stores two bounded 32-bit quantities in the previous 64-bit field. Requests still cost 16 B each, including 1.6 MB for 100k tables. No payload repack or extra heap range array.

**Keep direct gathering by ordered rank for all-indexed, one-instance inputs.** Gathering establishes the layout fact and validation checks every count. Geometry and depth do not alter record cardinality. The old gatherer repeated a batch lookup, followed table and packet pointers and expanded each packet. It could assign an entire depth-sorted batch to one worker. The new walk reads the ordered references and writes one consecutive output record per packet. Variable counts and array mixtures retain batch ownership and split handling.

Same 100k single-instance geometry in ascending arena order, either unchanged, sorted by 256 materials or front-to-back by a deterministic 32-bit depth permutation. Times in µs include index and logical sequence extraction. Each serial cell gives gathering / full compilation. The last column shows gathering with eight workers.

| Access | [Batch traversal](../data/vrx-6f/bulk.csv.gz) | [Direct](../data/vrx-6f/direct.csv.gz) | [Compact references](../data/vrx-6f/compact.csv.gz) | Pool batch / direct / compact |
|---|---:|---:|---:|---:|
| Sequential | 184 / 768 | 96 / 675 | 137 / 720 | 60 / 39 / 50 |
| Material | 444 / 1,148 | 149 / 849 | 188 / 882 | 150 / 66 / 77 |
| Depth | 442 / 2,245 | 147 / 1,909 | 186 / 1,948 | 535 / 68 / 79 |

Reject the second stream. Constructing 8-byte index/sequence pairs used 800,000 B of existing inactive scratch, adding 800,000 B of stores and another 800,000 B of reads before the same 1.6 MB output. Both approaches traverse 1.6 MB of references into an 8 MB recording. These are logical extents. Hardware traffic and cache misses were unavailable under the [host counter restrictions](controls.md#hardware-counters).

### Parallel emission

The [initial parallel experiment](../data/vrx-6f/initial.csv.gz) followed the serial experiments. [Reducing the inherited state](../data/vrx-6f/refined.csv.gz) to the prior packet and immutable slot count also avoids comparing a known equal slot twice after a changed run. Eight-worker fragmented inline emission fell from 2,619 to 2,264 µs. The [final design](../architecture.md#current-recording-and-ordering) uses at most eight range starts plus the end sentinel. A worker counts or encodes its range using the same logic. Prefix sums and capacity checks finish before any writer runs. No worker reallocates the shared buffer or publishes the list.

[Final on](../data/vrx-6f/final.csv.gz), [off](../data/vrx-6f/final-off.csv.gz), [repeat on](../data/vrx-6f/repeat/emission-on.csv.gz), [repeat off](../data/vrx-6f/repeat/emission-off.csv.gz), [first percentiles](../data/vrx-6f/percentiles.csv.gz) and [repeat percentiles](../data/vrx-6f/repeat/percentiles.csv). Each final file has 14,544 observations over 2, 4 and 8 persistent workers. Strategies rotate in both directions. The normal build rotates worker assignments and times dispatch and joins. The off build removes compiler and worker profiling. Earlier candidates used eight workers, smaller sweeps and forward rotation until the refined run. Final trials additionally poison T2 before every call. Reference and optimized warm-ups use the independent logical ordering and SDL validation oracle. All timed calls compare the complete staging image and T2 against serial after timing. This excludes recording, poisoning, comparison and pool creation.

Distinct changes both geometry slices per input. Mixed uses the [6E spread](parallelism.md#compatibility-by-frame-phase-and-interval) fixture with 10% incompatible geometry in four phases. Fragmented alternates two materials across 16 strict physical passes. Each change replaces two nonadjacent pairs among four sampler slots. In this series fragmentation refers to render commands. The standard fragmented upload workload remains separate.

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

**Keep a conservative 16,384 planned draws and four workers.** With eight workers, forced parallel vs inline at 256 draws took 26.6 vs 7.4 µs. At 4,096 it saved 6 µs but increased P99 from 132 to 146 µs. At 8,192 it took 203 vs 243 µs at 464 vs 244 µs CPU. At 16,384 automatic selection took 298 vs 410 µs and repeated at 298 vs 405. A 100k material scene emits only 256 draws and forcing cost 575 vs 542 µs. One draw never splits. At two workers forcing distinct 100k saved 110 µs but added 842 µs CPU. Fragmented regressed from 3,285 to 3,432 µs and mixed changed direction on repeat. Four-worker policy improved distinct 2,342 → 1,721 µs and fragmented 3,127 → 2,118 µs. The threshold favors predictable gains across streams. Extra CPU is substantial for sampler-heavy work. Pool contention remains an [integration consideration](../../TODO-DONE.md#6g-real-gpu-performance-and-integration).

### Standard 6F comparison and correctness

Optimized begin-through-compile ns including producer startup, [historical timing boundaries](../benchmarks.md#sources-and-measurement-boundaries). [M1](../data/vrx-baseline.csv) lacks backend begin and split timings. All 22 shared rows retain input and emitted draws, instances and useful payload. All 32 [6E](../data/vrx-6e/standard.csv), [unchanged](../data/vrx-6f/unchanged-standard.csv), [final](../data/vrx-6f/standard.csv) and [repeat](../data/vrx-6f/standard-repeat.csv) rows match on command and transfer counts, T2 sizes and peaks.

| Scene and workers | M1 | [M5](../data/vrx-milestone-5.csv) | 6E | Fresh | 6F | Repeat |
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

[Short inline controls](../data/vrx-6f/short.csv) on CPU 2, 101 samples after one warm-up in old/new/new/old order, gave interleaved 91.50 / 91.77 / 92.17 / 93.45 µs. The five-trial spike did not repeat. Contiguous 51.69 / 49.70 / 53.11 / 50.43 µs varied around the old medians. Empty 531 / 511 / 511 / 511 ns and one draw 701 / 651 / 651 / 671 ns still cost more than M1.

The first measured standard trial in both modes compared byte for byte with the original executable for all 32 streams. [SHA-256 manifest](../data/vrx-6f/replay.sha256). [Planning tests](../../vendor/vrx/tests/planning.c) delay and rotate workers, including cuts across phases, array uniforms, layout changes, split draws, sampler deltas, pipeline resets and empty passes. They verify exact T2 capacity, checked prefix overflow, exact and excessive suffix budgets in both staging layouts, preserved gaps, failed workers, rollback at both emission joins and successful retries. Submission still validates individual tables against the frozen request log.

The standard SDL Vulkan demo on RTX 5080, driver 620.73.04, matched 480,000 pixels. [Twelve paced frames](../data/vrx-6f/demo.csv) gave 9,152 ns GPU and 16.58 ms CPU including waits vs 8,576 ns and 16.27 ms in 6E. This short serial smoke test cannot establish a GPU performance change.
