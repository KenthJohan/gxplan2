# Upload allocation and fragmentation

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6B upload allocation and fragmentation

**Decision.** Mirror vertex, index and storage partitions in the existing mapping when their budgets fit. Let producers reserve equal elements in blocks. Keep the original request log and coalesce during compilation. These changes reduce the 8,192 alternating writes to two copies, preserve all zero tails and leave real gaps untouched. [Allocation contract](../../vendor/vrx/README.md#frame-allocation) and [upload path](../architecture.md#current-upload-path).

On 2026-12-14 we captured the [unchanged CPU series](../data/vrx-6b/unchanged-standard.csv) and [two unchanged GPU runs](../data/vrx-6b/unchanged-gpu/samples.csv.gz) at `9e80722` before edits. The [unchanged GPU summary](../data/vrx-6b/unchanged-gpu/percentiles.csv) reproduced 6A at 5.312 µs contiguous, 7.521 ms fragmented and 6.670 ms alternating in run 1. We then added test probes and collected the full sweep and mixed controls before changing any library source. Same host and build as [6A](controls.md#milestone-6a-controls), Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 GNU C11 `-O2`, SDL 3.5.0 Vulkan on GeForce RTX 5080, driver 620.73.04. See [runner commands](../../benchmarks/README.md#upload-experiments).

### Fixed 64 KiB sweep

One hidden 800 × 600 clear/store pass, three fenced slots. The sweep uses reference compilation to force exactly N equal storage uploads at contiguous offsets, regardless of the optimizer. Zero copies use the same pass and capacities. The stress and mixed scenes below measure the optimizer separately. The [Vulkan layer](../../benchmarks/support/gpu/vrx_gpu_time.c) sums actual `vkCmdCopyBuffer` regions and byte lengths for each render command buffer. The [checker](../../benchmarks/tools/vrx_gpu_samples.py) requires a timestamp pair, exact T2 agreement and positive GPU time for every frame. Downloads use separate command buffers.

Each variant below includes the whole sweep. Each of four runs per variant starts each scene with two correctness frames and three warm-ups, then retains 101 samples. Runs 1 and 3 use normal compiler clocks without backend probes. Runs 2 and 4 add [linker probes](../../benchmarks/vrx/gpu/vrx_upload_times.c). Tables use independent nearest ranks 51, 96 and 100. All times below are **µs** unless labeled otherwise.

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

The unchanged control and final direct runs use the same 1 MiB mapping and 256/64/512 KiB vertex/index/storage partitions per slot. The [three M5 patterns](baselines.md#destination-patterns) each request 8,192 × 5 B, use 40,960 B and transfer 65,536 B. The [GPU runner](../../benchmarks/vrx/gpu/vrx_gpu_controls.c) primes storage in all slots with `0xcd` for the 16 B stride and checks every gap, including the last one. The contiguous and alternating patterns have 8 B stride. Downloads check every useful byte and zero tail.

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

The [worker test](../../benchmarks/vrx/cpu/vrx_upload_workers.c) alternates policies and useful lengths on persistent threads with SDL doubles. [First run](../data/vrx-6b/workers-1.csv.gz), [second run](../data/vrx-6b/workers-2.csv.gz) and [checked percentiles](../data/vrx-6b/worker-percentiles.csv) cover 4,848 trials after one warm-up per group. Each frame compiles 8,192 requests to one 65,536 B copy and checks all bytes against the absolute destination pattern. Compiler clocks are off. Thread-local counters count failed atomic exchanges in this diagnostic build. Contention can change with instrumentation and scheduling. Use the standard and GPU runs for elapsed-time comparisons without spin counters.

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

Each linked sweep has 6,060 measured frames. Early control files predate the separate packing column. Runs without repacking do no extra payload copies. Each summary retains stage and total tails. Preserve these controls and rerun the direct, bulk, original shared and conditional cases on matching budgets in [6G](../../TODO-DONE.md#6g-real-gpu-performance-and-integration).

| Experiment in execution order | Raw observations | Per-run percentiles |
|---|---|---|
| Unchanged library, direct comparison budgets | [control](../data/vrx-6b/control/samples.csv.gz) | [Summary](../data/vrx-6b/control/percentiles.csv) |
| Unchanged library, shared comparison budgets | [shared](../data/vrx-6b/shared/samples.csv.gz) | [Summary](../data/vrx-6b/shared/percentiles.csv) |
| Grouped producer | [grouped](../data/vrx-6b/grouped/samples.csv.gz) | [Summary](../data/vrx-6b/grouped/percentiles.csv) |
| Post-join placement | [repack](../data/vrx-6b/repack/samples.csv.gz) | [Summary](../data/vrx-6b/repack/percentiles.csv) |
| Initial destination partitions | [arenas](../data/vrx-6b/arenas/samples.csv.gz) | [Summary](../data/vrx-6b/arenas/percentiles.csv) |
| Initial block API | [bulk](../data/vrx-6b/bulk/samples.csv.gz) | [Summary](../data/vrx-6b/bulk/percentiles.csv) |
| Individual calls with the block implementation | [direct](../data/vrx-6b/direct/samples.csv.gz) | [Summary](../data/vrx-6b/direct/percentiles.csv) |
| Incremental prototype | [incremental](../data/vrx-6b/incremental/samples.csv.gz) | [Summary](../data/vrx-6b/incremental/percentiles.csv) |
| Final partitions and individual calls | [final](../data/vrx-6b/final/samples.csv.gz) | [Summary](../data/vrx-6b/final/percentiles.csv) |
| Final partitions and block calls | [final-bulk](../data/vrx-6b/final-bulk/samples.csv.gz) | [Summary](../data/vrx-6b/final-bulk/percentiles.csv) |
| Final shared cursor | [final-shared](../data/vrx-6b/final-shared/samples.csv.gz) | [Summary](../data/vrx-6b/final-shared/percentiles.csv) |
| Conditional post-join placement | [conditional](../data/vrx-6b/conditional/samples.csv.gz) | [Summary](../data/vrx-6b/conditional/percentiles.csv) |

The [standard series](../data/vrx-6b/standard.csv) preserves all 32 M5 and 6A command and transfer counts and all 22 shared M1 logical results. It retains the historical tight staging budget for alternating writes. Its 8,192 copies expose the remaining cost when independent full source partitions cannot fit. Begin-through-compile optimized CPU medians in ns follow. The [6A repeat](../data/vrx-6a/standard-repeat.csv) is shown beside the first run because small trials varied. See [historical boundaries](../benchmarks.md#sources-and-measurement-boundaries).

| Workload | M1 | M5 | 6A / repeat | Unchanged | Final |
|---|---:|---:|---:|---:|---:|
| Contiguous | 27,691 | 67,697 | 86,983 / 68,188 | 70,632 | 48,801 |
| Fragmented | — | 109,535 | 106,329 / 106,139 | 111,359 | 91,551 |
| Interleaved | — | 104,455 | 104,295 / 110,668 | 113,673 | 95,378 |
| Mixed 16 MiB | — | 139,621 | 134,632 / 134,331 | 147,406 | 136,796 |

The contiguous individual path still costs 76% more CPU than M1, which replicated the transfer three times and lacked destination-aware requests. The [unchanged-budget GPU repeat](../data/vrx-6b/gpu/samples.csv.gz) and [summary](../data/vrx-6b/gpu/percentiles.csv) retain the original 6A workloads. Contiguous CPU fell to 64.85 µs with 5.312 µs GPU. Shared alternating and gapped storage still measured 6.78 and 7.67 ms GPU. The [twelve swapchain frames](../data/vrx-6b/demo.csv) measured 8,960 ns GPU and 16.32 ms CPU including waits versus 8,512 ns and 14.61 ms in 6A. This short paced series includes startup. The independent image check matched 480,000 pixels.
