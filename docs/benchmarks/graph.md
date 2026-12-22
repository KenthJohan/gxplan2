# VRX graph analysis

[7B checks](#graph-checks) · [7F.1 graph construction and storage](#graph-construction-and-storage) · [7F.2 integrated execution](execution.md)

## 7B. Dependencies and liveness

Verified 2026-12-19 on `adb70f8` plus the 7B changes. [Benchmark index](../benchmarks.md) · [Graph contract](../../vendor/vrx/README.md#dependencies-and-liveness) · [Architecture](../architecture.md#current-logical-declarations)

## Graph checks

The [portable graph suite](../../vendor/vrx/tests/graph.c) checks exact work IDs and dependency reasons. In 128 seeded permutations of work, passes, versions, access lists, roots and edges, seven of ten groups remained live. The two views both needed bytes in [16,32). Replacing those bytes had to wait for both views. The reader of [0,12) could run afterwards. The write of [48,64), its only reader and a separate unused writer to the same buffer were culled. The schedule was always `10, 60, 80, 20, 40, 2, 90`.

The [visibility fixture](../../vendor/vrx/tests/support/variable_work.h) scheduled camera upload, culling and draw in that order from reversed declarations. Removing the draw's observable effect retained culling for the overflow readback. A full export of the guarded capacity failed. Other cases included holes and overlaps across mip, layer and aspect ranges, two allocations with identical coordinates, a reused initialized input, one reuse ordering another, a discarded attachment, cycles through data, explicit order or reuse, and two surviving effects in an 8,192-operation chain.

The [two-view test](../../vendor/vrx/tests/logical.c) verified that an attachment load follows its clear even when the pass and work arrays are reversed. The [placement fixture](../../vendor/vrx/tests/support/placement.h) verified shared matrix and generated record reads in both modes across all eight Vulkan placements on RTX 5080 and integrated Radeon. Only the declared group order constrained these two readers.

These are CPU schedule checks. Current submissions still use explicit ordering. The graph retains name indices, uses scratch for accesses and edges and compares overlapping writers. Dense sharing may require many pair comparisons. Scheduling cost, memory and integrated graph execution remain [7F measurements](../../TODO-DONE.md#7f-integrated-verification).

## Explicit frame controls

[Fresh control](../data/vrx-7b/before.csv) · [First run](../data/vrx-7b/after.csv) · [Repeat](../data/vrx-7b/repeat.csv) · [7A](../data/vrx-7a/repeat.csv) · [Milestone 1](../data/vrx-baseline.csv)

Linux x86-64, Ryzen 7 7800X3D, GCC 15.3.0 with `-O2`, SDL 3.5.0 doubles. The [standard runner](../../benchmarks/README.md#cpu-baseline) reports the median trial of five after one warm-up, 101 trials for two-draw cases. Times include begin through compilation and any thread creation and join. Replay verification and cancellation follow the timer. The explicit frame benchmark never calls the graph.

| Optimized CPU time in µs | M1 | 7A | Fresh control | 7B | Repeat |
|---|---:|---:|---:|---:|---:|
| Identical 100k, one worker | 3243 | 2089 | 2198 | 2077 | 2086 |
| Identical 100k, four workers | 3833 | 1294 | 1279 | 1330 | 1267 |
| Unique 100k | 7354 | 4084 | 4094 | 4094 | 4045 |
| 256 materials, 100k | 3996 | 2262 | 2337 | 2275 | 2264 |
| Transparent 64, four workers | 54.1 | 63.9 | 57.4 | 49.8 | 51.3 |
| 8192 five-byte uploads | 27.7 | 51.8 | 63.9 | 51.0 | 52.1 |

Across the 32 cases the median CPU ratio was 0.976 and 0.984 against the fresh control, 1.001 and 0.998 against 7A. Both runs gave 0.632 over the 22 shared M1 cases. M1 excluded backend and stream begin and replicated uploads. See [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries). The four-worker identical comparison reversed on repeat. Both small-upload times were close to 7A despite a slower fresh control. Keep the [existing follow-up](../../TODO.md#84-upload-placement-and-staging-budgets). These short runs establish no speedup or tail ranking.

Both runs matched 7A and the fresh control for all work counts, T1, T2, transfer and measured peak bytes. For example, 100k optimized unique draws retained 80 B of T1 per input and about 68 B of T2 per emitted draw. The repeat spent 1.32 ms recording and 2.72 ms compiling including 0.66 ms validating. One 8 MB copy covered 100,001 requests at 29,725,252 B of peak working storage.

[First demo](../data/vrx-7b/demo.log) · [Repeat](../data/vrx-7b/repeat.log) · [7A demo](../data/vrx-7a/repeat.log) · [M1 demo](early.md#1-establish-correctness-and-performance-baselines)

Both image comparisons matched all 480,000 pixels. In the 12 subsequent presentation frames per run the SDL Vulkan demo on RTX 5080, driver 620.73.04, transferred 148 B in three regions. Median GPU command-buffer times were 9.072 and 9.120 µs against 9.184 µs at 7A and 10.048 µs at M1. CPU frame medians including waits were 15.01 and 14.63 ms. These are smoke measurements with a Bake debug build.

## Reproduction

Run the [shared checks](../../TODO.md#implementation-and-verification-checklist) from the root. Capture the unchanged CPU control with `bash benchmarks/run.sh` before editing. Use a fresh directory for each subsequent run.

```sh
out=$(mktemp -d)
bash benchmarks/run.sh --gpu > "$out/run.log"
head -33 "$out/run.log" > "$out/standard.csv"
grep -E '^(frame=|gpu_frame=|images=)' "$out/run.log" > "$out/demo.log"
bash vendor/vrx/tests/run.sh --gpu
for driver in nvidia radeon; do
    VK_DRIVER_FILES="/usr/share/vulkan/icd.d/${driver}_icd.json" bash vendor/vrx/tests/run.sh --placement
done
```

Portable, logical, graph, SDL, shader ID, full-image and Vulkan lifetime suites passed. Address, undefined behavior and leak sanitizers passed for graph, logical, portable, renderer and upload tests. Library, recursive, example and Flecs benchmark rebuilds passed. Both examples ran for 12 frames on each backend. Installed-library consumers, module and example checks with Clang 19, benchmark caller syntax, formatting, shell syntax, strict mypy 2.5.0, 14 comparison tests, placement bucket test, SPIR-V validation, Doxygen and all 11 Mermaid renders passed.

## Graph construction and storage

7F.1, 2026-12-20 on `f627b52`. The library sources match 7E. **Combining edges during construction roughly halved build time for 100k reads of one range.** The same lookup made 16,384 distinct dependencies more expensive. Keep the existing library path as the [integrated control](../../TODO-DONE.md#7f2-integrated-execution). All candidates are [benchmark builds](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/run.sh).

| Run | Total wall | Stage clocks | Allocation audit | Default / fixed heap thresholds | All P50, P95 and P99 |
|---|---|---|---|---|---|
| Initial | [Samples](../data/vrx-7f1/initial/wall.csv.gz) | [Samples](../data/vrx-7f1/initial/stages.csv.gz) | [Traces](../data/vrx-7f1/initial/audit.csv) | [Default](../data/vrx-7f1/initial/faults.csv.gz) · [Fixed](../data/vrx-7f1/initial/fixed.csv.gz) | [Summary](../data/vrx-7f1/initial/percentiles.csv) |
| Repeat | [Samples](../data/vrx-7f1/recheck/wall.csv.gz) | [Samples](../data/vrx-7f1/recheck/stages.csv.gz) | [Traces](../data/vrx-7f1/recheck/audit.csv) | [Default](../data/vrx-7f1/recheck/faults.csv.gz) · [Fixed](../data/vrx-7f1/recheck/fixed.csv.gz) | [Summary](../data/vrx-7f1/recheck/percentiles.csv) |

### Measurement boundary

Linux x86-64, Ryzen 7 7800X3D, performance governor, GCC 15.3.0, GNU C11, `-O2 -Wall -Wextra -Werror -pthread`, glibc 2.44. The [runner](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/run.c) builds each revision with its own headers. It uses one persistent inline caller in a fresh process per build and measurement mode. No affinity pinning. For each of 20 cases, discard one warm-up and keep 101 calls. Replay the same seeded permutations of work, version, pass and explicit edge arrays in forward and reverse program order. Phase membership and per-group draw order stay fixed.

Time from entry to logical construction through return from graph construction on one monotonic clock. Exclude fixture generation, shuffle, checks, result destruction, recording, lowering and GPU work. The wall runs use unmodified archives for 7B (`d80e692`) and 7E (`3f5605b`). [Stage probes](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/probes.patch) run separately. Expansion includes declaration validation. Dependencies include initial allocations, sequencing, coverage, reuse analysis and index release. Culling includes the full cycle check, reverse liveness and bridging. Scheduling is the final live traversal. Publication includes sorting and any folding. Cleanup releases the remaining builder scratch. The [checker](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/check.py) requires each profile's stages to sum to its own wall interval. Independent nearest-rank percentiles need not add. P99 is the second slowest observation and sub-microsecond stages include appreciable timer cost.

The [allocation audit](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/workspace.c) replays trial zero after its warm-up, once per order. It tracks VRX requests at the allocation sites, counts non-null releases during construction and sorts a separate copy of the internal pairs before publication. It samples concurrent lifetimes on growth, occupancy updates and release. Used bytes count populated entries, the queue high water and allocated fixed-size work arrays. Published use peaks **before** folding. `result_B` counts only the returned dependency payload. Reserved bytes count requested capacity, including retained arrays, arena pages, padding and abandoned growth slices. Active arena slices go to their owners and remaining page capacity goes to other scratch. A successful libc realloc replaces its old reservation. These counts exclude caller inputs, probe storage, allocator internals, libc sort scratch, stack and driver memory. They measure a different interval from [compiler peak bytes](../../vendor/vrx/README.md#measurements).

### Repeated vertex reads

One abstract compute group writes 60 bytes. Each array draw in one observable group reads those same three 20-byte vertices. There are no other accesses. The producer has the larger work ID. All builds scheduled it first, retained exactly two groups and published one RAW pair. The two archived revisions produced identical counts. Times are initial forward / reverse wall medians in µs.

| Draws | Expanded accesses | Archived arcs | Unique pairs | 7B | 7E | Combine at insertion |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 2 | 1 | 1 | 0.220 / 0.251 | 0.280 / 0.280 | 0.291 / 0.290 |
| 1k | 1,001 | 1,000 | 1 | 72.5 / 71.4 | 71.9 / 73.1 | 41.4 / 41.3 |
| 10k | 10,001 | 10,000 | 1 | 762 / 755 | 760 / 773 | 411 / 410 |
| 100k | 100,001 | 100,000 | 1 | 8,396 / 8,270 | 8,306 / 8,378 | 4,182 / 4,199 |

At 100k the [pair table](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/pair.patch) made 100,000 probes. It maps dense ordered group indices to one-based arc indices with linear probing and at most half occupancy. Every hit accumulates reason bits. The candidate retains all expanded accesses, indexed adjacency and heap allocation. It removes the final duplicate scan while retaining the public pair sort.

| 100k reads, initial forward | Expand µs | Dependencies µs | Cull µs | Schedule µs | Publish µs | Wall P50 / P95 / P99 µs | Allocations / frees |
|---|---:|---:|---:|---:|---:|---:|---:|
| 7B | 1,907 | 2,027 | 522 | 229 | 3,677 | 8,396 / 8,639 / 8,763 | 31 / 9 |
| 7E | 2,115 | 1,997 | 519 | 226 | 3,534 | 8,306 / 8,616 / 8,897 | 31 / 9 |
| Pair | 2,107 | 2,109 | 0.17 | 0.05 | 0.07 | 4,182 / 4,358 / 4,885 | 19 / 10 |

The 7E trace confirms 300,000 × 72 B for render accesses plus one 72 B write, 131,072 × 32 B for arcs and 100,000 × 12 B for dependencies. The last array returned one 12 B result. The access index was already gone at publication. The concurrent peak occurred with that index and the edges alive together.

| Peak used / reserved bytes at 100k | 7E | Pair |
|---|---:|---:|
| Declarations including name indices | 7,200,248 / 21,600,248 | 7,200,248 / 21,600,248 |
| Access and version indices | 2,400,064 / 2,400,064 | 2,400,064 / 2,400,064 |
| Edges including lookup | 3,200,000 / 4,194,304 | 40 / 768 |
| Other scratch | 76 / 80 | 76 / 80 |
| Publication including schedule | 1,200,048 / 1,200,048 | 60 / 60 |
| **Concurrent total** | **12,800,388 / 28,194,696** | **9,600,428 / 24,001,160** |

### Graph shape and lookup cost

Except for the dense grid, these cases keep 256 array draws. Each render group has its own pass. The first three distribute one writer's reads over more groups. The next three keep 256 observable writers and 256 observable render groups, changing which draws read each version. Fan-in puts every draw in one group, so 255 empty groups also avoid an access allocation. Fan-out selects one writer in every group. The reuse cases keep the same explicit writer chain and the final reader, varying only the number of versions backed by one range. The last grid has 128 writers and 128 readers with one draw per pair.

| Case | 7E arcs / unique / published | Pair probes including rehash | 7E µs | Pair µs |
|---|---:|---:|---:|---:|
| 1 group | 256 / 1 / 1 | 256 | 17.0 / 17.3 | 10.5 / 10.4 |
| 16 groups | 256 / 16 / 16 | 304 | 20.7 / 20.9 | 13.3 / 13.5 |
| 256 groups | 256 / 256 / 256 | 719 | 87.9 / 88.5 | 89.7 / 90.9 |
| One to one | 256 / 256 / 256 | 725 | 196 / 197 | 198 / 199 |
| Fan-in | 256 / 256 / 256 | 707 | 188 / 189 | 188 / 189 |
| Fan-out | 256 / 256 / 256 | 646 | 180 / 180 | 180 / 181 |
| 64 separate writers | 319 / 64 / 64 | 681 | 36.6 / 37.8 | 30.4 / 30.5 |
| Eight per range | 543 / 232 / 232 | 1,289 | 84.8 / 84.9 | 71.8 / 72.1 |
| All 64 sharing | 2,335 / 2,017 / 2,017 | 6,582 | 1,020 / 1,000 | 999 / 993 |
| 8,192 live writers | 8,447 / 8,192 / 8,192 | 24,788 | 5,812 / 5,720 | 5,779 / 5,907 |
| Only chain endpoints and draw live | 8,448 / 8,193 / 2 | 34,285 | 5,167 / 5,070 | 5,156 / 5,195 |
| Dense grid | 16,384 / 16,384 / 16,384 | 49,217 | 1,835 / 1,852 | 1,983 / 1,993 |

Dense lookup consumed 262,144 extra bytes. Forward dependency time rose from 407 to 583 µs. A single bridge past 8,190 dead writers also moved the pair table and arc array past a growth boundary. Peak reserved bytes rose from 2,683,016 to 2,945,160 in that case. Duplicate frequency and the number of distinct pairs matter independently.

### Scratch ownership

Hold the pair table and adjacency fixed. Compare ordinary heap requests with [one reusable array per role and a paged linear arena](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/workspace.c). Arrays retain the largest request and clear the active prefix for zeroed requests. The arena uses aligned slices from pages of at least 4 KiB. Growing a vector copies the old slice. The cursor resets on the last temporary release. Both are private to the persistent caller. All declarations that survive expansion and all published results still use ordinary ownership. These workloads use whole versions and no terminal roots, so they exercise no individually allocated inherited fragments.

Reset capacity before every cold call outside the timer. Cold measures growth with an empty workspace under an already running process. Warm retains capacity after one call. Follow each cold series with one-draw calls in the last workspace. Values below are initial forward / reverse wall medians in µs. Counts are allocation calls during construction, followed by scratch capacity retained after dropping the large results.

| Policy | 100k cold | 100k warm | Cold / warm calls | Retained B | Dense cold | Dense warm | Cold / warm calls | Retained B |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Pair heap | 4,136 / 4,101 | 4,182 / 4,199 | 19 / 19 | 0 | 1,984 / 1,988 | 1,983 / 1,993 | 293 / 293 | 0 |
| Arrays | 4,263 / 4,697 | 4,207 / 4,692 | 19 / 9 | 2,400,968 | 2,006 / 2,084 | 1,990 / 2,065 | 293 / 263 | 1,205,248 |
| Arena | 4,113 / 4,101 | 4,110 / 4,085 | 12 / 9 | 2,408,320 | 1,993 / 1,994 | 1,991 / 2,006 | 287 / 263 | 1,999,616 |

After 100k a one-draw graph used 524 B. Peak reserved bytes were 1,400 on the heap, 2,401,492 with arrays and 2,408,844 with the arena. After the dense grid they were 1,400, 1,205,772 and 2,000,140. Both policies reduced heap traffic. The arena's small initial warm 100k lead reversed in the repeat's reverse order. Arrays reached 4,200 / 4,194 µs in the repeat against 4,170 / 4,091 on the heap. Keep heap allocation for now. Reconsider reuse if allocation contention matters at frame scale.

### Adjacency and field layout

Keep the same combined pairs and heap policy. [Compressed sparse rows](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/rows.patch) replace outgoing links with a count, prefix sum and scatter on **both** topological traversals. Rebuilding includes new bridges and reuse edges. Incoming links remain mutable for reachability and culling. The selective variant packs a row into 32-bit words if its degree is at least 16 and at least twice the words required for all nodes. The [separate field experiment](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/split.patch) starts again from indexed lists. It splits the two endpoints, reason mask and two links into columns in a single growing allocation. Moving the columns on growth is timed.

| Layout | Dense grid µs | Dense peak used / reserved B | 64 sharing µs | 64 sharing peak used / reserved B | Chain µs |
|---|---:|---:|---:|---:|---:|
| Indexed lists | 1,983 / 1,993 | 2,273,824 / 4,764,704 | 999 / 993 | 266,924 / 323,720 | 5,779 / 5,907 |
| CSR | 1,933 / 1,936 | 2,208,288 / 4,699,168 | 972 / 971 | 250,788 / 307,336 | 5,806 / 5,707 |
| CSR with bitsets | 1,971 / 1,971 | 2,146,848 / 4,637,728 | 972 / 967 | 250,788 / 307,336 | 5,689 / 5,693 |
| Split fields | 1,951 / 1,993 | 2,208,288 / 4,699,168 | 866 / 869 | 258,856 / 315,528 | 5,827 / 5,816 |

CSR reduced forward dense culling from 163 to 114 µs including construction. Rebuilding for the final three-group schedule in the bridge case increased that stage from 9 to 20 µs. Bitsets saved a further 61,440 B on the grid but made the grid slower than plain CSR in all four comparisons. Dense graphs still cost more than unchanged 7E. Splitting fields cut forward dependency time with 64 overlapping writers from 835 to 731 µs. The same layout increased the repeat's long-chain medians from 5,798 / 5,791 to 5,929 / 5,939 µs.

### Exact access reservation

The [independent sizing experiment](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/exact.patch) changes only the 7E capacity pass. Count actual index, transform and attachment input slots. At 100k, reserved bytes fell from 28,194,696 to 13,794,696 at the same 12,800,388 used. Initial wall medians rose to 11.93 / 12.30 ms, yet later calls with the same inputs took 8.34 / 9.00 ms. Neither build caches graph scratch.

In separate processes, bracket the wall clock with `getrusage` and replay the entire workload order. In the [default run](../data/vrx-7f1/initial/faults.csv.gz) exact sizing incurred a median 3,095 minor faults per 100k call in both orders, against zero on 7E. The later 100k block had zero median faults in both builds. With [fixed glibc thresholds](../data/vrx-7f1/initial/fixed.csv.gz) for mmap (32 MiB) and trimming (64 MiB), all four initial 100k medians had zero faults. Exact sizing took 8.52 / 8.44 ms against 9.08 / 8.53 ms. The repeat reproduced the 3,095-to-zero change in both orders. This isolates sensitivity to heap history. The two thresholds changed together and reservation savings imply no specific RSS saving. Leave the process allocator settings alone.

### Verification and handoff

The [portable tests](../../vendor/vrx/tests/graph.c) and [candidate runs](../data/vrx-7f1/runner.log) exercise A → B with explicit order and RAW. A live B retains A. When only A and C are observable and B → C is order-only, B disappears and A → C survives. A second pair accumulates all four reasons. Moving each overlap to an adjacent range removes just its hazard. Shuffled schedules, missing producers, cycles, partial coverage and reuse diagnostics passed. Benchmark checks compare expanded reads, work order, every sorted pair and reason against expectations from the fixture outside timing. Injection failed successive temporary requests in a 32-writer shared graph and retried in the same workspace while keeping an older schedule readable. This covered 22 requests on 7E, 27 with the pair table and 29 with row construction.

In the repeat the 100k comparison was 8.54 / 8.32 ms for 7E and 4.17 / 4.09 ms for pair. With 16,384 unique pairs it was 1.84 / 1.84 ms and 2.02 / 1.99 ms. With 64 writers sharing storage the split fields took 871 / 869 µs against 978 / 979 µs for pair. **Carry pair versus 7E, split fields versus pair, and exact sizing versus 7E into [7F.2](../../TODO-DONE.md#7f2-integrated-execution).** Keep the unique grid, long chain, repeated peak and small graph as regression controls. Retain the CSR measurements for high fan-in. Its extra passes and two heap calls did not recover the dense lookup penalty. The CPU results give no frame-time, synchronization or device-memory ranking.

[Before](../data/vrx-7f1/before.csv) · [After](../data/vrx-7f1/after.csv) · [Repeat](../data/vrx-7f1/repeat.csv) · [7E](../data/vrx-7e/repeat.csv) · [M1](../data/vrx-baseline.csv)

The [explicit CPU baseline](../../benchmarks/README.md#cpu-baseline) bypasses graph construction. Both runs matched the 32 fresh and 7E work and storage rows. Median time ratios were 0.982 / 0.995 against the fresh control, 0.989 / 0.996 against 7E and 0.660 / 0.641 over the 22 shared M1 rows. M1 excluded begin and replicated uploads. The repeat's 100k unique draws used 80 B T1/input and 68 B T2/emitted draw, one 8 MB transfer and 29,725,252 B peak. Recording took 1.314 ms and compilation 2.794 ms. The 8,192 small writes took 52 / 56 µs. Keep the [existing follow-up](../../TODO.md#84-upload-placement-and-staging-budgets).

Both [demo runs](../data/vrx-7f1/after.log) matched [480,000 pixels](../data/vrx-7f1/repeat.log). The twelve presentation command buffers per run had GPU medians of 8.928 / 8.816 µs against 8.800 at 7E and 10.048 at M1. CPU frame medians including waits were 9.31 / 14.97 ms. These are Bake debug smoke checks on RTX 5080, driver 620.73.04, SDL 3.5.0. [Full suites](../data/vrx-7f1/gpu.log) passed including image comparison, pin retirement and Vulkan recovery. [RTX](../data/vrx-7f1/nvidia.log) and [Radeon](../data/vrx-7f1/radeon.log) passed all eight placements. The backends ran the unchanged library. [Sanitizers](../data/vrx-7f1/sanitizers.log) covered the 15 CPU suites and the allocation audits. The recursive projects, both examples and Flecs benchmark rebuilt. Both examples passed 12-frame runs on both backends. Installed-header consumers, Clang 19 checks, formatting, shell syntax, strict mypy, comparison tests, placement bucket checks and Doxygen passed. The six test shaders passed SPIR-V validation and matched [7E digests](../data/vrx-7e/shaders.sha256). The checker rejected missing and duplicate trials and altered seeds, used bytes, result sizes, arc counts and lookup capacity.

### Reproducing 7F.1

Use the [historical runner](../../benchmarks/README.md#historical-experiments) at `74f110c` for these commands.

Run from the root with both [archived revisions](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/run.sh) available, GNU patch, Git, tar, gzip, GCC and Python 3.10 or later. Leave allocator tunables unset. The runner changes thresholds only in its diagnostic subprocesses. The first run added the fault probes separately after observing the sizing regression. The repeat ran the complete command below.

```bash
out=$(mktemp -d)
for run in initial recheck; do
    bash benchmarks/run.sh --graph "$out/$run"
    python3 -B benchmarks/vrx/cpu/graph/check.py "$out/$run" > "$out/$run-checked.csv"
    cmp "$out/$run/percentiles.csv" "$out/$run-checked.csv"
done
cmp "$out/initial/audit.csv" "$out/recheck/audit.csv"
```

For the explicit controls, capture `bash benchmarks/run.sh` before editing, then follow the [7B commands](#reproduction) twice for the CPU and demo rows. Follow the [shared checks](../../TODO.md#implementation-and-verification-checklist) and [example commands](compute.md#reproduction). For sanitizer checks use `-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer` in place of `-O2` with leak detection enabled. Run the CPU suites and the graph runner's graph tests and audit binaries separately from timing.
