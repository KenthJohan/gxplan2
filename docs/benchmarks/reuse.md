# 8.1.3 Verify reuse and measure frame cost

Verified 2026-12-24 on the library at `3d1ddb0` with the probes in this change. Pass merging and transient pooling stayed off. **A stable plan removed graph rebuilding on every compatible frame.** On this RTX the payoff depended on what replaced the build. With 100k reads of one dispatch output, both backends recovered setup in one frame. At 10k indexed inputs or 128 distinct producers, current binding checks cost more than fresh scheduling saved. Compact scenes compiled faster with little consistent effect on completed FPS.

## Counting builds and checking execution

The [reuse test](../../vendor/vrx/tests/reuse.c) counts calls to definition compilation, dependency construction, schedule selection and frame instantiation separately. A revision number alone cannot detect another traversal. The counters check each transition in both compile modes. Each definition allows two root choices.

| Cumulative state per mode | Definitions | Dependencies | Schedules | Instantiation attempts |
|---|---:|---:|---:|---:|
| Initial setup | 1 | 1 | 2 | 0 |
| 0, 1, 100, 10k draws, then 10k with five instances each | 1 | 1 | 2 | 5 |
| Replace 36 B with 128 B at offset 16, shrink to two, empty, refill to 10k, then triple instances | 1 | 1 | 2 | 9 |
| Reject the fourth vertex, then accept the old range | 1 | 1 | 2 | 11 |
| Compile the replacement, accept four vertices, then 10k draws with two instances | 2 | 2 | 4 | 13 |

The fourth vertex extends the read into an observable overwrite at relative bytes [12, 24). The original plan rejected the undeclared read while mapped, without publishing commands. The [replacement](../../vendor/vrx/tests/support/plan_inputs.h) added the write-after-read edge from work 9 to 1. Only the caller compiled a new definition. Successful lists passed independent command validation before cancellation on the test backend. [Dynamic frames](dynamic-lists.md) cover choice changes, compatibility, failed submissions and delayed retirement.

The [separate GPU audit](../../benchmarks/vrx/gpu/graph/current.sh) ran the same 13 scenes on SDL GPU and native Vulkan in optimized and reference modes. The explicit scene remains explicit in each sequence. [Fresh](../data/vrx-813/graph/audit.csv) matched 8.1.2. [Plan](../data/vrx-813/graph/plan.csv) preserved live order, dependencies and reasons, culling, effects, native copy counts, images, GPU buffer readbacks and retirement. Stable bounds describe each distinct read once. That changes the access count from 100,003 to four on repeated reads and 30,001 to four on resident geometry, with the same physical work.

For exact comparison the audit reserves real, unique frame generations before plan revisions consume identities. The allocator consumes them in the historical order. No command field is rewritten. Normal timing and tests retain production generation order. Fresh and plan files compared directly on each backend. Both matched [7H's original streams and decoded references](compact-asteroids.md#graph-control-for-81) in their own mode. Optimized and reference T2 totalled 1,500,212 and 3,531,452 B respectively. Each mode had 685,120 B of tables and 42,820 record references. The [263 hashes](../data/vrx-813/graph/outputs.sha256) include the portable traces and match 8.1.2.

The [decoder](../../benchmarks/vrx/gpu/graph/audit.h) follows actual table bases and draw counts and checks addresses, sequences and local IDs. The [7F.2 comparison](../data/vrx-7f2/frames/outputs.sha256) keeps T2 and other unchanged bytes intact. It checks divisibility and converts only the first word of each generated 64-byte-matrix reference from byte offset to matrix index. The resulting streams match the original hashes. The corresponding inverse shader edit reproduces the old shader hashes. [Executed shaders](../data/vrx-813/graph/shaders.sha256) match 7H.

## Paired frame cost

Linux x86-64, Ryzen 7 7800X3D, GeForce RTX 5080, NVIDIA 620.73.04, SDL 3.5.0, Vulkan 1.4.357, GCC 15.3.0, GNU C11, `-O2 -pthread`, Bake debug Flecs for the compact example. One recording worker, optimized compiler, offscreen, no clock lock or CPU affinity. The [builder](../../benchmarks/vrx/gpu/graph/paired.sh) links each historical workload to its own library at 7H (`92c15e2`) and 7I (`11be242`). Fresh uses the 7I compact recorder with the current library. Plan uses the current example. The current matrix paths share an executable. Explicit has no plan.

Each of four rounds reversed the preceding order of versions, workloads and backends. Processes drained after 32 warm-ups, then timed 3,001 paused 1120 × 700 compact frames or 101 matrix frames including a final drain. Every frame matched input and emitted work, command size, transfers and timestamp coverage. Every window matched its final 7H image. Simulation, events, setup, capture, presentation and public graph inspection stayed outside timing. CPU frame time ends with submission and includes slot waits. Process CPU comes from the process clock over the drained window. GPU timestamps include transfers and execution and overlap host work.

[404,184 samples including warm-ups](../data/vrx-813/paired/frames.csv.gz) · [248 windows and builds](../data/vrx-813/paired/windows.csv) · [P50, P95, P99 and work](../data/vrx-813/paired/summary.csv) · [Pairwise savings and recovery](../data/vrx-813/paired/recovery.csv)

Rates are medians of completed FPS. Changes are medians of within-round percentages. Each cell gives SDL / Vulkan. [7F.2 live](../data/vrx-7f2/frames/summary.csv) gives historical context using five warm-ups, earlier recording and no matched device timers. Its rates are reciprocals of median completed frame time. Compact inputs had no 7F.2 counterpart.

| Inputs | 7F.2 | 7H | 7I | Fresh | Plan | Plan vs fresh |
|---|---:|---:|---:|---:|---:|---:|
| 96 scene | — | 85,296 / 79,428 | 85,360 / 79,236 | 86,184 / 79,408 | 83,798 / 79,124 | −2.89% / −0.26% |
| 96 overlay | — | 52,931 / 47,539 | 52,732 / 47,399 | 52,737 / 46,961 | 53,050 / 47,335 | +0.57% / +0.52% |
| 512 scene | — | 63,928 / 62,628 | 64,297 / 61,416 | 64,359 / 61,736 | 63,369 / 62,364 | −1.78% / +0.56% |
| 512 overlay | — | 41,662 / 38,542 | 42,287 / 38,448 | 42,293 / 38,365 | 41,757 / 38,421 | −1.68% / +0.39% |
| 10k resident | 774 / 777 | 759 / 759 | 1,256 / 1,266 | 1,263 / 1,235 | 1,072 / 1,066 | −15.23% / −14.10% |
| 10k explicit | 2,813 / 2,822 | 2,594 / 2,588 | 3,488 / 3,626 | 3,615 / 3,478 | — | — |
| 100k repeated reads | 69.1 / 69.3 | 69.2 / 72.1 | 90.3 / 94.6 | 84.0 / 88.8 | 105.2 / 111.7 | +25.70% / +25.95% |
| 128 unique pairs | 4,520 / 1,839 | 4,594 / 1,852 | 4,500 / 1,852 | 4,460 / 1,840 | 2,199 / 1,817 | −50.51% / −1.03% |

### Setup and recovery

[Cold setup](../../benchmarks/vrx/gpu/graph/setup.h) is the first call to `vrx_plan_compile` per process, including capture, checks, expansion, projection and allocations. It excludes preparing the descriptor and renderer creation. Projection includes dependencies, schedule construction and publication. The projection column removes the nested lifetime interval **per sample**. Each compact build covers both roots, each matrix build one. No timed frame rebuilt a graph. Times are median µs, SDL / Vulkan.

| Inputs | Full build | Expansion | Projection less lifetimes | Lifetimes | CPU recovery frames | Completed recovery frames |
|---|---:|---:|---:|---:|---:|---:|
| 96 scene | 15.47 / 14.16 | 3.32 / 2.54 | 5.52 / 4.05 | 2.10 / 1.95 | 21 / 22 | — / — |
| 96 overlay | 13.19 / 14.71 | 2.63 / 3.03 | 4.88 / 4.02 | 1.94 / 2.02 | 17 / — | 124 / 136 |
| 512 scene | 12.56 / 14.10 | 2.47 / 2.57 | 4.97 / 4.18 | 2.00 / 2.05 | 18 / 19 | — / 156 |
| 512 overlay | 13.15 / 13.46 | 3.32 / 2.43 | 4.85 / 4.09 | 1.99 / 1.96 | 18 / — | — / 133 |
| Resident | 5.84 / 6.11 | 1.64 / 1.81 | 1.92 / 1.76 | 0.93 / 0.98 | — / — | — / — |
| Reads | 7.04 / 7.28 | 1.95 / 1.84 | 2.33 / 2.36 | 1.16 / 1.06 | 1 / 1 | 1 / 1 |
| Unique | 142.70 / 149.26 | 38.37 / 38.12 | 42.38 / 46.81 | 19.84 / 19.74 | — / 695 | — / — |

Recovery rounds median build time divided by the median paired saving up to a whole frame. CPU uses frame P50 and completed uses elapsed time per frame including drain. A dash means nonpositive saving. The [per-pair calculation](../../benchmarks/vrx/gpu/graph/recovery.py) instead divides within each round. These estimates assume the same workload repeats. For example, 695 frames depends on just 0.215 µs of Vulkan wall time including waits while process CPU more than doubled. Only repeated reads consistently recovered setup across both APIs and both boundaries.

### What changes each frame

[Stage clocks](../../benchmarks/vrx/gpu/graph/intervals.h) separate extraction or matrix fill from recording between backend begin and compile. Camera writes stay in recording. Resolution includes registry snapshot and join. Fresh expands logical accesses and builds a private execution schedule without public lifetime publication. Plan binds a retained choice and checks current ranges, sharing and draw selections. Both validate packets and later validate actual commands before unmap. The table shows SDL medians of per-window P50 in µs, fresh → plan. Expansion and schedule occur only on fresh frames, binding only on plan frames. The [full table](../data/vrx-813/paired/summary.csv) includes both backends, gathering, partitioning, allocation, table generation and copy planning. Nested and independently summarized times do not add.

| Inputs | Prepare | Record | Resolve | Expand + schedule | Bind | Packets | Sort | Batch | Emit | Compile | Submission check |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 96 scene | 0.89 → 0.87 | 0.22 → 0.20 | 0.38 → 0.22 | 0.29 + 0.45 | 0.41 | 0.04 → 0.04 | 0.03 → 0.03 | 0.03 → 0.03 | 0.06 → 0.07 | 1.69 → 1.13 | 0.34 → 0.33 |
| 512 overlay | 2.97 → 2.82 | 0.24 → 0.22 | 0.45 → 0.24 | 0.33 + 0.58 | 0.42 | 0.04 → 0.05 | 0.03 → 0.04 | 0.03 → 0.04 | 0.09 → 0.09 | 2.23 → 1.49 | 1.13 → 1.11 |
| Resident | 15.8 → 15.6 | 206 → 205 | 269 → 267 | 68 + 89 | 299 | 38 → 38 | 6.2 → 6.2 | 3.0 → 3.0 | 0.11 → 0.12 | 532 → 675 | 17 → 17 |
| Reads | 0 → 0 | 2,036 → 2,033 | 1,866 → 1,818 | 403 + 2,974 | 1,064 | 305 → 303 | 62 → 63 | 189 → 198 | 507 → 512 | 6,895 → 4,538 | 727 → 720 |
| Unique | 0 → 0 | 8.2 → 7.2 | 18.1 → 8.4 | 8.4 + 16.2 | 269 | 0.62 → 0.61 | 0.11 → 0.12 | 0.27 → 0.25 | 1.77 → 1.79 | 51 → 282 | 4.05 → 4.07 |

**Work moved across boundaries.** The 7H caller built logical input data alongside packets. At 100k reads on SDL, 7H → 7I reduced recording from 4.44 to 2.04 ms and expansion from 2.01 to 0.41 ms. Resolving names and ranges in the join took resolution from 0.1 to 1,533 µs. Scheduling went from 2.77 to 2.90 ms. Current fresh resolution reached 1.87 ms and submission validation 727 µs against 511 µs at 7I, including [independent geometry verification](dynamic-lists.md#selection-and-memory-cost). No single timer isolates that revision's entire change. With reuse, frame P50 dropped from 11.88 to 9.47 ms on SDL and 11.25 to 8.95 ms on Vulkan. Median GPU time stayed within 169–175 µs.

**Resident cost.** Each frame records 10k indexed packets and emits one draw with 800,000 useful bytes transferred. T2 is 196 B with the graph and 192 B explicit. [Binding](../../vendor/vrx/src/compiler/instantiate.c) checks vertex, index and instance ranges for every indexed packet, even when they batch. Vulkan spent 305 µs binding after 266 µs resolving, against 71 + 93 µs expanding and scheduling fresh. Frame P50 rose from 811 to 927 µs and GPU stayed near 42 µs. All eight pairs lost. The 7H explicit loop also prepared graph metadata, which the later explicit loop omits. Keep the matched fresh control.

**Distinct producers.** There are 257 versions and 385 accesses. The current loops visit 32,896 version pairs for sharing and scan 8,256 access entries for 128 vertex permissions. These counts follow from the [scene declarations](../../benchmarks/vrx/gpu/graph/definition.h) and loop bounds. The measured binding interval combines both and other checks. On Vulkan it took 260 µs against 9 + 17 µs for expansion and scheduling. Process CPU went from 201 to 420 µs per completed frame. A roughly 530 µs GPU interval hid much of the cost. SDL GPU took about 92–94 µs and frame P50 rose from 221 to 451 µs. No change to checking or binding policy was tested here.

### Compact repeat

To recheck the [7I variation](recording.md#regression-investigation), eight further rounds reversed only the fresh and plan comparison across the whole compact matrix. [Raw frames](../data/vrx-813/compact/frames.csv.gz) · [128 windows](../data/vrx-813/compact/windows.csv) · [Percentiles](../data/vrx-813/compact/summary.csv) · [Recovery](../data/vrx-813/compact/recovery.csv) · [Memory](../data/vrx-813/compact/memory.csv)

| Inputs | Paired FPS change, SDL / Vulkan | Compile µs SDL | Compile µs Vulkan | GPU µs Vulkan |
|---|---:|---:|---:|---:|
| 96 scene | −2.45% / −1.89% | 1.69 → 1.10 | 1.71 → 1.13 | 6.21 → 6.18 |
| 96 overlay | +0.84% / −0.36% | 1.95 → 1.22 | 2.01 → 1.22 | 14.53 → 14.51 |
| 512 scene | −0.03% / +0.62% | 1.94 → 1.35 | 1.95 → 1.35 | 9.65 → 9.63 |
| 512 overlay | +0.17% / +0.06% | 2.25 → 1.46 | 2.28 → 1.46 | 19.74 → 19.76 |

The original small-frame 7I compile penalty is visible in the main run. The 96 scene went from 1.50 to 1.65 µs on SDL and 1.55 to 1.63 µs on Vulkan. Reuse recovered that time in both runs. Process CPU fell on every repeated compact case, but the 96 scene lost completed FPS in six of eight SDL pairs and five of eight Vulkan pairs. SDL frame P99 rose from 28.5 to 33.9 µs. For the Vulkan 512 overlay, P50 rose from 18.8 to 26.2 µs despite process CPU falling from 18.1 to 17.2 µs. Slot waits and scheduling affect this boundary. The runs establish no general compact throughput improvement or interactive pacing result.

## Scratch and retained capacity

The [7F.2 checker](../../benchmarks/vrx/gpu/graph/check.py) previously accepted identical errors on both backends. It now derives span and graph high water from input counts, group and pass counts and the frozen x86-64 layout. Concurrent used and reserved totals must each lie between the largest category peak and the sum of category peaks. Reservations must cover occupied storage and declared component buffers. [Mutation tests](../../benchmarks/vrx/gpu/graph/test_check.py) zero each capacity after 100k draws and inflate the small frame's builder reservation tenfold on both backends. All three fail independently. The unmodified archive reproduces its summary.

A separate [allocation probe](../../benchmarks/vrx/gpu/graph/space.h) records allocation and release events during one build and one frame per workload, outside the performance run. It tracks requested heap bytes across logical expansion and private scheduling together, or during plan setup and frame binding separately. Scratch counts concurrent temporary blocks. Setup peak also includes blocks that survive return. Reallocation replaces the old block. This excludes stack, allocator overhead, driver storage, caller inputs and allocations outside those intervals. **Binding requested zero heap bytes** in every measured plan case. [Both backends agreed](../data/vrx-813/paired/memory.csv).

| Workload | 7H frame scratch B | 7I frame scratch B | Fresh frame scratch B | Setup peak B | Setup scratch B | Retained plan B | Fresh → plan compiler capacity B |
|---|---:|---:|---:|---:|---:|---:|---:|
| Compact scene | 2,528 | 2,224 | 2,236 | 6,454 | 1,948 | 5,054 | 528,472 → 527,312 |
| Compact overlay | 3,104 | 2,800 | 2,800 | 6,454 | 1,948 | 5,054 | 529,256 → 528,096 |
| Resident | 2,880,528 | 2,880,448 | 2,880,460 | 2,948 | 488 | 2,512 | 14,082,080 → 14,082,104 |
| Explicit | 0 | 0 | 0 | — | — | — | 480,892 |
| Reads | 28,195,072 | 13,794,992 | 13,795,012 | 3,448 | 1,000 | 2,516 | 27,121,412 → 27,120,388 |
| Unique | 87,400 | 62,792 | 63,828 | 177,832 | 43,304 | 150,120 | 13,835,720 → 13,713,720 |

The compact plan is shared across roots. The last column is isolated end-of-window capacity for commands, spans, batches, phases, copies, operations, selections, frozen draws and graph recording. It excludes the separate plan, fixed encoder and upload budgets and 7H's [caller-owned arrays](recording.md#storage). The matrix recorder reserves the 100k budget even for 128 pairs. In the multi-scene plan audit the small frame after 100k reads retained 3,200,012 B of spans and 19,201,320 B of graph storage. Occupied compiler bytes fell from 36,802,520 to 2,888. Peak working bytes, scratch maxima and end capacities have different lifetimes.

## Shared inputs and independent validation

This separate [7H.3 repeat](instance-addressing.md#matched-matrix-workloads) isolates the shared mesh with 10k explicit indexed inputs on the same host, GCC `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread`, Flecs `fa6554710`, one producer. A fixed grid uses the Flecs packer without simulation. Physical matrix order compensates for reading position `7919 * rank % 10000`. Optimized work stays at 800,000 B T1, 208 B T2, one draw, one transfer region and 800,000 B transferred, including a 160,000 B generated table. Reference keeps 10k draws and one region per request.

The four [builds and entry addresses](../data/vrx-813/instances/build.log) use 7H.1 bitmap and matrix indices (`7g`, `781a1ad`), 7H.2 binary search (`matrix`, `561ae26`), checked byte owners and counts alone (`owner`, a disposable experiment at `92c15e2`), and full 7H with exact independent selections (`frozen`, `92c15e2`). The [probes](../../benchmarks/external/instances/stages.py) modify extracted sources only. The weaker check is a cost control. It cannot establish exact selection and remains unsuitable for submission.

[145 four-frame audits and 384 timing processes](../data/vrx-813/instances/reuse.log.gz) · [Window samples](../data/vrx-813/instances/reuse.csv.gz) · [All medians, stage deltas and wins](../data/vrx-813/instances/comparison.csv)

The [runner](../../benchmarks/external/instances.py) checks images on frames 1 and 4, bindings, work, transfers, decoded references and record checksums across builds within each mode. CRC comparisons can collide. Reference audits use entry offset zero. Timed optimized runs move both validators together to 0 and 48 modulo 64, enable and disable draw counting while retaining timestamps and transfer counters, and reverse case and counter order. Each process runs one cold frame, four warm-ups, 101 continuous and 101 individually drained frames. The table uses completed continuous windows, eight samples per cell, SDL / Vulkan. Percentages pair by order, placement, counter and run.

| Arrays and reads | 7H.1 FPS | Binary FPS | Owner FPS | Full 7H FPS | Full vs 7H.1 |
|---|---:|---:|---:|---:|---:|
| 1 ordered | 3,097 / 3,150 | 3,031 / 3,035 | 2,867 / 2,860 | 2,791 / 2,826 | −9.98% / −10.55% |
| 1 permuted | 3,144 / 3,114 | 3,036 / 2,977 | 2,817 / 2,826 | 2,771 / 2,756 | −11.39% / −11.36% |
| 100 ordered | 3,068 / 3,095 | 3,083 / 2,995 | 2,854 / 2,825 | 2,797 / 2,800 | −10.08% / −11.64% |
| 100 permuted | 3,064 / 3,022 | 2,160 / 2,147 | 2,641 / 2,612 | 2,569 / 2,583 | −16.31% / −14.14% |
| 10k ordered | 2,308 / 2,320 | 965 / 958 | 2,055 / 2,064 | 2,041 / 2,041 | −11.90% / −12.40% |
| 10k permuted | 2,256 / 2,194 | 520 / 522 | 1,867 / 1,830 | 1,829 / 1,814 | −18.80% / −17.33% |

### Attribution and limits

Median µs from the continuous windows follow. The packet check and selection walk are inside compile. The submission check reads generated tables before unmap. Process CPU is the window mean per frame, then median across runs.

| Case and build | Packet check | Selection walk | Compile | Submission check | Process CPU | GPU |
|---|---:|---:|---:|---:|---:|---:|
| SDL 1 ordered, 7H.1 | 27.71 | — | 57.70 | 10.23 | 323.25 | 40.58 |
| Binary | 36.67 | — | 66.75 | 8.98 | 330.39 | 40.56 |
| Owner | 37.17 | 10.28 | 78.48 | 15.36 | 349.25 | 40.56 |
| Full | 37.22 | 13.74 | 81.73 | 17.23 | 358.88 | 40.51 |
| Vulkan 10k permuted, 7H.1 | 27.68 | — | 80.53 | 18.85 | 456.29 | 40.74 |
| Binary | 767.48 | — | 821.56 | 733.74 | 1,917.86 | 40.85 |
| Owner | 71.60 | 11.28 | 136.25 | 44.42 | 547.20 | 40.82 |
| Full | 71.50 | 14.20 | 139.52 | 51.12 | 551.96 | 40.82 |

- **Owner locality.** One array reuses the same owner even when permuted. With 100 arrays, ordered traversal changes owner every 100 inputs and permutation changes it on every input. Full SDL packet checks rose from 37.93 to 50.10 µs and submission checks from 17.28 to 27.95 µs. At 10k both orders change owner every input. Permuting them raised those checks from 50.66 to 69.26 and 36.43 to 49.81 µs. This includes address locality and access order. No hardware cache events were measured.
- **Reservation and traversal.** First allocation cost 1.88–2.39 µs for owners and 3.19–3.76 µs for full selections. The warm capacity check measured 0.02 µs including timer overhead. Owner walks took 10.28–11.29 µs and full walks 13.67–14.32 µs. Exact selections added 2.98–3.58 µs paired traversal and 1.69–7.10 µs paired submission validation over owners. The median FPS loss for this step ranged from 0.96% to 2.76%.
- **Loss against 7H.1.** On one ordered SDL array the paired process CPU increase was 36.13 µs. Compile rose 24.28 µs including 9.44 µs in packet validation and the 13.74 µs walk. Submission checks rose 6.89 µs. For Vulkan 10k permuted, process CPU rose 95.17 µs. Compile rose 59.15 µs including 43.65 µs of packet checking, and submission checks rose 32.30 µs. Pack and record changed by +4.25 and −2.95 µs. The GPU medians across the sweep lay between 40.48 and 40.96 µs.
- **Residual uncertainty.** Full lost to 7H.1 in 94 of 96 pairs. Median changes pooled by offset were −12.00% and −12.34%, by draw counter off/on −12.18% and −12.43%, and by forward/reverse order −12.62% and −12.17%. The loss survives those controls. Stage medians, process CPU and elapsed window time have different boundaries. Allocation bookkeeping, code layout, timing overhead, packing and scheduling can still contribute. The binary-to-owner comparison also changes addressing units. The [earlier byte-only control](instance-addressing.md#lookup-choice) separates that change. These measurements do not assign every residual microsecond to validation.

### Large and mixed frames

For 1, 100 and 10k arrays, live owner storage was 16, 1,600 and 160,000 B within the optimized 160,048 B log. Full shared compiler peaks were 2,080,388, 2,083,556 and 2,400,356 B. Owners alone held 80,000 B of selections and full checks held 160,000 B. Selections stay on the host.

A [separate probe](../../benchmarks/vrx/gpu/graph/mixed.c) used one renderer per build, mode and backend for the following sequence. [7H and current agreed](../data/vrx-813/instances/mixed.csv). The reference owner budget was 320,048 B. The mixed frame combines seven indexed inputs, including a five-instance input split at three instances, with 9,994 array inputs. Changing the first record of the second table to another valid address within the same owner failed before unmap. Restoring it allowed submission. All four frames matched the full image.

| Frame | Live owner B | Live selection B | Retained selection B | Tables optimized / reference |
|---|---:|---:|---:|---:|
| 10k independent inputs | 160,000 | 160,000 | 160,000 | 1 / 10,000 |
| 10,001 mixed inputs | 16 | 112 | 160,016 | 4 / 8 |
| One array draw | 0 | 0 | 160,016 | 0 / 0 |
| Refill | 160,000 | 160,000 | 160,016 | 1 / 10,000 |

Capacity follows the largest scheduled packet count on a frame with indexed tables. Live selection bytes follow indexed input count. Split tables and combining inputs preserve the independent sequence.

## Shared checks

The [GPU suite](../data/vrx-813/gpu.log) passed on RTX, including all 18 CPU suites, images, skips, lifetime and recovery. The [sanitizer run](../data/vrx-813/sanitizers.log) covered the CPU suites with address, leak and undefined-behavior checks. All eight placements passed in both modes on [RTX](../data/vrx-813/nvidia.log) and [integrated Radeon](../data/vrx-813/radeon.log). Bake library, recursive and Flecs benchmark rebuilds, 75 Flecs checks and all three examples on both backends passed. Formatting, Doxygen, shell syntax, strict mypy, 17 external sample checks, placement buckets, GCC and Clang 19 warnings as errors, installed header comparisons, SPIR-V validation, dependency and public include checks passed.

The [standard harness](../benchmarks.md#sources-and-measurement-boundaries) preserved work, T1, T2, peak and upload counts on all 32 cases against [8.1.2](../data/vrx-812/repeat.csv). Median elapsed ratios compare both final runs with the [pre-change control](../data/vrx-813/before.csv), 8.1.2 and 22 common [M1](../data/vrx-baseline.csv) cases. M1 differs in setup and upload accounting and lacks graph workloads.

| Run | Before | 8.1.2 | M1 | GPU median | Paced CPU median |
|---|---:|---:|---:|---:|---:|
| [Before demo](../data/vrx-813/before.log) | 1.000 | 0.967 | 0.762 | 9.168 µs | 16.22 ms |
| [After](../data/vrx-813/after.csv) · [demo](../data/vrx-813/after.log) | 1.002 | 0.975 | 0.771 | 9.056 µs | 13.11 ms |
| [Repeat](../data/vrx-813/repeat.csv) · [demo](../data/vrx-813/repeat.log) | 0.997 | 0.986 | 0.765 | 8.912 µs | 16.43 ms |

The 12-frame demos matched all 480,000 pixels and transferred 148 B in three regions. CPU includes presentation waits. Prior GPU medians were [8.720 µs](dynamic-lists.md#standard-controls) and [10.048 µs at M1](early.md#1-establish-correctness-and-performance-baselines). On repeat, optimized 100k unique draws on one worker took 15.40 ns to record and 29.04 ns to compile per input. Each used 80 B T1 and 68.00124 B T2. All 8 MB were useful and 100,001 requests became one copy. Four workers sped up identical-input recording 3.05×. The remaining regressions concern [reuse](../../TODO.md#follow-up-from-813) and [shared inputs](../../TODO.md#shared-inputs-after-813). No production optimization was selected.

## Reproduction

Run sequentially from the repository root with Git history, the [graph prerequisites](../../benchmarks/vrx/gpu/graph/README.md), installed Bake Flecs and `../flecs/distr` or `FLECS_DIR`. Use a fresh directory for each run. Run the pre-change standard control from `3d1ddb0` and the [shared checks](../../TODO.md#implementation-and-verification-checklist) in the working tree.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
graph=benchmarks/vrx/gpu/graph
bash "$graph/current.sh" "$out/graph"
bash "$graph/paired.sh" "$out/paired" reuse
bash "$graph/mixed.sh" "$out/paired"
mkdir "$out/compact"
cp "$out"/paired/{asteroids-*,timing.so,vrx_timing.json} "$out/compact/"
for set in paired compact; do
    flags=(--reuse)
    if [[ $set == compact ]]; then flags+=(--compact-repeat); fi
    dir="$out/$set"
    python3 -B "$graph/paired.py" "$dir" "${flags[@]}" --memory
    python3 -B "$graph/paired.py" "$dir" "${flags[@]}" --run > "$dir/summary.csv"
    python3 -B "$graph/recovery.py" "$dir" < "$dir/summary.csv" > "$dir/recovery.csv"
done
bash benchmarks/external/validation.sh "$out/build" reuse
python3 -B benchmarks/external/instances.py reuse "$out/instances" "$out/build"
python3 -B benchmarks/external/instances/report.py "$out/instances" --reuse > "$out/instances/comparison.csv"
```

Recheck the retained evidence without a GPU. The runners verify each compressed CSV against the original bytes. Warm-up rows remain available in the raw files.

```sh
set -eo pipefail
graph=benchmarks/vrx/gpu/graph
data=docs/data/vrx-813
python3 -B "$graph/test_check.py"
python3 -B "$graph/check.py" docs/data/vrx-7f2/frames | cmp - docs/data/vrx-7f2/frames/summary.csv
for set in paired compact; do
    flags=(--reuse)
    if [[ $set == compact ]]; then flags+=(--compact-repeat); fi
    dir="$data/$set"
    python3 -B "$graph/paired.py" "$dir" "${flags[@]}" | cmp - "$dir/summary.csv"
    python3 -B "$graph/recovery.py" "$dir" < "$dir/summary.csv" | cmp - "$dir/recovery.csv"
done
python3 -B benchmarks/external/instances.py reuse "$data/instances" | cmp - <(gzip -dc "$data/instances/reuse.csv.gz")
python3 -B benchmarks/external/instances/report.py "$data/instances" --reuse | cmp - "$data/instances/comparison.csv"
```
