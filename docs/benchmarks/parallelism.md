# Parallel phase compilation

Use the [historical runner](../../benchmarks/README.md#historical-experiments) at `ff6a675` for the experiment commands below.

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6E parallel phase compilation

**Keep parallel validation in arena order, independent phase jobs and disjoint instance writes.** Use the [caller’s synchronous executor](../../vendor/vrx/README.md#parallel-compilation) when a persistent pool is available. The [existing serial call](../../vendor/vrx/include/vrx/vrx_frame.h) stays inline. No producer, registry, allocator, copy or emission policy changed. Single phases can split validation and table generation. A single phase still owns its order and batch decisions. See the [implemented pipeline](../architecture.md#current-recording-and-ordering).

On 2026-12-15 we captured the [unchanged standard series](../data/vrx-6e/unchanged-standard.csv), [paired controls](../data/vrx-6e/before/percentiles.csv), [traversal and recording probes](../data/vrx-6e/before-probes/percentiles.csv) and [32 T2 hashes](../data/vrx-6e/replay.sha256) on clean `23f646e` before implementation. Linux x86-64, Ryzen 7 7800X3D, eight cores and 16 hardware threads, GCC 15.3.0 GNU C11 `-O2 -Wall -Wextra -Werror -pthread`, SDL 3.5.0 doubles. OS scheduling unless noted. [Runner commands](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/README.md#parallel-experiments). All extended groups keep 101 samples after warm-up. Independent median, P95 and P99 use ranks 51, 96 and 100.

### Matched 6E results

[Fresh 6D](../data/vrx-6e/before/percentiles.csv), [6E inline](../data/vrx-6e/serial/percentiles.csv) and [6E pool](../data/vrx-6e/after/percentiles.csv) used the same [persistent workloads](baselines.md#persistent-compiler-workloads). Both new builds use the same test executor for recording. Only the pool build also reuses it for compilation. Startup is separate. All 23,028 observations passed the independent replay oracle and agreed on counts and occupied footprints across builds. The [paired checker](../../benchmarks/tools/vrx_percentiles.py) checked all twelve files together.

| Build | On 1 | Off 1 | On 2 | Off 2 |
|---|---|---|---|---|
| 6D | [on](../data/vrx-6e/before/on-1.csv.gz) | [off](../data/vrx-6e/before/off-1.csv.gz) | [on](../data/vrx-6e/before/on-2.csv.gz) | [off](../data/vrx-6e/before/off-2.csv.gz) |
| Inline | [on](../data/vrx-6e/serial/on-1.csv.gz) | [off](../data/vrx-6e/serial/off-1.csv.gz) | [on](../data/vrx-6e/serial/on-2.csv.gz) | [off](../data/vrx-6e/serial/off-2.csv.gz) |
| Pool | [on](../data/vrx-6e/after/on-1.csv.gz) | [off](../data/vrx-6e/after/off-1.csv.gz) | [on](../data/vrx-6e/after/on-2.csv.gz) | [off](../data/vrx-6e/after/off-2.csv.gz) |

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

The [compile-only matrix](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/vrx/cpu/vrx_parallel.c) records four contiguous arenas once in descending sequence. IDs select 256 deterministic materials or one constant state. Balanced scenes interleave phases by ID. Skew puts 92,500 packets in phase zero and 2,500 in each remaining phase. The unique fixture varies the vertex slice per packet. Each strategy rotates into the first timing position and rotates job indices across persistent pthreads. Reference and serial warm-ups check an independent comparison sort, expanded logical IDs, geometry, material, interval membership and backend validation. Every measured call poisons generated storage beforehand and compares T2 and the full staging image with serial output afterward. The outer `cpu_ns` here covers **compilation only**, including selection, dispatch and ordered assembly. It excludes pool creation, recording, poisoning and comparisons.

[First summary](../data/vrx-6e/jobs/percentiles.csv.gz) and [repeat](../data/vrx-6e/repeat/percentiles.csv.gz) cover 130,896 final observations. The [checker](https://github.com/KenthJohan/gxplan2/blob/ff6a675f477aaab47f3110f05133eda7b23bef9b/benchmarks/tools/vrx_parallel.py) checks sample IDs, timing bounds and matching outputs and footprints, including across experimental builds. Some host integration checks overlapped the first matrix. The tables below use the repeat for stage attribution. Both runs are retained. The first four-worker unique P99 rose to 15.14 ms versus 9.29 ms inline. On repeat it was 4.51 versus 5.65 ms. The outlier did not reproduce. The tails depend on host scheduling.

| Inputs | First raw | Repeat raw, gzip |
|---|---|---|
| Localized incompatibility and cuts | [mix](../data/vrx-6e/jobs/mix.csv.gz) | [mix](../data/vrx-6e/repeat/mix.csv.gz) |
| Dispersed incompatibility | [spread](../data/vrx-6e/jobs/spread.csv.gz) | [spread](../data/vrx-6e/repeat/spread.csv.gz) |
| Stage isolation and scaling | [scale](../data/vrx-6e/jobs/scale.csv.gz) | [scale](../data/vrx-6e/repeat/scale.csv.gz) |
| Work and dispatch sweep | [sweep](../data/vrx-6e/jobs/sweep.csv.gz) | [sweep](../data/vrx-6e/repeat/sweep.csv.gz) |

### Compatibility by frame, phase and interval

One mesh change invalidated the old global proof and forced comparisons for every otherwise compatible run. Compare 100,000 inputs at fixed packet count. **Mix** assigns a second mesh to the first K packets in phase-major logical order, **separate** moves just one packet to a fifth phase, and **cuts** subdivides each original phase into four 6,250-packet intervals. **Spread** permutes ranks by multiplication by 7,919 modulo 25,000 and distributes exactly K changes across phases. K of 1,000 / 5,000 / 10,000 / 50,000 means 1 / 5 / 10 / 50%.

Serial compiler medians in µs including all proof costs. The three experimental columns use the original frame test, a second phase scan for uncut frames, then a scan per logical interval for cut frames. [Frame](../data/vrx-6e/experiments/frame.csv.gz), [phase](../data/vrx-6e/experiments/phase.csv.gz), [interval](../data/vrx-6e/experiments/interval.csv.gz), [spread frame](../data/vrx-6e/experiments/spread-frame.csv.gz), [spread phase](../data/vrx-6e/experiments/spread-phase.csv.gz), [spread interval](../data/vrx-6e/experiments/spread-interval.csv.gz), [experiment percentiles](../data/vrx-6e/experiments/percentiles.csv.gz). Final validation includes geometry reuse. Ordering includes local classification, and batch includes all general comparisons. The last column gives total compile with four workers.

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

[Contiguous slices](../data/vrx-6e/experiments/scale.csv.gz) versus [phase validation](../data/vrx-6e/experiments/phasevalidate.csv.gz), same preliminary compiler with only validation dispatched on four workers. The alternative partitioned first and validated each phase in stable, unsorted order. Both compute bulk coverage once. Times in µs include dispatch. Loop is the longest timed worker validation loop. When there is only one phase, phase validation stays inline.

| 100k | Serial arena / phase | Parallel arena / phase | Loop arena / phase | Compile arena / phase |
|---|---:|---:|---:|---:|
| One random | 333 / 338 | 116 / 337 | 103 / inline | 1,003 / 1,228 |
| Balanced random | 333 / 465 | 116 / 157 | 103 / 146 | 1,253 / 1,285 |
| Skewed random | 337 / 350 | 119 / 400 | 105 / 387 | 1,590 / 1,872 |
| Balanced unique | 734 / 755 | 217 / 221 | 203 / 206 | 4,686 / 4,563 |

**Reject phase-based validation.** Balanced phase traversal lost locality and skew left workers idle. At balanced random, launch and join were 5.3 and 5.2 µs for arena slices versus 5.3 and 4.9 µs by phase. The unique total favored the phase experiment in this run despite slightly slower validation. Only contiguous slices also split a single large phase. The coordinator checks the first geometry of each uniform slice against the others, so different meshes cannot pass a frame proof just because each arena is uniform.

The [6C fixed-packet probe](validation.md#fixed-packet-traversal) includes coverage preparation in both builds. Shared sequential validation measured 3.35 / 3.38 → 3.54 / 3.48 ns per draw, material order 6.91 / 6.92 → 6.72 / 6.76. Unique sequential measured 7.81 / 7.83 → 7.48 / 7.73. [Before](../data/vrx-6e/before-probes/percentiles.csv), [after](../data/vrx-6e/after-probes/percentiles.csv), [eight runs pinned to CPU 2](../data/vrx-6e/pinned/percentiles.csv). Raw trials are adjacent to the summaries in the [before](../data/vrx-6e/before-probes/), [after](../data/vrx-6e/after-probes/) and [pinned](../data/vrx-6e/pinned/) directories. Pinned shared medians ranged 3.53–3.68 old and 3.60–3.73 new. There is a small possible serial cost from the changed validation interface. The sequential locality advantage persists. The ordinary inline materials validator measured 3.35 / 3.34 versus 4.18 / 3.36 before. No cache counter attribution.

**Stage isolation.** With four workers on four balanced phases, inline took 1,459 µs. Dispatching only validation, ordering, batch planning or instance writes took 1,241 / 1,296 / 1,459 / 1,172 µs respectively. On unique geometry the same sequence was 5,061 inline and 4,529 / 4,873 / 4,632 / 4,714. Avoid repeated writes to neighboring phase headers. [Direct updates](../data/vrx-6e/experiments/local-scale.csv.gz) versus [local counters](../data/vrx-6e/experiments/private.csv.gz) reduced four-worker unique batch time from 582 to 225 µs and total from 4,028 to 3,659. Local copies publish even on failure to preserve ownership after vector growth.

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

Four-worker µs including the choice itself. Forced runs include a join per available stage and no dispatch for a single indivisible phase. The [full matrix](../data/vrx-6e/repeat/percentiles.csv.gz) includes 1, 2, 4 and 8 workers. At 256 inputs with four phases, automatic selection cost 0.27 µs over inline in this comparison. The rotated trials include residual scheduling effects from adjacent strategies.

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

The [planning suite](../../vendor/vrx/tests/planning.c) rotates and delays actual jobs. It covers opposite sides of a validation cut, an untyped hole inside useful storage, invalid trailing spans, released pins, distinct locally uniform geometries, duplicate IDs, batch overflow after vector growth, allocation and late emission failures. It injects failure after each joined stage and checks the sealed producer heads and retry bytes. Both modes compare full staging and T2, including splits, array inputs, binding changes and empty phases. A single encoder crosses the public decision threshold at 16,384 with a boundary and an isolated effect. The [25 ordering groups](../data/vrx-6e/ordering.csv.gz) matched [6D counts and peaks](../data/vrx-6e/ordering-summary.csv).

[Standard](../data/vrx-6e/standard.csv) and [repeat](../data/vrx-6e/standard-repeat.csv), optimized begin-through-compile ns. Same [historical boundaries](../benchmarks.md#sources-and-measurement-boundaries) as 6D. Standard compilation stays inline and multiple producers include thread startup. All 32 reference and optimized T2 streams matched the unchanged binary byte for byte. All 22 shared [M1](../data/vrx-baseline.csv) rows retain inputs, draws, instances and useful payload. M1 lacks backend begin and has different stage boundaries.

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

Short frames remain above M1. Mixed 16 MiB varied in the five-trial series. [CPU 2, 101 samples per group](../data/vrx-6e/inline.csv.gz) in old/new/new/old order gave 134.74 / 132.96 / 133.34 / 134.04 µs mixed and 51.69 / 50.41 / 50.53 / 51.73 µs contiguous. The short-series increase did not persist.

On RTX 5080, driver 620.73.04, SDL Vulkan, the [6B regression sweep](../data/vrx-6e/uploads/samples.csv.gz) matched 6D on draw, transfer and occupied-memory counts across 6,060 observations. All readbacks including gaps passed. [Run 1](../data/vrx-6e/uploads/percentiles.csv) retained 1 / 2 / 8,192 copies at 5.312 / 6.240 / 7,655 µs GPU. Alternating CPU rose to 147.41 µs then returned to 79.19 in unprobed run 3 versus 78.87 in 6D. Mixed 1,024 retained three copies at 106.30 µs GPU. [Twelve swapchain frames](../data/vrx-6e/demo.csv) measured 8,576 ns GPU and 16.27 ms CPU including waits. The comparison matched all 480,000 pixels. These GPU checks use the serial API. Keep the [integrated controls](../../TODO-DONE.md#6g-real-gpu-performance-and-integration) for later evaluation.
