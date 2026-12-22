# Flecs and VRX integration experiments

[Benchmark index](../benchmarks.md) · [Benchmark](../../benchmarks/flecs/README.md) · [Raw data](../data/vrx-6h/)

**6H, 2026-12-17.** Keep stable application slots, bulk matrix reservations and per-worker counts published at the join. Group long compatible runs. Rebuilding the extracted CPU table beat individual dirty lookups at high change rates. Leave persistent GPU updates for 8B. No VRX API, compiler policy or dependency changed.

## Reproduction and measurement boundaries

Base `ed40035` plus this change. Linux x86-64, Ryzen 7 7800X3D, eight cores and 16 threads, GeForce RTX 5080, NVIDIA 620.73.04, SDL 3.5.0 Vulkan. GCC 15.3, GNU C11, `-O2 -Wall -Wextra -Werror -pthread`, sibling Flecs distribution `fa6554710` built separately with `-O2 -DFLECS_NDEBUG`. Bake debug builds provide separate integration checks. Normal desktop scheduling except the specified affinity tests. Run serially from the repository root.

```sh
d=$(mktemp -d)
bash benchmarks/run.sh > "$d/before.csv"
bash benchmarks/flecs/tools/run.sh "$d/flecs"
python3 -B benchmarks/flecs/tools/samples.py "$d/flecs"
python3 -B benchmarks/flecs/tools/samples.py docs/data/vrx-6h
bake rebuild vendor/vrx
bake rebuild examples/triangle
bake rebuild -r
bake rebuild benchmarks/flecs
bash vendor/vrx/tests/run.sh
bake run benchmarks/flecs -- check
bash benchmarks/run.sh > "$d/after.csv"
bash benchmarks/run.sh --gpu > "$d/demo.out"
PYTHONPATH=benchmarks/tools python3 -B -c 'from pathlib import Path; import sys, vrx_regression; vrx_regression.demo(Path(sys.argv[1]))' "$d"
```

[Counter control](../data/vrx-6h/control/samples.csv.gz) · [Control percentiles](../data/vrx-6h/control/percentiles.csv) · [Retained loop](../data/vrx-6h/published/samples.csv.gz) · [Retained percentiles](../data/vrx-6h/published/percentiles.csv) · [Checker](../../benchmarks/flecs/tools/samples.py)

Each build ran 75 configurations forward then backward. Per configuration, verify the first frame, warm three frame slots, measure 101 continuous frames, verify again, then collect 11 isolated frames with a device idle wait and verify the last. Each verification reads the entire target and renders the same step from direct slot descriptions without ECS extraction. The direct path records individual inputs, compiles and audits reference mode, then recompiles optimized for submission, including the million-particle control. The reference compiler's million individual draws are never submitted. A separate short run pinned the process to CPUs 2 and 3, including eight-worker cases. Both builds passed. The two builds ran consecutively, so the controls cannot exclude changes in machine load.

The [test-only replay](../../benchmarks/flecs/tools/vrx_flecs_audit.c) reconstructs mapped storage copies and checks each logical slot, matrix, mesh range, material, sampler and phase boundary against independent lexicographic ordering on the first extracted frame and the direct controls. It checks sequence plus local ID across splits. The library's SDL backend validates all submitted lists. Readbacks check for painted pixels and byte equality. Stored CRCs also matched across equivalent variants. The checker reconciled native Vulkan instances, indexed draws, copy regions and bytes on **30,300 continuous frames, 3,300 isolated frames and 150 oversubscription samples**. Counts and footprints agree between builds and orders. All eight scene targets fit.

| Field | Boundary |
|---|---|
| `maintain`, `query`, `propagate` | Apply structural and component changes, enumerate nonempty Flecs table spans, then publish world matrices. Static transforms are initialized at setup. |
| `extract`, `visibility`, `pack`, `record` | Gather to slot-indexed CPU descriptions, cull and project into view-local records, reserve and write geometry and matrices, then record T1. Include job launch and joins. |
| `compile`, `submit`, `frame` | Outer compile call, complete validating SDL submission including replay, and wall time from before maintenance through submission and tick join. Frame includes slot reuse and setup. |
| `process`, `busy`, `utilization` | Process CPU across threads, summed worker job wall intervals, and summed busy time divided by total worker budget times wall time. Busy includes descheduling. The coordinating thread is outside the pool. |
| `gpu`, `end_interval`, `latency` | Vulkan command-buffer timestamps including copies and rendering, consecutive GPU completion intervals including gaps, and separate start-through-device-idle time. Completed FPS uses total continuous intervals. No presentation. |
| `peak_B`, `allocations`, `requests` | [Occupied VRX bytes](../../vendor/vrx/README.md#measurements), producer matrix reservations, and total requests including geometry and emitted tables. Peak excludes Flecs, application scratch, spare capacity and driver memory. |
| `tables`, `migrated`, `replaced` | Matched nonempty tables, entities changing archetype, and deleted slots given new occupants. An inherited binding change removes then adds a base and counts one migrated entity. |

Times in raw files are ns. Zero latency or tick fields denote an inactive measurement. Summaries give independent nearest ranks 51, 96 and 100 for continuous times. Latency uses rank 6 of 11. P99 can change with one stall. Summary counts are medians. Ratios use sums. Paired values below are forward/reverse unless labeled otherwise.

## Isolating the 6G.6 regressions

[Grid samples](../data/vrx-6h/controls/grid.csv) · [Raw worker controls](../data/vrx-6h/controls/) · [All ranks](../data/vrx-6h/controls/percentiles.csv) · [Historical observation](integrated.md#single-worker-unique-regression)

The [grid control](../../benchmarks/flecs/tools/grid.c) rotates seven kernels in both directions in one binary, one warm-up and 101 samples per arm per run. It compares all generated bytes after timing. At 400 × 250, the original 6G.1 fused loop took 0.868/0.863 ms in host memory and 0.864/0.864 mapped. The current loop with the factored matrix calculation took 1.362/1.363 and 1.361/1.359 respectively. Matrix generation alone took about 0.547 ms in either destination. Copying all 13 MB of precomputed vertices, indices and matrices into staging took 0.208/0.209 ms. These are isolated kernels on one repeatedly cancelled slot, excluding reservation, compilation and GPU execution. The increase reproduced in the generation loop with either memory type. Do not assign it to ECS or infer the cause of the historical delta from compiler source order alone.

The [placement control](../../benchmarks/flecs/tools/controls.sh) retains the baseline replay oracle and unique 100k scene. Pin the caller to CPU 2. Compare the pool at `09abae0`, that pool padded by eight bytes, and the current pool, on the same renderer build. Reverse placement and pool order for run two. Each group uses a persistent producer and 101 trials after one warm-up.

| Producer placement | Old record ms | Padded ms | Current ms |
|---|---:|---:|---:|
| Same CPU 2 | 1.308/1.316 | 1.314/1.318 | 1.317/1.313 |
| SMT sibling 10 | 1.356/1.357 | 1.363/1.362 | 1.361/1.359 |
| Different core 3 | 1.631/1.610 | 1.612/1.603 | 1.624/1.621 |

Placement alone spans the earlier regression. Neither the extra pool field nor the dispatch change reproduced it at fixed placement. The original runs lack affinity traces. Keep the historical observations without claiming a particular migration.

## Parallel extraction and allocation

The first projection loop incremented adjacent lane counts inside the entity loop. The [control diff](../../benchmarks/flecs/tools/counters.diff) reconstructs it in temporary sources. Keeping a local count and publishing it once reduced four-worker forest projection from 3.644/3.171 to 0.601/0.539 ms and particle projection from 36.524/30.918 to 5.802/5.761 ms. Forest process CPU in run one fell from 17.89 to 6.13 ms. This is consistent with false sharing. No coherence counters were collected. Frame medians improved in 83 of 84 multi-worker comparisons. The exception was eight-worker per-entity allocation in run one, where packing alone took 13.48 ms. Keep counts local.

Flecs enumeration supplies borrowed spans. Workers partition flattened rows, write disjoint slots and then use exclusive encoders. Reuse the pool for compiler jobs. The nested dispatch test saturates the pool with two batches and checks that every child runs once even on failure. Structural work occurs after producer joins and can delete entities while earlier GPU slots remain unretired. The GPU sees copied values only. Actual fence signal timing relative to each deletion was not observed.

With one input per forest tree, recording medians at 1/2/4/8 workers were 1,318/669/380/274 µs forward and 1,313/663/339/272 reverse. Frame time fell from 5.21/5.24 to 1.78/1.77 ms. Process CPU rose from 5.22/5.26 to 7.95/7.83 ms. In the 50k asteroid relationship layout, each query batch crossing a worker boundary is split. Each policy still emitted three physical copies, 4,066,000 bytes and 1,000 draws at the median.

| Reservation | Four-worker count | Pack µs | Frame ms | Frame P99 ms | Process ms |
|---|---:|---:|---:|---:|---:|
| Entity | 50,000 | 5,303/4,852 | 7.21/6.72 | 7.94/7.44 | 24.91/22.94 |
| Query batch | 1,000 | 112/86 | 1.82/1.75 | 2.29/2.17 | 3.87/3.70 |
| Worker | 4 | 44/47 | 1.70/1.72 | 2.13/1.97 | 3.51/3.56 |
| Whole | 1 | 48/50 | 1.72/1.71 | 2.27/2.14 | 3.62/3.56 |

Per-entity packing rose from 0.56/0.55 ms at one worker to 13.48/7.12 ms at eight. Coalescing cannot recover time spent contending on reservations. Prefer whole or worker-sized allocations when counts are known.

## Grouping and layouts

Four workers, per-entity handles, whole allocation, full extraction. One indexed input per object-view versus contiguous equal-state packets. Only consecutive slots at equal depth, phase, geometry, material and consecutive matrix offsets may group. The pipeline is fixed. Logical phase order still applies. The 16,384-instance device limit forces splits. UI overlaps pairs with descending materials. The final mixed phase overlaps groups of four with depth ties. Both scenes migrate 1% of their entities each step.

| Scene | Median packets, individual → grouped | Native draws | Frame ms, individual → grouped | Grouped P99 ms | Grouped FPS |
|---|---:|---:|---:|---:|---:|
| Forest 100k | 100,000 → 4 | 7 | 2.13/2.04 → 1.51/1.51 | 1.86/1.75 | 659/662 |
| Asteroids 50k | 50,000 → 2,000 | 1,000 | 1.55/1.57 → 1.00/0.99 | 1.19/1.09 | 973/1,002 |
| City 100k, two views | 200,000 → 8 | 14 | 4.33/4.39 → 2.89/2.92 | 3.36/3.63 | 345/336 |
| Crowd 100k | 100,000 → 4 | 7 | 2.17/2.10 → 1.50/1.37 | 1.80/1.52 | 653/722 |
| Particles 1M | 1,000,000 → 4 | 62 | 34.79/34.29 → 23.17/24.03 | 24.41/26.51 | 43/41 |
| Mixed world 100k | 100,000 → 43,750 | 25,030 | 8.38/8.29 → 8.37/8.19 | 10.56/9.95 | 117/122 |
| UI 10k | 10,000 → 10,000 | 10,000 | 1.76/1.73 → 1.74/1.75 | 2.26/2.46 | 558/555 |

Forest recording fell from 380/339 to 48/48 µs and compilation from 408/396 to 63/63. GPU medians remained 338/350 versus 343/349 µs. Occupied VRX bytes fell from 19.33 to 8.13 MB. One million dynamic particles peaked at 193.25 versus 81.25 MB, with the same 80,000,068 transferred bytes. Grouped serialized latency was 24.86/24.72 ms. The grid exceeds the pixel count, so exact expansion checks matter. The simpler shader reads matrix indices. The audit checks logical IDs separately. Mixed submission still took about 5.9 ms. Avoid assuming that fewer input packets matter when binding and replay dominate, or scanning UI for incompatible runs will pay.

Asteroids use 1,000 packed meshes and ten sampled textures. Every step rotates 500 bindings. Table order affects the length of legal consecutive runs. The direct and external layouts retain one table. Relationships target descriptions, shared components use inherited bindings, and the hybrid pairs a per-entity mesh with a material relationship. Global phase sorting still yields equivalent physical work.

| Grouped layout | Median tables | Entities migrated per step | Packets | Maintenance µs | Record µs | Frame ms |
|---|---:|---:|---:|---:|---:|---:|
| Handles | 1 | 0 | 2,000 | 9/9 | 38/36 | 1.00/0.99 |
| Relationship | 1,000 | 500 | 11,000 | 163/163 | 71/71 | 1.24/1.25 |
| Shared | 1,000 | 500 | 11,000 | 258/161 | 75/70 | 1.39/1.26 |
| External | 1 | 0 | 2,000 | 3/4 | 37/38 | 1.01/1.01 |
| Hybrid | 10 | 500 | 28,500 | 73/71 | 147/157 | 1.56/1.62 |

With relationships, grouped extraction took 49/49 µs versus 172/170 for handles. Extra maintenance and fragmented runs outweighed that saving. Retain the simple handle control. This layout starts with 50 consecutive objects per mesh. The ranking may change for differently ordered worlds.

## Visibility and reuse

City uses two overlapping orthographic frusta in separate halves of one target. Each sees 240 of 400 static columns with 250 objects per column. There are 120k visible object-view pairs including 20k objects visible twice. The direct scene selects columns by integer ID. The full control projects all 200k instances and relies on clipping. Entity tests check horizontal bounds before packing. Group tests use one enclosing bound per column. All rows lie inside the vertical planes. Both cullers produced the exact visible sets and matching combined images. Reuse shares CPU records and leaves projection, ordering and matrices per view.

| Grouped policy | Extract µs | Visibility and projection µs | GPU µs | Frame ms | Completed FPS |
|---|---:|---:|---:|---:|---:|
| All, rebuild twice | 320/289 | 1,299/1,311 | 558/581 | 2.89/2.92 | 345/336 |
| All, reuse | 425/419 | 1,345/1,352 | 644/655 | 2.87/2.95 | 349/337 |
| Entity, rebuild twice | 448/439 | 1,295/1,258 | 414/415 | 2.38/2.39 | 420/421 |
| Entity, reuse | 379/384 | 1,314/1,289 | 414/412 | 2.36/2.34 | 424/428 |
| Column, rebuild twice | 445/449 | 1,240/1,238 | 413/413 | 2.35/2.36 | 430/427 |
| Column, reuse | 377/378 | 1,293/1,275 | 413/406 | 2.30/2.28 | 436/448 |

Culling cut transfers from 16,000,068 to 9,600,068 B and draws from 14 to eight. Reuse saved a further 51/74 µs of median frame time with column culling. Full-view extraction was faster in the repeated arm despite gathering twice. The full-view arms ran at different positions in the suite and frame medians disagree on the winner. Keep sharing optional. This experiment excludes spatial index maintenance, moving bounds and general six-plane intersection.

## Incremental extraction and replay

[Range lengths](../data/vrx-6h/ranges.csv) · [Slot generator](../../benchmarks/flecs/tools/patterns.py) · [Application update loop](../../benchmarks/flecs/src/Vrx.c)

One worker, 100k slots. At step S select exactly the requested percentage by taking slots whose `(slot * stride + 137 * S) % 100000` is below the change count. Stride is one for clustered and 7,919 for scattered. Process in increasing slot order. Replace every hundredth changed entity, starting at rank zero. Toggle the next entity's archetype and update all selected matrices and materials. The first timed step is 5. The generator independently inverts the permutation. For example, `python3 -B benchmarks/flecs/tools/patterns.py 5 10 scattered` emits the first 10% scattered frame. The range table records length × frequency and verifies the sum, count and maximum at every step. Clustered runs can wrap at slot zero.

Both arms maintain the same change stream and run the same query. Full extraction gathers the complete 72-byte CPU records from table spans. Incremental extraction follows current entity generations for selected slots. Both record all draws and pack fresh frame-local matrices. Dirty matrix demand is 64 bytes per changed slot. **Actual useful bytes remain 8,000,066 and physical transfers remain three copies totaling 8,000,068 bytes per frame**, including geometry and instance records. These measurements do not establish a persistent GPU update threshold.

| Changed | Median clustered / scattered ranges | Scattered longest, median | Clustered extract µs, full → incremental | Scattered extract µs, full → incremental | Clustered frame ms, full → incremental | Scattered frame ms, full → incremental |
|---|---:|---:|---:|---:|---:|---:|
| 0% | 0 / 0 | 0 | 347/363 → <1/<1 | 366/247 → <1/<1 | 3.43/3.37 → 3.14/3.06 | 3.39/3.43 → 3.14/3.17 |
| 1% | 1 / 1,000 | 1 | 233/332 → 16/13 | 255/302 → 37/56 | 3.43/3.53 → 3.26/3.15 | 4.02/4.05 → 3.74/3.82 |
| 5% | 1 / 5,000 | 1 | 235/236 → 51/48 | 230/230 → 90/90 | 3.63/3.51 → 3.38/3.17 | 4.27/4.19 → 4.16/4.01 |
| 10% | 2 / 7,919 | 2 | 220/222 → 95/108 | 231/242 → 130/132 | 3.69/3.70 → 3.58/3.47 | 4.36/4.40 → 4.20/4.18 |
| 25% | 2 / 7,919 | 4 | 229/232 → 232/226 | 238/246 → 272/273 | 3.73/4.14 → 3.94/4.11 | 4.81/4.64 → 4.59/4.85 |
| 50% | 2 / 7,919 | 7 | 237/245 → 399/397 | 248/242 → 481/461 | 4.65/4.40 → 4.40/4.49 | 5.49/5.45 → 5.78/5.41 |
| 100% | 1 / 1 | 100,000 | 231/227 → 800/794 | 230/226 → 802/829 | 5.64/5.75 → 6.34/6.38 | 5.77/5.82 → 6.30/6.39 |

Incremental extraction and frame time improved through 10% in both orders. At 25% the scattered lookup cost already exceeded rebuilding, and both patterns changed frame ranking between runs. At 50% and 100% full extraction consistently cost less. Frame medians agreed on the winner again at 100%. Scattering also fragments subsequent grouping. At 10% the median input count was 22,948 versus 111 clustered, both with 15 draws. Match patterns as well as density.

## Simulation overlap

The crowd test shares the [6G.3B orbit kernel](../../benchmarks/support/simulation/vrx_simulation.h) with the [independent process](../../benchmarks/support/simulation/vrx_simulation.c). After 100 warm ticks, each frame publishes the prior tick's transforms and dispatches exactly one new tick over 100k positions, velocities and matrices. Extraction reads only the published render matrix and binding columns. A scalar orbit check covers all 64 initial speeds at image checkpoints. Both arms render 100k instances in seven draws. Shared uses one eight-worker FIFO and separate uses four simulation and four rendering workers. Both have a coordinating thread. Nested synchronous calls on the same pool execute inline.

| Pools | Completed FPS | Ticks/s | Frame median / P99 ms, run 1 | Frame median / P99 ms, run 2 | Tick median / P99 µs, run 1 | Tick median / P99 µs, run 2 | Process ms | Worker occupancy |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Shared | 520/567 | 520/567 | 1.90 / 2.13 | 1.73 / 1.96 | 168 / 276 | 112 / 161 | 8.73/8.16 | 51/52% |
| Separate | 415/433 | 415/433 | 2.36 / 2.90 | 2.25 / 2.62 | 175 / 207 | 171 / 205 | 7.27/7.09 | 34/34% |

Tick time ends at the final simulation job's completion. Tick rate counts completion intervals including gaps, so one tick per frame couples rates. Sharing raised throughput and aggregate CPU. The tick P99 ranking reversed. Keep [6G.3B sustained competition](contention.md#real-frames-with-competing-simulation) as a separate control. Its simulation ran continuously in a different process using Flecs progress. The integrated test uses an application scheduler and does not establish unconstrained tick throughput.

## Inputs to the graph design

| Future consumer | Evidence and design input |
|---|---|
| 7, dependencies | Distinguish application-owned published state from simulation writes for the next tick. Represent the publication join before view readers. Join extraction before compilation. Keep CPU table pointers and Flecs IDs out of GPU resources. |
| 7–8, lifetime | A shared extraction has two view consumers. Hold its data through the last reader. Keep visibility, phase, depth, projection and ordered indices per view. Replacing an occupant invalidates the slot even when its numerical index survives. Retire GPU references by fence. |
| 8B, persistent updates | Replay all seven densities, especially 10–25%. Compare full, exact runs and dirty pages at fixed useful work. Model initialized writable ranges and untouched gaps. Charge tracking, migration, generation checks, memory and upload cost separately. |
| 9, GPU visibility | Reuse both cameras and check 120k visible pairs, including the shared 20k objects. Preserve painter order and logical identities after compaction. Compare against both CPU cullers. |

## Regression and verification

[Before](../data/vrx-6h/before.csv) · [After](../data/vrx-6h/after.csv) · [6G.6](../data/vrx-6g6/base.csv) · [M1](../data/vrx-baseline.csv) · [Demo](../data/vrx-6h/demo.csv)

The 32 standard CPU rows matched 6G.6 and each other on work and footprints. For single-worker optimized identical/unique 100k, median-trial CPU ms went from 3.24/7.35 in M1 to 2.09/4.18 in 6G.6, 2.12/4.15 before and 2.15/4.14 after. After recording was 1.43/1.38 and compilation 0.72/2.76 ms. M1 excluded frame begin and moved 24 MB versus 8 MB here. These short runs use SDL doubles through compilation. Neither historical series measured integrated extraction. The 12-frame demo retained two draws and 148 B. Against [6G.6](../data/vrx-6g6/demo.csv), presentation-paced CPU moved from 14.02 to 14.96 ms, compile from 3.73 to 3.72 µs and GPU from 8.93 to 8.74 µs.

Independent library and demo builds, recursive Bake rebuild, debug app matrix, all eight warnings-as-errors CPU suites, demo readbacks and Vulkan timestamps passed. The standalone simulation, scaling and staging translation units, public-header consumers, shell syntax, changed C formatting, shader regeneration and mypy checks passed. The app uses Linux pthreads and SDL Vulkan. Results cover synthetic grids and one desktop GPU. No ranking is claimed for other hardware or renderers.
