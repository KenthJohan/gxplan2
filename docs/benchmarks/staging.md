# Staging budgets and upload strategies

[Benchmark index and measurement boundaries](../benchmarks.md)

## Milestone 6G.2 upload strategies and staging budgets

**Keep static meshes resident, reserve equal writes in blocks and mirror destination offsets when capacity allows.** Only one library change survived this experiment. [Copy planning](../../vendor/vrx/src/rendering/compiler/coalesce.c) now consumes the sealed table reservation in one step. The physical commands and logical validation are unchanged. Repacking and changing source quotas remain experiments.

### Reproducing the upload measurements

2026-12-16 on `80b54b3` plus this change. Linux 7.3.0-15-generic x86-64, Ryzen 7 7800X3D, SDL 3.5.0 Vulkan, GeForce RTX 5080 with NVIDIA 620.73.04 and the integrated Radeon with Mesa RADV 26.2.4 (Raphael/Mendocino). Both are physical devices. Same desktop host and ordinary scheduling, no fixed clocks. GNU C11, GCC 15.3.0, `-O2 -Wall -Wextra -Werror -pthread`, compiler clocks enabled, glslc and the [6G.1 Bake target and shader settings](scaling.md#reproducing-the-draw-measurements). The test layer asserts the device type and records its name.

```sh
# Unchanged source, before touching the probes or compiler
bash benchmarks/run.sh > /tmp/unchanged-standard.csv
bash benchmarks/run.sh --uploads /tmp/unchanged-uploads
bash benchmarks/run.sh --gpu-scaling /tmp/unchanged-scaling
for v in bulk shared conditional; do
    VRX_UPLOAD_EXPERIMENT="$v" bash benchmarks/run.sh --uploads "/tmp/unchanged-$v"
done

# Run once with the original coalesce.c for the planner control.
# Run on each available physical device with the final planner.
bash benchmarks/run.sh --gpu-staging /tmp/rtx
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json \
    bash benchmarks/run.sh --gpu-staging /tmp/amd
```

| Series | Raw frames | Median, P95, P99 | Cold geometry setup |
|---|---|---|---|
| Original 6G.1 harness | [8,080](../data/vrx-6g2/unchanged-scaling/samples.csv.gz) | [Scaling](../data/vrx-6g2/unchanged-scaling/percentiles.csv) | — |
| First RTX probe, discarded fill loop | [42,420](../data/vrx-6g2/pilot/samples.csv.gz) | [Pilot](../data/vrx-6g2/pilot/percentiles.csv.gz) | [Setup](../data/vrx-6g2/pilot/setup.csv) |
| RTX matched planner control | [42,420](../data/vrx-6g2/control/samples.csv.gz) | [Control](../data/vrx-6g2/control/percentiles.csv.gz) | [Setup](../data/vrx-6g2/control/setup.csv) |
| RTX sealed span | [42,420](../data/vrx-6g2/rtx/samples.csv.gz) | [RTX](../data/vrx-6g2/rtx/percentiles.csv.gz) | [Setup](../data/vrx-6g2/rtx/setup.csv) |
| Radeon sealed span | [42,420](../data/vrx-6g2/amd/samples.csv.gz) | [Radeon](../data/vrx-6g2/amd/percentiles.csv.gz) | [Setup](../data/vrx-6g2/amd/setup.csv) |

The pilot used the grouped producer even for a single geometry array. Full identical fill took about 1.8 ms continuous. Sharing the [original grid loop](../../benchmarks/vrx/gpu/vrx_gpu_grid.h) restored about 1.28 ms. Only the latter control is paired with the new planner. Workload order within each process is fixed. The [runner](../../benchmarks/vrx/gpu/vrx_gpu_staging.c) starts four processes in latency, throughput, throughput, latency order. Each covers 105 groups, one reference and one optimized check, three warm-ups and 101 measured frames. The [checker](../../benchmarks/tools/vrx_gpu_staging.py) requires all combinations, reconciles every render buffer including warm-ups against Vulkan regions, bytes, draws and instances, and checks CPU stage bounds. No logging or readback inside the sampled loop. Use independent nearest ranks 51, 96, 100. Tables show first-run continuous medians unless labeled otherwise. Times are µs except where marked.

| Field | Scope |
|---|---|
| Reserve, fill, record | Reserve staging and destination ranges including log, zero tails and matrix ownership. Then populate mapped payloads, then encode T1. The split producer retains slice results. Legacy 6B interleaves those steps |
| Select, repack | Preflight the source budget or decide placement, then time any additional CPU copies and request reordering. Both are in CPU total |
| Compile | Outer compile call. Allocation of generated tables, instance filling and copy planning are nested counters. Planning includes freezing and stable producer ordering |
| CPU and latency | [6B probes](../../benchmarks/vrx/gpu/vrx_upload_times.c) separate validation, SDL replay, submission and earlier slot wait within begin through submit. Serialized latency extends through the current fence. Continuous mode uses ordinary three-slot reuse, with no added wait |
| Device | A separate [Vulkan timestamp pair](../../benchmarks/support/gpu/vrx_gpu_time.c) at TRANSFER before the first buffer copy and at TRANSFER before render pass begin measures the upload interval, including intervening barriers and scheduling. For setup the end is before command buffer end. TOP to BOTTOM covers the entire command buffer. No-copy intervals are unavailable. Neither interval measures pure bus traffic |
| Rates | Decimal GB/s uses sum of transferred bytes divided by summed copy nanoseconds or, separately, summed intervals between consecutive device completions. Completed FPS includes idle time starting with the last warm-up. CPU submission intervals give a separate rate. Do not add CPU and GPU intervals |
| Capacity | Staging and each destination capacity are per slot. Multiply by three for retained buffer bytes. Occupied staging sums active partition heads or uses the shared head, including any disjoint repack. High is the largest addressed end. Peak follows [VRX accounting](../../vendor/vrx/README.md#measurements) plus active reordered-log scratch. Summary counters are maxima, which can occur on different budget frames. Raw samples retain the actual values |
| Scratch | Repacking retains the original and the new mapped ranges and uses 16 B of log scratch per producer, backed by a reusable 128 KiB array. Producer result arrays outside VRX hold up to 8,192 × 24 B or three arrays of 1,024 × 24 B for draws. CPU stacks, unused metadata, offscreen textures, test downloads and driver allocations are outside occupied VRX bytes |

### Resident geometry and dynamic updates

Use the [five 6G.1 scenes](scaling.md#scaling-results) at 100k with one inline encoder. Prefill one external library of all 100k meshes once per process, import the buffers and keep them alive through all fences. The same geometry indices, shader, material order, matrices, table contents and draws address either this library or new frame slices. The persistent option requires 6,600,000 extra resident bytes even in the one-mesh case. The test keeps that allocation live across both paths and outside the per-frame peak. Both paths retain the same 15 MiB source and 6/1/8 MiB GPU budgets per slot. This isolates an existing application choice. It does not measure a minimal one-mesh store or deforming meshes.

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

The unchanged [6B commands](../../benchmarks/README.md#upload-experiments) retained 6,060 samples each for [direct](../data/vrx-6g2/unchanged-uploads/samples.csv.gz), [bulk](../data/vrx-6g2/unchanged-bulk/samples.csv.gz), [shared](../data/vrx-6g2/unchanged-shared/samples.csv.gz) and [conditional](../data/vrx-6g2/unchanged-conditional/samples.csv.gz), including the eight fixed counts at 64 KiB. Interleaved CPU in probed run two was 77.0 / 50.7 / 6,704.6 / 113.4 µs in that order. The [6B direct result](allocation.md#destination-and-mixed-results) was 78.76 µs in its first run. Legacy GPU measurements cover whole command buffers.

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

Alternate dense storage and vertex writes. Each destination receives half the payload. Keep 16 MiB staging and 8/1/8 MiB destinations fixed. Compare untouched shared placement, forced packing and the [6B condition](allocation.md#placement-and-coalescing-decisions). The condition requires dense destinations, space for both images and at least 64 saved commands. It selects 128 and 1,024 requests in this sweep. Packing emits two regions and copies the full payload a second time on the host. The extra log uses 64 B to 16 KiB. At 8 MiB the two mapped images fill the entire slot.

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

Keep the sealed-span planner. Unique compilation fell by about 5% in both runs. Physical copies, T2 size, transferred bytes and occupied memory did not change. Mixed is a smaller win. A single table offers little opportunity. An [early version](../data/vrx-6g2/noninline-standard.csv) let GCC outline the physical-copy helper, raising contiguous planning from 11.43 to 21.55 µs in the standard suite. Marking that private helper inline restored the repeated control range. Individual planning intervals below a microsecond are sensitive to clock overhead.

### 6G.2 verification and comparison

All eight CPU suites passed with warnings as errors, including the [new source and destination gap tests](../../vendor/vrx/tests/coalesce.c), exact capacity, an invalid interior table mapping, stale revisions, overflow, worker failure, rollback and retry. The [planning suite](../../vendor/vrx/tests/planning.c) retains shuffled worker completion and byte comparisons. All 32 standard T2 streams from trial zero matched the [6F hashes](../data/vrx-6f/replay.sha256). The [808 extended trials](../data/vrx-6g2/extended.csv.gz) and [summary](../data/vrx-6g2/extended-summary.csv) passed.

Run the [shared commands](../../vendor/vrx/README.md#tests), `bash benchmarks/run.sh --extended`, `bake run examples/triangle -- --frames 4`, `bash benchmarks/run.sh --gpu`, `--gpu-scaling` and `--uploads` with fresh directories. Both Bake rebuilds, standalone installed headers, demo and README example compilation, four demo frames and 480,000 equal demo pixels passed. The [twelve paced frames](../data/vrx-6g2/demo.csv) measured 8,544 ns GPU and 16.59 ms CPU medians including startup, versus 8,848 ns / 15.86 ms in 6G.1. Clang 19 warnings and static analysis on changed units, clang-format, Bash syntax, strict mypy, SPIR-V validation, ASan, UBSan, leak detection, Doxygen and seven Mermaid renders passed.

The [final scaling series](../data/vrx-6g2/scaling/samples.csv.gz) and [summaries](../data/vrx-6g2/scaling/percentiles.csv) retained counts and footprints of all 8,080 original-harness observations. The first continuous unique 100k compile median moved from 3.192 to 3.039 ms. All 6,060 [direct 6B samples](../data/vrx-6g2/uploads/samples.csv.gz) retained counts and footprints. In [probed run two](../data/vrx-6g2/uploads/percentiles.csv) contiguous CPU moved from 64.62 to 65.40 µs with unchanged 5.312 µs GPU. For the new upload suite, readbacks compare every written byte, zero tails, sparse sentinels, absolute instance indices and all record words. All rendered groups check expected centers and 480,000 reference pixels. Static groups use the matching full-frame reference. Only selected frames are downloaded. The checker reconciles every measured and warm-up frame with native counts.

Standard one-worker optimized CPU in ns, five trials except short pair controls. The 22 shared [M1](../data/vrx-baseline.csv) rows agree on draws, instances and useful payload. All 32 rows retain [M5](../data/vrx-milestone-5.csv) counts, T1 and T2. The existing extra 12 peak bytes in optimized mixed 16 MiB remain. All [6G.1](../data/vrx-6g1/standard.csv), [unchanged](../data/vrx-6g2/unchanged-standard.csv) and [final](../data/vrx-6g2/standard.csv) counts and peaks agree.

| Scene | M1 | M5 | 6G.1 | Unchanged | Final |
|---|---:|---:|---:|---:|---:|
| Empty | 160 | 632 | 641 | 641 | 641 |
| One draw | 350 | 872 | 821 | 831 | 821 |
| Identical | 3,243,440 | 4,338,200 | 2,163,606 | 2,096,120 | 2,212,267 |
| Unique | 7,354,486 | 7,606,117 | 4,453,750 | 4,312,235 | 4,186,109 |
| Materials | 3,996,490 | 5,942,062 | 2,344,024 | 2,244,578 | 2,324,467 |
| Contiguous | 27,691 | 67,697 | 51,246 | 48,590 | 49,693 |
| Shared interleaved | — | 104,455 | 91,391 | 88,927 | 91,271 |

Identical rose 5.5% and materials 3.6% from the short unchanged run. The two longer full-frame compile comparisons above move in both directions. Keep those controls for [integrated regression checks](../../TODO-DONE.md#6g6-integrated-regression-evaluation). Single-worker small writes still exceed M1 CPU despite the reduction in bytes. Compare against the original [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries).

For [6G.3](../../TODO-DONE.md#6g3-scheduling-backend-replay-and-application-contention), retain the full and resident unique cases, equal native work and both timestamp domains. Measure direct SDL recording against VRX replay with the same geometry and bindings. Retain the shared sparse case to distinguish replay, queue saturation and slot waits. Replay code was untouched here.
