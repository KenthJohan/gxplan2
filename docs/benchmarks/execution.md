# Integrated graph execution

Milestone 7F.2 on `973d5b4` plus this change, 2026-12-20.
[Benchmark index](../benchmarks.md) · [Graph construction](graph.md#graph-construction-and-storage) · [Execution contract](../../vendor/vrx/README.md#graph-compilation)

## Experiment design

Compare each change with its own control. The [build script](../../benchmarks/vrx/gpu/graph/build.sh)
uses the 7E archive (`3f5605b`) with identical stage probes and the same
compiler settings in every arm. The [publication candidate](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/gpu/graph/live.patch)
keeps the existing graph algorithm through the last topological traversal.
Only the public API needs sorted, folded pairs and their reason bits.
Compilation needs live declaration indices and a boundary at each copy
with an outgoing order edge to live work. Measure that change with and
without [combining edges](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/pair.patch).
Measure [split fields](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/split.patch) against
combined edges and [exact access capacity](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/exact.patch)
against 7E.

The [ordering candidate](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/gpu/graph/reuse.patch)
changes only the compiler. Declaration matching still places dense keys
or radix sorts sparse keys before culling. It saves the varying state
bits in a 32-bit word per input group, indexed by the packet's original
group even after physical reordering. The depth path still computes its
own digits. Explicit frames retain the sequence scan.

### Boundaries

Linux x86-64, Ryzen 7 7800X3D, RTX 5080, NVIDIA 620.73.04, SDL 3.5.0,
GCC 15.3.0, GNU C11, `-O2 -Wall -Wextra -Werror -pthread`. One producer
and inline compilation on one queue. The [workload](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/gpu/graph/run.c)
uses an offscreen 64 × 64 RGBA8 target, one renderer per process and
the default three slots. Each scene warms up five times and drains.
For the next 101 frames, frame time spans begin through submit including
slot waits, declaration completion, allocation, filling and recording.
The work table IDs and kinds are set just before begin.
The enclosing wall and process CPU windows include the final device
drain. No setup, readback or printing is inside them. Enter the same
scenes in each process. Reverse binary and backend order on rounds 2
and 4. Each round uses fresh processes. No clock or affinity lock.
P99 is the second slowest sample. Differences on the scale of clock
overhead or between-run variation cannot rank implementations.

The compiler's `partition_ns` includes grouping, matching, logical
expansion, analysis, publication, lowering and phase preparation.
`publish_ns` is nested inside this interval, from the end of the live
traversal to scratch cleanup, including allocation and any sort.
`order_ns` is the subsequent phase-ordering stage, including interval
proofs. All three use SDL's monotonic clock. CPU controls use the
[7F.1 boundary](graph.md#measurement-boundary). Results after the peak
use the same caller and allocator. The graph workload has no per-command
GPU timestamps. The separate permanent suite measures device intervals.

In untimed runs, check synchronization, every image byte, generated
vertices, native transfer counts and bytes, T2 and generated tables.
Compare the public order to the compiler's frozen operations. Compare
the entire public schedule, sorted reasons, T2 and table bytes across
builds and backends within each mode. Both modes also match the same
images. The [probe](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/gpu/graph/audit.h) observes SDL
upload calls and Vulkan copy regions. Releasing registrations and
rotating three slots checks fence retirement. The [allocation audit](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/workspace.c)
reports concurrent logical and graph storage, including scratch and
published results. This peak cannot be added to the independent
[compiler count](../../vendor/vrx/README.md#measurements) as if they were
simultaneous. Report surviving compiler capacities separately. Neither
measurement includes caller declarations, allocator internals, driver
memory or probe storage.

## Work and storage

[Audit](../data/vrx-7f2/frames/audit.csv) · [Output hashes](../data/vrx-7f2/frames/outputs.sha256) · [Candidate tests](../data/vrx-7f2/arms.log)

A consumer records before the producer dispatch and its camera upload.
The [shader](../../benchmarks/vrx/gpu/graph/cull.comp) writes a translated
triangle or six zero words for a culled triangle. The visible case colors
32 pixels and the hidden case zero. Both still execute the draw. This
exercises compute-to-vertex synchronization and removes no draw on the
GPU. Graph liveness removes whole operations in the separate views test.
A first audit compared different camera positions in the shared and
independent cases. Resetting the alternating camera per scene made those
images comparable. Only the corrected runs are included.

| Optimized scene | Accesses | 7E arcs | Combined arcs | Live pairs | Draws | Dispatches | Transfer B |
|---|---:|---:|---:|---:|---:|---:|---:|
| Repeated vertex reads | 100,003 | 100,000 | 1 | 1 | 100,000 | 1 | 32 |
| Small after peak, visible or hidden | 4 | 1 | 1 | 1 | 1 | 1 | 32 |
| Unique dispatch ranges | 385 | 128 | 128 | 128 | 128 | 128 | 4,096 |
| Resident indexed | 30,001 | 0 | 0 | 0 | 1 | 0 | 800,000 |
| Explicit indexed | 0 | 0 | 0 | 0 | 1 | 0 | 800,000 |
| Dense / sparse sequence | 30,001 | 0 | 0 | 0 | 2 / 9,975 | 0 | 800,000 |
| Cuts and effect | 16 | 9 | 6 | 6 | 4 | 0 | 320 |
| Four live views | 3,084 | 1,033 | 10 | 10 | 4 | 4 | 82,048 |
| Two live views | 3,084 | 1,028 | 7 | 3 | 2 | 2 | 73,856 |
| One live view | 3,084 | 1,027 | 7 | 1 | 1 | 1 | 69,760 |
| Four views, shared producer | 3,078 | 1,033 | 10 | 10 | 4 | 1 | 81,952 |

Combined arcs count distinct pairs including dead work. All seven builds,
both backends and both modes passed 364 scene audits. Optimized transfers
used one region per row. Reference kept separate requests, including
10,001 regions for the indexed scene. Every audit checked the public
result, physical operations, image and generated buffer contents. The
[portable comparison](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/gpu/graph/equivalence.c) checks
both projections on the graph suite, including combined reasons and
rejected cycles. The [copy tests](../../vendor/vrx/tests/copies.c)
distinguish an ordering path across a dead group from a path ending
there. Only the former blocks a merge. [Duplicate sequences](../../vendor/vrx/tests/integration.c)
in dead work failed in both modes.

### Allocation peaks

Concurrent graph peak used / reserved in bytes, excluding the independent
compiler count. 7E, compact publication and ordering reuse had the same
builder peaks. Combining reasons also had the same peaks with either
publication policy. Earlier scratch dominates these peaks.

| Graph | 7E | Combined | Split | Exact |
|---|---:|---:|---:|---:|
| 100k reads | 12,800,692 / 28,195,072 | 9,600,732 / 24,001,536 | 9,600,728 / 24,001,472 | 12,800,692 / 13,795,000 |
| 128 unique | 68,892 / 87,400 | 69,916 / 89,448 | 69,404 / 88,936 | 68,892 / 68,896 |
| Resident | 2,880,456 / 2,880,528 | same | same | 2,880,456 / 2,880,456 |
| Small after peak | 820 / 1,520 | 828 / 1,776 | 824 / 1,712 | 820 / 1,304 |

Graph scratch retained zero bytes across calls. After 100k, the next
one-draw compile reported 66,440 occupied bytes against 20,066,240 on
the peak frame. The two reusable spans and offsets still held 3,200,012 B
and graph-specific arrays 264 B. The 129-operation scene raised these
capacities to 3,200,520 and 14,488 B. Reusing the sequence proof added
8 B at the first peak and 516 B at the second, four per declared group.
Exact sizing saved 14,400,072 B of reservations on repeated reads and
only 72 B on the resident scene. Reservation savings do not predict RSS.

## Publication and frame cost

[Frame samples](../data/vrx-7f2/frames/frames.csv.gz) · [Per-run percentiles and windows](../data/vrx-7f2/frames/summary.csv) · [CPU samples](../data/vrx-7f2/frames/cpu.csv.gz)

**Keep compact publication for the compiler.** Leave the public result,
edge representation, allocation policy and phase ordering unchanged.
Across all four rounds on both backends the compact path reduced both
elapsed and aggregate CPU time on repeated reads and four live views.
That improvement required no extra retained storage or lookup table.

Each pair below is SDL GPU / Vulkan. Take the median of four per-process
medians for stages and frames. For completed time and CPU take the median
of the four window totals divided by 101. Measurements use the optimized
compiler. The first table covers 100k reads of one dispatch output.

| Build | Publication µs | Publication B | Partition ms | Frame P50 ms | Completed ms | Process CPU ms |
|---|---:|---:|---:|---:|---:|---:|
| 7E | 3,593 / 3,674 | 1,200,048 | 9.55 / 9.66 | 18.16 / 17.76 | 18.19 / 17.76 | 18.21 / 17.79 |
| Compact | 0.10 / 0.13 | 20 | 5.91 / 6.06 | 14.44 / 14.39 | 14.47 / 14.43 | 14.49 / 14.44 |
| Pair | 0.08 / 0.08 | 60 | 5.31 / 5.38 | 13.90 / 13.48 | 13.95 / 13.52 | 13.96 / 13.54 |
| Pair + compact | 0.07 / 0.07 | 20 | 5.34 / 5.39 | 13.87 / 13.53 | 13.89 / 13.56 | 13.91 / 13.57 |
| Split | 0.08 / 0.08 | 60 | 5.27 / 5.37 | 13.84 / 13.51 | 13.86 / 13.51 | 13.88 / 13.53 |
| Exact | 3,532 / 3,527 | 1,200,048 | 9.51 / 9.64 | 18.06 / 17.77 | 18.12 / 17.81 | 18.14 / 17.83 |
| Reuse | 3,607 / 3,535 | 1,200,048 | 9.52 / 9.54 | 17.96 / 17.58 | 18.01 / 17.59 | 18.03 / 17.61 |

On 7E, 1,200,000 B of public dependencies folded to one 12 B pair. The
private result contains two indices with flags. The repeated-read P95
fell from 18.53 / 17.98 to 14.84 / 14.86 ms and P99 from 18.80 / 18.44
to 15.10 / 15.09 ms. With pair insertion the duplicate sort is already
gone. Compact publication then has little effect on this case.

| Build | Unique completed µs | Unique CPU µs | Resident completed µs | Resident CPU µs |
|---|---:|---:|---:|---:|
| 7E | 226 / 545 | 225 / 194 | 1289 / 1295 | 1289 / 1296 |
| Compact | 221 / 544 | 220 / 189 | 1293 / 1287 | 1294 / 1288 |
| Pair | 223 / 545 | 222 / 200 | 1286 / 1291 | 1287 / 1291 |
| Pair + compact | 220 / 549 | 219 / 190 | 1288 / 1288 | 1289 / 1289 |
| Split | 228 / 546 | 228 / 193 | 1298 / 1288 | 1299 / 1288 |
| Exact | 222 / 544 | 221 / 195 | 1289 / 1305 | 1290 / 1306 |
| Reuse | 226 / 544 | 224 / 192 | 1283 / 1287 | 1284 / 1288 |

On 128 distinct pairs, compact publication took 0.15 / 0.15 µs and
1,036 B against 2.43 / 2.41 µs and 2,600 B on 7E. With the lookup it
took 0.15 / 0.16 against 2.31 / 2.30 µs at the same respective sizes.
The resident scene has no arcs. Its result fell from 40 to 12 B, with
publication near the clock floor. Neither scene establishes a consistent
frame ranking. Native Vulkan's unique scene includes slot waits.

### CPU regression controls

Forward / reverse medians of 101 builds in µs. Each build includes
logical expansion through schedule construction, with public verification
outside the compact timer. The extra verification can affect subsequent
heap state. These fixtures use the independent [7F.1 inputs](graph.md#measurement-boundary).

| Build | 100k reads | 16,384 unique | Long chain | Small after 100k | 64 overlapping writers |
|---|---:|---:|---:|---:|---:|
| 7E | 8511 / 8373 | 1838 / 1829 | 5736 / 5715 | 0.22 / 0.22 | 1000 / 1010 |
| Compact | 4752 / 4952 | 995 / 1005 | 5056 / 5031 | 0.26 / 0.22 | 870 / 865 |
| Pair | 4169 / 4120 | 1986 / 1987 | 5991 / 5819 | 0.23 / 0.23 | 1011 / 979 |
| Pair + compact | 4288 / 4092 | 1176 / 1175 | 5234 / 5225 | 0.22 / 0.22 | 872 / 882 |
| Split | 4069 / 4152 | 1945 / 1946 | 5779 / 5857 | 0.23 / 0.28 | 867 / 868 |
| Exact | 12174 / 11874 | 1849 / 1841 | 5837 / 5757 | 0.22 / 0.22 | 1002 / 992 |

Adding pair lookup to compact publication saved another 0.58 / 0.87 ms
on repeated reads and 14 / 17 µs on four views. It also cost a
[256 KiB table](graph.md#verification-and-handoff) on the grid, about
17–18% extra construction time there and 3–4% on the chain. Keep it
as a control for workloads dominated by duplicate pairs. Split fields
helped 64 overlapping writers but had no reliable advantage in the frame
cases. Exact sizing again incurred the [heap-sensitive slowdown](graph.md#exact-access-reservation)
in the CPU sweep. It saved capacity on arrays with no index or matrix
and had mixed frame results. The smaller reservations alone do not
justify changing the common path.

### Second sequence scan

Compare 7E to reuse with the same graph construction. Times in µs.
Dense sequences use a shuffled permutation and state ordering. Sparse
sequences use stride 100,003, depth ties and back-to-front ordering.
Cuts and the isolated effect use four physical passes.

| Scene | Order 7E | Order reuse | Completed 7E | Completed reuse | Process CPU 7E | Process CPU reuse |
|---|---:|---:|---:|---:|---:|---:|
| Dense | 28.94 / 28.83 | 23.31 / 22.19 | 1368 / 1391 | 1361 / 1382 | 1369 / 1392 | 1362 / 1383 |
| Sparse | 39.81 / 39.62 | 33.88 / 33.34 | 2484 / 2240 | 2478 / 2257 | 2486 / 2240 | 2479 / 2258 |
| Cuts and effect | 0.04 / 0.04 | 0.04 / 0.04 | 14.82 / 14.99 | 15.04 / 15.58 | 14.20 / 13.56 | 14.25 / 13.81 |

The second scan cost about 6 µs on the 10k cases and 61.5 µs on 100k
ordered reads. The frame and CPU effects changed sign by round or
backend. Keep the existing scan. Reconsider storing four bytes per
group if larger live phases make that saving material across full frames.

## Live work and entry uploads

The compact build on both backends. Scheduling is the partition stage.
Times in µs. Graph B is the concurrent reservation peak.

| Scene | Removed operations | Entry + generated B | Graph B | Scheduling | Frame P50 | Completed | Process CPU |
|---|---:|---:|---:|---:|---:|---:|---:|
| Explicit | 0 | 640,000 + 160,000 | 0 | 0.04 / 0.03 | 353 / 352 | 355 / 354 | 355 / 354 |
| All live | 0 | 640,000 + 160,000 | 2,880,528 | 785 / 784 | 1288 / 1284 | 1293 / 1287 | 1294 / 1288 |
| Four views | 0 | 65,664 + 16,384 | 364,112 | 118 / 118 | 195 / 196 | 215 / 215 | 215 / 215 |
| Two live | 4 | 65,664 + 8,192 | 364,112 | 107 / 107 | 177 / 178 | 179 / 181 | 179 / 180 |
| One live | 6 | 65,664 + 4,096 | 363,536 | 104 / 104 | 169 / 173 | 171 / 177 | 171 / 177 |
| Four views, shared | 0 | 65,568 + 16,384 | 362,888 | 116 / 116 | 187 / 186 | 189 / 190 | 189 / 189 |

The first two cases draw 10k indexed instances in one draw from the
same resident mesh. Both images matched. The graph adds roughly
0.93 ms per completed frame including application declarations. Most
of that difference is in partitioning even without a dependency pair.
T2 is 196 B against 192 B. Compiler peak is 1,986,048 B against
1,985,892 B. The four-view cases each draw 256 instances per live view.
They clear the same target and have observable render groups, so this
tests scheduling and sharing on one queue. In the first three, culling
removes one dispatch and one render per dead branch. It leaves all
matrix and camera uploads at entry. Sharing one producer across all four
instead avoids three dispatches and three 32-byte camera reservations.
All surviving final images agreed. No transient pooling or upload
pruning is included.

## Permanent comparisons

Use the [five-path protocol](backends.md) with the
[pinned checkouts](../../benchmarks/external/README.md#reproduction).
Vulkan 1.4.357, bgfx `480b30456`, bx `7aa5c5952`, bimg `8ac8ecf85`,
Flecs `fa6554710`, GCC 15.3 with GNU C11, `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread`
and release64 bgfx. [Shader digests](../data/vrx-7f2/shaders.sha256)
include the integrated graph shaders. The permanent controls use explicit
frames, no temporal scheduling and an 800 × 600 offscreen target. Scaling,
threading, core and encoding used the unchanged 7E library from the
start of the session. No change to explicit frames, draw strategy,
barriers or placement was under test in these four groups.

Each trial uses a fresh process. Separate probes compare full images to
strict VRX, check native bindings and count transfers by source and
destination flags. One cold frame and four warm-ups precede 101
continuous frames and 101 individually drained frames. Reverse the order
on the second pass. Wall time runs from the end of preparation through
submission including slot waits. GPU timestamps include uploads and
rendering. Completed FPS includes gaps. Latency ends at idle. The summaries
include setup, RSS, Vulkan allocation sizes, aggregate process CPU,
bindings and P50/P95/P99. Each P99 is a short-series observation.

### Thread budgets

[Samples](../data/vrx-7f2/threads/samples.log.gz) · [Summary](../data/vrx-7f2/threads/summary.csv) · [7E](../data/vrx-7e/threads/summary.csv)

50k matched inputs. Each cell gives completed FPS / aggregate renderer
process ms per continuous frame, averaged over both orders. Count the
coordinator in every budget. The last row assigns one of the four extra
threads to rendering. The fixed simulation runs in a separate process.

| Work and path | Idle, one | Idle, five | Competing, one | Competing, five |
|---|---:|---:|---:|---:|
| Unique VRX SDL | 102 / 9.77 | 113 / 10.85 | 103 / 9.75 | 108 / 11.27 |
| Unique VRX Vulkan | 148 / 6.79 | 169 / 7.82 | 133 / 7.51 | 159 / 8.33 |
| Asteroids VRX SDL | 151 / 6.65 | 166 / 7.34 | 138 / 7.28 | 141 / 8.61 |
| Asteroids VRX Vulkan | 185 / 5.41 | 211 / 6.07 | 166 / 6.09 | 187 / 6.89 |
| Unique bgfx | 152 / 6.61 | 124 / 15.16 | 150 / 6.68 | 121 / 14.91 |
| Asteroids bgfx | 137 / 7.30 | 107 / 16.96 | 131 / 7.66 | 98 / 17.56 |
| Unique bgfx with render thread | — | 81 / 20.34 | — | 75 / 21.42 |

On unique draws, P99 simulation ticks on VRX Vulkan went from 177–189
to 198–203 µs at budget five. VRX SDL stayed within 157–163 µs. The
threaded bgfx case waited 9.1–9.4 ms at the median. Keep single-thread
controls and use VRX workers when the CPU budget permits. The two
competing one-thread Vulkan asteroid runs spanned 148–184 FPS, too much
variation to promise the idle gain. All 88 timed rows matched 7E work
and placement. Median wall ratios were 1.006 / 0.997 for VRX SDL / Vulkan.

### Five paths

[Core](../data/vrx-7f2/core/summary.csv) · [Raw](../data/vrx-7f2/core/samples.log.gz) · [Encoding](../data/vrx-7f2/modes/summary.csv) · [Audits](../data/vrx-7f2/modes/samples.log.gz) · [7E](../data/vrx-7e/core/summary.csv)

Median of the two renderer wall medians in µs for matched / resident work.
Ordinary slice bindings, 10k inputs except for 50k asteroids.

| Scene | Direct SDL | VRX SDL | Direct Vulkan | VRX Vulkan | bgfx |
|---|---:|---:|---:|---:|---:|
| Repeated | 619 / 26 | 1014 / 43 | 513 / 25 | 757 / 42 | 1171 / 57 |
| Unique | 939 / 927 | 1701 / 1632 | 692 / 687 | 1334 / 1239 | 1337 / 1308 |
| Materials | 1204 / 104 | 1872 / 314 | 653 / 54 | 1158 / 273 | 1866 / 170 |
| Asteroids | 3224 / 341 | 5268 / 378 | 2527 / 324 | 3825 / 370 | 5597 / 561 |
| Strict UI | 819 / 810 | 1468 / 1479 | 654 / 637 | 1134 / 1111 | 1767 / 1766 |

Producer-binned materials took 127 / 89 µs on VRX SDL / Vulkan with 256
draws and 800 kB. Fixed asteroid bins took 413 / 404 µs with 1,000 draws
and 4 MB, slower than consecutive runs in this comparison. The
[existing investigation](../../TODO.md#follow-ups-from-6k) covers this
variation. The summaries also cover dynamic grouping and the direct
Vulkan staging controls. The 142 core cases matched 7E native counts,
placement, stream sizes and compiler peak. Median VRX wall ratios were
1.004 / 1.006 and GPU ratios 1.000 / 0.999. The 26 encoding audits
matched 7E byte for byte. All 20 strict validation runs passed. SDL and
VRX used 14 → 1, bgfx 7 → 1 and direct Vulkan included source flags
14, 6 and 7. The tables record regions and bytes in each bucket.

### Scaling

[Samples](../data/vrx-7f2/scale/samples.log.gz) · [Percentiles](../data/vrx-7f2/scale/summary.csv) · [7E](../data/vrx-7e/scale/summary.csv) · [Visibility and overdraw](backends.md#scaling)

Median of the two renderer wall medians in µs for VRX SDL / VRX Vulkan.
The resident grid keeps the same visible inputs, with ten layers at 1M.
Native address checks cover the occluded draws.

| Inputs | Repeated | Mixed | Unique |
|---:|---:|---:|---:|
| 1k | 9.44 / 8.64 | 41.0 / 32.3 | 155 / 124 |
| 10k | 43.3 / 42.3 | 342 / 274 | 1,630 / 1,237 |
| 100k | 351 / 351 | 3,581 / 2,743 | 20,278 / 11,893 |
| 1M | 7,187 / 7,197 | 61,883 / 34,088 | 669,018 / 140,086 |

At 1M repeated inputs, preparation alone took 6.29 / 6.15 ms and replay
22 / 20 µs. At 1M unique, recording took about 14 ms per backend, replay
595 / 67.5 ms, and direct SDL / direct Vulkan wall 592 / 109 ms.
VRX completed 1.48 / 6.87 FPS. The SDL and Vulkan GPU intervals had
medians near 59 / 19 ms, with P99 as high as 152 / 59 ms. See the
[separate tracking probe](scheduled-copies.md#scaling-and-sdl-tracking).
These measurements do not identify the cause of individual GPU tails.

All 114 timed rows matched 7E work, command sizes and transfer buckets.
Median wall ratios to 7E were 1.005 / 1.001. As before, 112 rows matched
the selected placement. Separate the two bgfx 1M repeated uploads using
6 → 1 for 80 MB from the 7 → 1 baseline. The pinned bgfx draw limit
excluded 100k unique, 1M mixed and 1M unique. All four other paths ran
at every size. Test compilation and short offscreen checks on the
secondary GPU overlapped parts of the scaling run. Treat small timing differences as inconclusive.

### Graph-free history

[Paired runs](../data/vrx-7f2/history/summary.csv.gz) · [Raw](../data/vrx-7f2/history/samples.log.gz) · [Builds](../../benchmarks/external/history.sh) · [Checks](../../benchmarks/external/integrated.py)

Use the final library, 6L (`c505bb3`) and 6K (`d4e8d1c`) on the same
host and GPU. Match all five scenes in strict and resident modes.
60 probes and 480 timed processes passed. On each backend, images,
bindings, T1 and T2 sizes, draws, regions and bytes matched. All three
executables used 14 → 1. No placement change contributed to these
comparisons. The 6K executable lacks peak Vulkan allocation reporting.
Compare T2 digests within each opcode numbering because graph work
added new private commands after 6L.

Each cell is the median of 40 current / control ratios, pairing by
scene, mode and round on each backend. Use per-run medians for stages,
renderer wall and GPU intervals, whole continuous windows for aggregate
CPU and completed FPS. Four rounds per counter setting reverse order on
even rounds. Light disables only per-draw counting.

| Path | Control | Counter | Record | Compile | Validate | Replay | Wall | CPU | GPU | FPS |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| SDL | 6L | On | 1.024 | 1.007 | 0.963 | 0.999 | 1.002 | 1.009 | 1.000 | 0.991 |
| SDL | 6L | Light | 1.009 | 0.999 | 0.962 | 1.002 | 0.998 | 0.996 | 1.000 | 1.004 |
| Vulkan | 6L | On | 1.008 | 1.007 | 0.967 | 1.004 | 1.003 | 0.999 | 1.000 | 1.001 |
| Vulkan | 6L | Light | 1.002 | 1.009 | 0.964 | 1.004 | 1.001 | 1.003 | 1.000 | 0.996 |
| SDL | 6K | On | 1.010 | 1.013 | 0.813 | 1.001 | 0.976 | 0.978 | 1.000 | 1.023 |
| SDL | 6K | Light | 1.012 | 1.011 | 0.827 | 1.004 | 0.971 | 0.973 | 1.000 | 1.027 |
| Vulkan | 6K | On | 0.997 | 1.006 | 0.818 | 1.003 | 0.956 | 0.968 | 1.000 | 1.033 |
| Vulkan | 6K | Light | 1.019 | 1.012 | 0.813 | 1.008 | 0.967 | 0.975 | 0.999 | 1.026 |

The small CPU ranking against 6L reversed with light counting on both
backends. Keep existing replay and command encoding. **Unique draws
show a repeatable validation regression against 6L.** All eight
comparisons per backend and mode were slower at 10k unique draws. Median
paired increases were 6.0% / 7.2% for matched and 8.9% / 8.9% for
resident SDL / Vulkan. Across the two counter settings, resident command
validation took 236 / 236 µs against 217 / 218 µs. Resident renderer
wall medians were 1599 / 1231 µs against 1581 / 1204 µs.

The [timer](../../benchmarks/external/probes.c) isolates
[command validation](../../vendor/vrx/src/backend/validate.c), which
precedes replay and is unchanged since 7E. The unmodified 7E core
control here already took 239 / 239 µs on those resident draws and
[archived 7E](../data/vrx-7e/core/summary.csv) took 240 / 238 µs. The
6K control took 255 / 254 µs with the counter enabled. The integrated comparison
cannot isolate which change since 6L caused the cost. The [7H.1 investigation](command-validation.md) isolated validation from graph publication.

## Shared checks

[Fresh control](../data/vrx-7f2/before.csv) · [After](../data/vrx-7f2/after.csv) · [Repeat](../data/vrx-7f2/repeat.csv) · [7F.1](../data/vrx-7f1/repeat.csv) · [M1](../data/vrx-baseline.csv)

The [explicit suite](../../benchmarks/README.md#cpu-baseline) times
begin through compilation with SDL doubles. All 32 workloads matched
the fresh and preceding controls on work, command size, transfers and
peak bytes. Median elapsed ratios were 0.988 / 0.997 against the fresh
control and 0.997 / 0.997 against 7F.1. On the 22 shared M1 rows they
were 0.641 / 0.643. M1 omitted part of begin and replicated uploads.
The initial optimized empty and tiny frames took 0.64 and 0.83 µs, back
to 0.50 and 0.67 µs on repeat. The 8,192 small writes took 53 / 53 µs
against 28 at M1. Keep the [allocator follow-up](../../TODO.md#84-upload-placement-and-staging-budgets).

On repeat, recording 100k unique draws took 1.346 ms and compilation
2.689 ms. Each input used 80 B T1 and each output about 68 B T2. One
8 MB transfer covered 100,001 requests at 29,725,252 B peak. For identical
draws, four workers recorded in 441 µs against 1,403 µs inline.

Both [smoke runs](../data/vrx-7f2/after.log) matched [480,000 pixels](../data/vrx-7f2/repeat.log).
The 12 Bake debug presentation command buffers per run had GPU medians
of 9.040 / 9.296 µs against 8.816 at [7F.1](../data/vrx-7f1/repeat.log)
and 10.048 at [M1](early.md#1-establish-correctness-and-performance-baselines).
Each transferred 148 B in three regions. CPU frame medians including
presentation waits were 16.28 / 16.43 ms. These short runs include pacing.

The [full suite](../data/vrx-7f2/gpu.log) passed on RTX with synchronization
validation, Vulkan lifetime and recovery checks. All eight placements
passed in both modes on [RTX](../data/vrx-7f2/nvidia.log) and
[integrated Radeon](../data/vrx-7f2/radeon.log). [Sanitizers](../data/vrx-7f2/sanitizers.log)
covered 15 CPU suites and the private/public schedule comparison.
Both selected library objects matched the compact candidate byte for
byte with probes disabled. Separate [portable traces](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/gpu/graph/compile_trace.c)
of integration, copies and compute matched across all builds, including
the rejected declarations. The graph checker rejected 22 damaged inputs
including missing and duplicate trials and changed work or storage.
The external comparison tests and placement bucket test passed.

Bake rebuilt the library, recursive projects, both examples and Flecs
benchmark. Both examples ran 12 frames on SDL GPU and native Vulkan.
Installed-header consumers, formatting, Clang 19, shell syntax, strict
mypy, Doxygen, SPIR-V validation and all 11 architecture diagrams passed.

## Reproduction

Run from the root with [pinned dependencies](../../benchmarks/external/README.md#reproduction),
the [graph prerequisites](../../benchmarks/vrx/gpu/graph/README.md),
the archived Git revisions and an idle display on the selected GPU.
Use the default process allocator. Use the same drivers for every
paired comparison. All output paths must be fresh.

```bash
set -eo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
out=$(mktemp -d)
bash benchmarks/run.sh --execution "$out/frames"
python3 -B benchmarks/vrx/gpu/graph/check.py "$out/frames" > "$out/checked.csv"
gzip -cdf "$out/frames"/summary.csv* | cmp - "$out/checked.csv"
bash benchmarks/external/build.sh "$out/build" --vulkan
bash benchmarks/external/ids.sh "$out/build"
bash benchmarks/external/history.sh "$out/build"
for group in scale threads core modes history; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/build"
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" > "$out/$group-checked.csv"
    gzip -cdf "$out/$group"/summary.csv* | cmp - "$out/$group-checked.csv"
done
```

The recorded run split the graph command into build, audit, measure,
CPU controls and check. Use the [7E sources](graph.md#verification-and-handoff)
for the first four explicit groups to reproduce the original binary.
The history run rebuilt the current executable with the selected
compiler and compared the shaders and measurement layers byte for byte.
The [history script](../../benchmarks/external/history.sh) builds the
archived programs with their own libraries. Both use the current
timing layer. Follow the [standard suite commands](graph.md#reproduction)
twice after capturing a fresh CPU control with `bash benchmarks/run.sh`.
Use the [shared checks](../../TODO.md#implementation-and-verification-checklist)
and [example commands](compute.md#reproduction). For CPU sanitizer runs
use GCC `-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer`,
leak detection enabled and UBSan set to halt on error.
