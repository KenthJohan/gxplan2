# Rendering specialization

Verified 2026-12-31 on `work-model`, working tree following `3584321`.

**Share graph traversal and keep rendering data in VRX.** The two
compilers agree on the ordering and liveness rules. The
[public inspection cost](#separating-public-inspection-from-scheduling)
merits tracking. The [paired renderer runs](#paired-graph-runs) show no
sustained loss in completed FPS.

## What the two compilers share

The [independent compiler](../../vendor/vrx/WORK.md#rendering-specialization)
and VRX both need a deterministic order of a finite graph, a rejection
witness when that fails, the producer closure of a set of roots and
explicit order through removed work. They now compile the same
[traversal](../../vendor/vrx/src/work/graph/traversal.h). Both own their
nodes, arcs, counts, order and queue. No graph conversion, new per-frame
allocation or record per shader invocation is required.

| Decision | Common rule | Representation or permission that stays local |
|---|---|---|
| Ordering and liveness | Consume one count per active arc. Choose the smallest ready ID. From a valid full order, propagate only producer reasons backwards. Bridge only explicit paths. | Work uses sorted rank and combined pairs. VRX uses declaration indices, renderer IDs, pass edges, parallel arcs and a rollback point for each additional root set. |
| Coverage | Each read and exit observation must have a defined source. A partial replacement inherits gaps. | Work follows finite cell maps and distinguishes possible clobbers. VRX uses byte and subresource regions, guaranteed patches, access stages and guarded reads. |
| Storage | Protect overlapping readers of the old source and hold exported sources through exit. | Work can search both reuse directions. VRX needs a proof from live dependencies, explicit order, ancestry or terminal ownership before accepting overlapping writers. |
| Grouping | For equal classes and a count limit, take the longest permitted prefix of the chosen order. | Typed packets carry several instances. VRX checks mesh and binding identity, IDs, effects, device limits and phase cuts. Joining copies needs forward adjacency, a directional condition. |
| Lifetime | Keep each contributing source through its last read. | Work records read and write instants per cell. VRX rounds regions to live steps and physical passes. Allocation generations, submission pins and fence retirement belong to the renderer. |

The distinction is observable. When D reads P and only D → Q is explicit,
removing D leaves **no** order between the overlapping writers P and Q.
Both directions are feasible in the [work reference](../work-model.md#two-writers-sharing-one-location).
Both renderer modes reject the fresh graph and plan setup rejects its
definition. Inserting a chosen direction into the input can introduce a
cycle before culling. It would test a different program.

## Graph projections

The control is `35843210564a09962bc74650be56c31583a0b708` on
`work-model`. Capture the projections with the added observers against
unchanged production sources first. The [candidate](../../vendor/vrx/src/rendering/constraints/projection.c)
replaces the duplicate heap, sorts, cycle walk, liveness and explicit
bridges. The VRX source at the control is unchanged since
[9.6](integrated-9.md#permanent-external-comparisons).

| Identical observations | Success | Rejection | Checked fields |
|---|---:|---:|---|
| [Public and compact](../data/vrx-12.4/cpu/before-graph.txt) | 932 | 23 | Live IDs in order, pass, phase, declaration index, copy cut, sorted live pairs with combined reasons or exact diagnostic |
| [Reusable root choices](../data/vrx-12.4/cpu/before-plans.txt) | 17 | 18 | Same projections against fresh analysis, with independent lifetime and pass assertions in the tests |

With B → A → C explicit and A reading B, keeping A retains B for data.
Removing A still forces a cut after B when B and C survive. With A, B,
C declared in that order, B → A, C → A, A → B, A → C and the additional
read at A, the newest incoming arc at A comes from B. The public graph,
compact schedule, plan compilation and both modes of the same sealed
frame report `dependency cycle [A #8] [B #9]`. Collapsing B → A at first
insertion makes C the last predecessor. Keep the two reasons separate
until publication. This closes the [7F.2 diagnostic follow-up](../../TODO-DONE.md#124-rendering-specialization)
without adopting the old insertion experiment.

The [original runner](../data/vrx-12.4/checks/original-equivalence.txt)
reported 150 legal streams, 60 rejections and 120 detected faults. All
its individual results recur in the [expanded comparison](../work-equivalence.md#reusable-plans).
Both builds produce [the same expanded trace](../data/vrx-12.4/cpu/after-equivalence.txt)
including 90 legal plan streams. The [isolated work comparison](../data/vrx-12.4/checks/work.txt)
still has 2,145 feasible, 2,792 invalid, 1,662 unsafe and 412 unsupported
cases. The oracle remains test-only.

## Representation costs

[Planner inputs and assertions](../../benchmarks/vrx/cpu/specialization.c)
are fixed before each timer. One discarded trial precedes 101 observations
per shape. Four rounds alternate old and new binaries on logical CPU 4.
The last two rounds reverse the order of the representations within each
trial. The repeat series uses 12 rounds for these planner comparisons,
reversing the inner order every two rounds. Use the actual C planners at `-O2`. Stop at return, before checking
and freeing the result. A separate GNU linker wrap run records requested
allocation sizes, peak simultaneous bytes, peak temporary bytes and
retention at return. Peaks need not coincide. No input arrays, RSS,
allocator size classes or GPU memory enter these counts.

### Coverage, storage and lifetime

P writes the whole array. A reads it, U replaces the central half in
place, L and exit read the child. Descending IDs oppose the only safe
order. Check every source, both inherited gaps and the last use of every
four-byte word. Work times `work_compile` including validation, binding,
the storage search and four batches. VRX times logical expansion and public
graph construction including range lifetimes. The products differ. This
tests whether the general representation scales with covered bytes on
the same input. It cannot isolate the cost of a single interval query.

The [space probes](../data/vrx-12.4/cpu/after-space.txt) match before
and after integration. Times are medians of four candidate process medians.

| Words | Cell plan µs | VRX ranges µs | Cell allocations | Cell peak / retained B | VRX peak / retained B |
|---:|---:|---:|---:|---:|---:|
| 4 | 0.77 | 1.03 | 16 | 1,912 / 920 | 2,796 / 1,204 |
| 16 | 2.55 | 1.16 | 20 | 5,272 / 2,360 | 2,796 / 1,204 |
| 64 | 13.84 | 1.09 | 24 | 18,712 / 8,120 | 2,796 / 1,204 |
| 256 | 156.50 | 1.10 | 28 | 72,472 / 31,160 | 2,796 / 1,204 |
| 1,024 | 2,446.09 | 1.69 | 32 | 287,512 / 123,320 | 2,796 / 1,204 |

At four words the cell representation wins on time and space. At 1,024
words it materializes 1,536 sources and [compares source pairs](../../vendor/vrx/src/work/compiler/storage.c)
to detect reuse conflicts. The VRX declarations still have the same
four accesses and two gaps. VRX makes 26 allocations throughout.
Retain the range representation for contiguous render resources.

The first 1,024-word VRX comparison slowed in all four pairs, by
0.6–29.5% with a median of 6.2%. This is a microsecond query next to
a millisecond cell search. The extent changes the number of sources
in that search even though the VRX graph shape is fixed. In
[12 new pairs](../data/vrx-12.4/cpu-repeat/) the same interleaving
gave 0.917× with a range of 0.523–1.775×. To separate the measurement,
compute the cell answer once, then time only VRX between checks of
every source and interval. The 12 isolated pairs gave **1.000×**
(0.962–1.019×), with medians of 1,042 and 1,037 ns. The apparent
slowdown did not survive repetition or isolation. These runs cannot
identify a particular cache or clock effect.

### Grouping a fixed order

Use 4,096 already ordered packets, class runs of 128, capacity 127 and
one or 17 splittable instances per packet. Time only `work_group` and
`vrx_batch_phase` including allocation. Both produce the same 64 or 576
cuts and spans. Check first packet, instance offset, count and exclusive
end against the expected ordinal sequence. Work starts with materialized
records and a class lookup. VRX checks the typed geometry and bindings.
Neither timing includes input construction, ordering, T2 or replay.
This experiment does not change how workers record draws.

| Instances per packet | Work µs | VRX µs | Allocations each | Work / VRX retained B |
|---:|---:|---:|---:|---:|
| 1 | 12.16 | 2.02 | 4 | 1,536 / 1,280 |
| 17 | 85.46 | 14.41 | 8 | 24,576 / 20,480 |

The [grouping loop](../../vendor/vrx/src/work/compiler/batch.c) must account for
arbitrary permitted cuts per record. VRX knows the allowed splits of a
packet and can advance several instances together. Keep the longest-prefix
rule and the [typed implementation](../../vendor/vrx/src/rendering/compiler/batch.c).
The experiment leaves ordering fixed.

## Graph construction

The [historical generator](https://github.com/KenthJohan/gxplan2/blob/74f110c95dfa63592681fe383ed6f11fd420aa97/benchmarks/vrx/cpu/graph/run.c)
times expansion through public graph return or through compact execution
order return. Public analysis includes ranges, lifetime construction and
reason publication. Compact trials also build and check the public result
outside the clock. Each case checks the expected order, accesses, reasons
and live counts on the same seeds. The historical cold and after labels
select fixture order. Neither build caches graph scratch between calls.

The [four rounds](../data/vrx-12.4/cpu/) each cover 20 cases per projection.
Across the 80 paired ratios of process medians per projection, candidate
time was 0.998× public and 0.983× compact. No graph case slowed in all
four pairs. The smallest public case ranged from 0.969× to 1.289× with
control medians of 311–401 ns. The apparent gain on the matching fixture
was consistent across the four pairs. These ratios include expansion
and allocator behavior, so they cannot identify heap cost alone.

| Graph | Public µs, control → shared | Compact µs, control → shared | Shared compact P95 / P99 µs |
|---|---:|---:|---:|
| 100k reads | 13,369 → 13,710 | 5,112 → 5,083 | 5,390 / 5,521 |
| 256 matched groups | 177.4 → 166.7 | 148.4 → 137.7 | 142.7 / 145.6 |
| 256 fan-in | 178.4 → 170.2 | 150.4 → 142.4 | 146.3 / 148.9 |
| 8,192 chain | 3,660 → 3,654 | 2,677 → 2,673 | 2,786 / 2,815 |
| 8,192 bridge | 2,696 → 2,689 | 2,651 → 2,638 | 2,743 / 2,880 |
| Dense | 2,453 → 2,465 | 1,000 → 979 | 1,011 / 1,135 |

Repeating all graph trials gave median ratios of 1.003 public and
0.998 compact. For public 1k and 10k repeated reads, the second run
gave 1.012 and 1.015 with all four pairs slower. Both reversed at least
once in the first run. Compact 10k did not show a consistent penalty.
The one-read compact fixture moved from 0.980 to 1.170 between runs,
with the second control at 265 ns. Keep those small-case samples for
future comparison. The shared traversal has no additional allocation
or per-access conversion.

### Separating public inspection from scheduling

Across eight pairs the public 1k, 10k and 100k read medians were 1.012,
1.014 and 1.015× control. Compact ratios were 0.994, 0.993 and 0.995.
Public inspection includes sorted dependencies and lifetime construction.
An [instrumented repeat](../data/vrx-12.4/profile/) brackets these stages
with [linker probes](../../benchmarks/vrx/cpu/projection-times.c). Four
more pairs gave the following ratios. Every measured wall interval
equalled the sum of its stages.

| Case | Total | Expand | Dependencies | Full order through storage | Live order and publish pairs | Lifetimes |
|---|---:|---:|---:|---:|---:|---:|
| 1k reads | 1.005 | 0.994 | 1.004 | 1.002 | 1.009 | 1.012 |
| 10k reads | 0.993 | 0.991 | 1.000 | 1.000 | 1.003 | 0.995 |
| 100k reads | 0.997 | 0.990 | 0.996 | 1.002 | 1.015 | 0.996 |
| Matched groups | 0.933 | 0.983 | 0.997 | 0.757 | 0.887 | 0.998 |

The archived fixture calls the last three displayed stages `cull_ns`,
`schedule_ns` and `publish_ns`. On 100k repeated reads the control used
529 µs for full order through storage, 3,830 µs for live order and
pair publication, and 4,745 µs for lifetimes. The shared traversal also
serves compact schedules. The largest positive shift remained in the
interval that includes sorting repeated pairs for the public API.
Instrumentation changes layout and the combined interval cannot attribute
that shift to the sort or traversal alone. Preserve the small public cost
as a limitation. The evidence does not justify keeping a second scheduler
or folding pairs earlier and changing cycle diagnostics.

## Renderer checks

The [array](../data/vrx-12.4/cpu/after-arrays.csv) and
[join](../data/vrx-12.4/cpu/after-joins.csv) probes matched the control
byte for byte across 42 and 24 frames. Neither renderer allocated in
worker recording. The following repeated 10k input frame uses existing
capacity. Count calls from begin through compilation, including temporary
graph analysis. Retention covers the eight tracked reusable arrays.
Compiler peak measures occupied bytes across the wider compilation.

| Path | Allocations in either mode | Retained B, optimized / reference | Occupied peak B, optimized / reference |
|---|---:|---:|---:|
| Explicit | 0 | 487,948 / 749,836 | 3,020,284 / 3,340,284 |
| Fresh | 12 | 1,368,040 / 1,629,928 | 5,022,552 / 5,342,552 |
| Plan | 0 | 1,368,040 / 1,629,928 | 5,022,112 / 5,342,112 |

With 128 versions, the repeated fresh join retained 16,896 B and the
plan join retained 15,624 B including 1,024 B of scratch. Neither join
grew. The frame with fresh analysis made 11 allocations overall.

### Commands, outputs and recovery

The [unchanged](../data/vrx-12.4/before/audit/) and
[shared](../data/vrx-12.4/after/audit/) audit directories compared
byte for byte. Each has 52 fresh and 52 plan rows (13 scenes × two
modes × two backends) plus 48 chain rows for merged and separate passes.
The [manifest](../data/vrx-12.4/after/audit/outputs.sha256) covers
portable traces, complete image and buffer outputs, schedules, raw
T2, generated tables and decoded references. The
[pass comparison](../data/vrx-12.4/after/audit/chains.sha256) checks
group boundaries and inherited state. Both
[control](../data/vrx-12.4/checks/old-vrx.log.gz) and
[candidate](../data/vrx-12.4/checks/gpu.log.gz) renderer suites gave
identical logs, including mutation rejection, slot reuse, retries,
partial submission, wait failures and Vulkan lifetime recovery.
[RTX](../data/vrx-12.4/checks/placement.log.gz) and
[Radeon](../data/vrx-12.4/checks/radv-placement.log.gz) passed all eight
placements in both modes. External timings are RTX only.

The first [control](../data/vrx-12.4/checks/old-audit.log.gz) and
[candidate](../data/vrx-12.4/checks/new-audit.log.gz) historical audits
both failed on the number of rejected compiles. In `76a9887` indirect
inputs added ten rejected compiles and a success to the integration
fixture. That revision also inserted an opcode before indexed draws.
Running the [previous fixture](https://github.com/KenthJohan/gxplan2/blob/56a0bcbf3b93ec18cb14e8aa92df73583ea6f87b/vendor/vrx/tests/integration.c)
restored 30 rejections and eight successes. The expanded fixture ran
separately with 40 and nine. The [historical check](../../benchmarks/vrx/gpu/graph/README.md#7h-control-for-81)
retains the old counts and hashes. Only the historical comparison
serializes the earlier command numbers at checked command boundaries.
An operand with the same numeric value is unchanged. The actual command
buffers, traces and files compared across this integration retain all
current opcode numbers.

### Standard controls

The [unchanged](../data/vrx-12.4/checks/old-bench.log.gz) and
[shared](../data/vrx-12.4/checks/new-bench.log.gz) standard CPU runs
matched all 32 cases in [9.6](../data/vrx-9/integrated/checks/final-bench.log.gz)
on inputs, result, physical work, memory peak and T1/T2 sizes. Median
per-case elapsed and compilation ratios were 0.988 and 0.993 to the
unchanged build and 1.000 and 1.009 to 9.6. The test device measures
begin through compilation. Use five trials after warm-up, 101 for pairs.

| One worker, optimized | M1 | 9.6 | Control | Shared |
|---|---:|---:|---:|---:|
| Empty CPU ns | 160 | 651 | 521 | 531 |
| Sorted 100k CPU ms | 3.228 | 2.318 | 2.506 | 2.336 |
| Sorted 100k compile ms | 1.083 | 0.912 | 0.933 | 0.924 |
| Sorted 100k peak B | 15,725,164 | 20,800,372 | 20,800,372 | 20,800,372 |

Across the 22 shared keys, elapsed time was 0.733× the
[original baseline](../data/vrx-baseline.csv). M1 omitted backend setup
and transferred 24 MB in three copies for sorted draws. Both current
builds transfer 8 MB in one copy. M1 has no corresponding graph, stage
or latency series. Empty frames remain slower. Both swapchain checks
matched all 480,000 pixels. Median GPU times for 12 command buffers
including copies were 11,104 and 10,352 ns. These short runs establish
no improvement.

## External comparisons

The [permanent controls](../../benchmarks/external/README.md#integrated-controls)
use fresh processes in forward and reverse order, temporal policy off,
and the same targets, shader inputs and uploads within a trial key.
A cold frame drains. Four warm frames precede 101 continuous frames and
101 individually drained frames. The CSV `fps` measures completion intervals
on the device. Host FPS divides 101 by the elapsed window in seconds
through the final drain. Process CPU divides `window_cpu` by 101 and
includes preparation and the drain. A competing simulation runs in a
separate process. Stage and GPU times use the continuous frames. Latency
uses the drained frames. Percentiles use nearest rank within a process.
P99 here is the second slowest observation.

The [first control series](../data/vrx-12.4/before/) overlapped some
short test compiles during graphs, core and threads. Use the separate
[alternating graph runs](../data/vrx-12.4/paired/) for attribution.
These put both binaries next to each other on each trial, then reverse
both workload and build order. The original control against its unchanged
repeat gives a second measure of variation. Explicit passes bypass graph
analysis. Both graph variants use the same one-group fixture. Plan setup
is charged once outside steady timing. Frame compilation still checks
bindings. `validation_ns` times independent submission validation.

### Permanent workloads

All 570 [control](../data/vrx-12.4/before/) and
[candidate](../data/vrx-12.4/after/) rows matched the trial keys, draw
counts, T1, T2, compiler peak, transfers and placement classifications.
The same fields match [9.6](../data/vrx-9/integrated/graphs/). Entries
below are median candidate / control device FPS ratios by trial key and
order. The last column uses host FPS against 9.6 on the VRX paths.

| Workload | Matched / timed | VRX SDL | VRX Vulkan | Direct SDL | Direct Vulkan | bgfx | Host vs 9.6 SDL / Vulkan |
|---|---:|---:|---:|---:|---:|---:|---:|
| Recording paths | 226 / 226 | 1.009 | 1.011 | — | — | 1.011 | 1.001 / 1.003 |
| Core | 142 / 142 | 1.011 | 1.002 | 1.016 | 1.004 | 1.004 | 1.000 / 1.001 |
| Threads | 80 / 88 | 1.012 | 1.009 | — | — | 1.009 | 1.017 / 1.003 |
| Scale | 112 / 114 | 1.011 | 1.011 | 0.997 | 1.013 | 0.998 | 0.993 / 1.001 |

Eight threaded bgfx rows have different vertex binding counts. Concurrent
[encoders](../../benchmarks/external/bgfx.c) interleave opaque asteroid
spans. The [binding check](../../benchmarks/external/integrated.py) bounds
the count per frame. Exclude these from matched ratios, along with two
bgfx 1M repeated rows with changed upload placement. The bgfx draw limit
also excludes 100k and 1M unique and 1M mixed from timed rows in both
builds. At 1M unique, VRX SDL averaged 1.43 → 1.44 completed FPS and
native Vulkan 6.19 → 6.36. Core, threading and scaling use explicit
passes. Their small median movements also occurred on paths that share
no graph code.

### Paired graph runs

Each row has 17 workloads in two orders. The table gives medians of
the 34 paired ratios, computed within the same order. API and variant
are never mixed. The [paired controls](../data/vrx-12.4/paired/before/)
and [candidate](../data/vrx-12.4/paired/after/) also include 22 sequential
bgfx rows.

| API and path | Compile | Validate | Process CPU | GPU | Device FPS | Host FPS | Drained P50 / P95 / P99 |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDL explicit | 1.003 | 1.005 | 1.004 | 0.999 | 0.997 | 0.996 | 1.004 / 1.006 / 1.002 |
| SDL fresh | 1.003 | 1.004 | 0.997 | 1.000 | 1.003 | 1.002 | 0.999 / 1.011 / 1.011 |
| SDL plan | 0.999 | 1.002 | 0.993 | 1.002 | 1.007 | 1.007 | 0.998 / 1.001 / 1.032 |
| Vulkan explicit | 0.998 | 0.998 | 1.001 | 1.000 | 0.999 | 0.999 | 1.008 / 1.025 / 1.014 |
| Vulkan fresh | 0.999 | 1.002 | 1.000 | 0.997 | 1.000 | 1.000 | 1.002 / 1.006 / 1.000 |
| Vulkan plan | 0.999 | 1.001 | 1.001 | 1.000 | 0.998 | 0.998 | 1.001 / 1.008 / 0.997 |

For the same binary in the first control and paired control, the median
absolute percentage change within an API and path ranged from 0.74–1.39%
for compilation, 0.99–1.52% for validation, 1.32–2.20% for process CPU,
0.36–0.98% for GPU, 1.33–2.26% for device FPS and 3.91–9.43% and
8.43–17.06% for drained P95 and P99. The central shifts are smaller.
Individual cases still require repeats. Across the plan rows, median
cold definition time changed from 19.0 to 18.8 µs on SDL and 25.6 to
27.1 µs on Vulkan. Each process supplies one such measurement.

For 10k unique resident inputs, each entry gives control / candidate
across the two orders. Stage entries are means of the process medians
in µs. Process CPU is µs per completed frame. GPU time is µs. Both
VRX graph paths have the same T2 digest per frame. The explicit pass
has a different begin command. Sequential bgfx uses its own commands.

| Path | Record | Compile | Validate | Process CPU | GPU | Device FPS | Drained P99 µs |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDL explicit | 137 / 133 | 300 / 301 | 258 / 259 | 1,786 / 1,849 | 214 / 214 | 560 / 541 | 2,173 / 2,087 |
| SDL fresh | 225 / 226 | 947 / 946 | 265 / 264 | 2,607 / 2,549 | 214 / 213 | 384 / 393 | 2,870 / 2,840 |
| SDL plan | 229 / 231 | 877 / 877 | 267 / 267 | 2,503 / 2,552 | 214 / 214 | 400 / 391 | 3,087 / 3,522 |
| Vulkan explicit | 139 / 137 | 299 / 297 | 275 / 257 | 1,438 / 1,409 | 202 / 201 | 695 / 711 | 2,087 / 1,814 |
| Vulkan fresh | 232 / 230 | 959 / 956 | 266 / 264 | 2,167 / 2,179 | 201 / 201 | 462 / 459 | 3,021 / 2,762 |
| Vulkan plan | 231 / 234 | 893 / 882 | 269 / 272 | 2,107 / 2,127 | 201 / 202 | 474 / 470 | 2,546 / 2,504 |
| bgfx | 246 / 254 | — | — | 1,381 / 1,391 | 190 / 190 | 724 / 720 | 1,780 / 1,769 |

Producer grouping changes the input work. With 10k materials and 256
draws, resident SDL explicit / fresh / plan averaged 2,198 / 813 / 904
FPS and Vulkan 2,440 / 850 / 928. Giving the producer bins ahead of time
yielded 4,328 / 3,653 / 3,866 and 5,185 / 4,480 / 4,641. Sequential
bgfx used resident groups at 4,156. These are existing external controls.
No new producer policy was tested.

### Investigating individual shifts

Screen same-key ratios in both orders of the first matrices and both
orders of the back-to-back graph matrix. Select a VRX case if both
orders lose over 5% on either FPS measure or add over 5% to compilation,
validation, process CPU, GPU time, drained median or cold definition
time. Use 10% for P95 and P99. These thresholds select experiments.
They do not define equivalence. The [screen results](../data/vrx-12.4/checks/selected.txt)
preserve every triggering field. The [24 graph cases](../data/vrx-12.4/trials-graphs.txt)
include explicit core workloads with identical trial keys. Also repeat
[two thread cases](../data/vrx-12.4/trials-threads.txt) and
[one scale case](../data/vrx-12.4/trials-scale.txt). Retain strict image
probes, worker count and competing simulation. Each recheck adds four
alternating pairs.

All 108 recheck pairs matched physical work, placement, image probes and
T2 digests. No selected field crossed its screening threshold in all
four repeats. The two original orders and median and range of the new
paired ratios follow. Time ratios above one and FPS ratios below one are
slower.

| Recheck | Original pair | Four new pairs, median (range) |
|---|---:|---:|
| [50k automatic asteroids, Vulkan explicit](../data/vrx-12.4/check-graphs/), device FPS | 0.909 / 0.923 | 1.037 (0.899–1.099) |
| 50k resident asteroids, Vulkan plan compile | 1.104 / 1.159 | 1.018 (0.993–1.027) |
| 50k binned asteroids, SDL fresh compile | 1.228 / 1.192 | 0.973 (0.956–1.151) |
| Same, validation | 1.245 / 1.236 | 0.989 (0.973–1.215) |
| Same, device FPS | 0.924 / 0.931 | 0.988 (0.970–1.128) |
| [50k unique, SDL with one worker](../data/vrx-12.4/check-threads/), GPU time | 1.067 / 1.054 | 1.019 (0.985–1.035) |
| 50k asteroids, SDL with four workers and simulation, validation | 1.375 / 1.058 | 0.993 (0.974–1.048) |
| [1k mixed, native Vulkan](../data/vrx-12.4/check-scale/), drained P99 | 1.540 / 1.662 | 0.897 (0.634–1.255) |

The [plan path](../../vendor/vrx/src/rendering/compiler/lower.c) selects a stored
schedule at frame time. The shared traversal runs when building a
definition or fresh schedule. It does not execute during validation,
GPU execution or an explicit frame. The first large shifts affected
several of those stages together, including validation on explicit
frames. The commands and work were unchanged. In the linked [control](../data/vrx-12.4/checks/old-symbols.txt)
and [candidate](../data/vrx-12.4/checks/new-symbols.txt) binaries, `vrx_schedule_graph`, `vrx_instantiate` and `vrx_validate_commands`
all moved by 128 bytes with unchanged function sizes. Code placement
and host variability remain possible influences. The data do not isolate
either as a cause.

Two smaller changes warranted [additional pairs](../data/vrx-12.4/confirm.txt).
The 10k repeated resident explicit Vulkan P95 rose in six consecutive
back-to-back pairs. The 50k binned SDL plan P50 rose in all eight
comparisons, even though its compilation and validation shifts reversed.
For the same workloads in four more alternating pairs, compare the
[control against itself](../data/vrx-12.4/confirm-old/) to the
[actual change](../data/vrx-12.4/confirm-new/).

| Drained latency | Control / control median (range) | Shared / control median (range) |
|---|---:|---:|
| Vulkan explicit P95 | 1.022 (0.935–1.148) | 0.944 (0.773–0.993) |
| SDL plan P50 | 1.062 (1.001–1.084) | 0.994 (0.921–1.037) |

The control alone reproduced the SDL latency increase. The Vulkan tail
moved in the opposite direction throughout the last series. Keep the
individual samples, including the slow runs. These results do not
establish a steady renderer penalty or a speedup.

## Verification

The [check logs](../data/vrx-12.4/checks/) accompany the raw samples.
The [work export](../../vendor/vrx/WORK.md#build-and-test) passed
strict C11 with GCC and Clang 19 and with its isolated Bake archive.
A separate clean tree containing only the two packages' sources, headers
and Bake projects built both static libraries with `bake --local-env rebuild -r`.
Neither included the oracle. VRX exported no work symbols. The compiler,
graph, plan and bounded replay tests passed address, undefined behavior
and leak sanitizers.

From the repository root run `bake rebuild`, `bake rebuild -r`,
`bake rebuild benchmarks/flecs` and `bake run benchmarks/flecs -- check`.
Run `bash examples/smoke.sh`, `bash vendor/vrx/tests/run.sh --gpu`,
`bash vendor/vrx/tests/run.sh --placement`, `bash vendor/vrx/tests/run.sh --equivalence`
and `bash benchmarks/run.sh --gpu`. Repeat placement with the Radeon ICD.
The [static checks](../data/vrx-12.4/checks/static3.log.gz) included
formatting, strict Python types, sample tests, Doxygen and independent
public header compilation. Doxygen initially could not resolve two
references outside the package. Linking the relevant sections fixed
both. All 13 [architecture diagrams](../data/vrx-12.4/checks/diagrams.log.gz)
rendered with Mermaid.

## Reproduction

Run from the root of the integration tree with full history on x86-64
Linux. The measurement host used a Ryzen 7 7800X3D, Linux 7.3.0-23,
GCC 15.3, SDL 3.5.0, Vulkan headers 1.4.357 and a GeForce RTX 5080
with driver 620.85.02. SDL GPU used Vulkan. Set absolute `BGFX_DIR` and
`FLECS_DIR` as in the [dependency instructions](../../benchmarks/external/README.md).
bgfx was `480b3045`. The Flecs distribution matched the pinned
`fa655471` SHA-256. The external binaries use `-O3` and identical
measurement layers. Compare the [old](../data/vrx-12.4/checks/old.sha256)
and [new](../data/vrx-12.4/checks/new.sha256) build manifests. The CPU
runner now includes 12 rounds and the isolated range trial. The first
four interleaved rounds reproduce the initial protocol. Use the same
source, compiler and affinity for both arms. Run one timed process at
a time.

```bash
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
o=$(mktemp -d)
mkdir "$o"/{base,before,after}
git archive 3584321 vendor benchmarks support |
    tar -xf - -C "$o/base"
(cd "$o/base" && bash benchmarks/external/build.sh "$o/old" --vulkan --controls)
bash benchmarks/vrx/cpu/specialization.sh "$o/cpu"
bash benchmarks/vrx/cpu/specialization.sh "$o/profile" --profile
bash benchmarks/external/build.sh "$o/new" --vulkan --controls
for side in before after; do
    build=old
    if [[ $side == after ]]; then build=new; fi
    for group in graphs core threads scale; do
        python3 -B benchmarks/external/integrated.py "$group" "$o/$side/$group" "$o/$build"
    done
done
python3 -B benchmarks/external/paired_graphs.py "$o/paired" "$o/old" "$o/new"
bash benchmarks/vrx/gpu/graph/current.sh "$o/before/audit" "$o/base/vendor/vrx"
bash benchmarks/vrx/gpu/graph/current.sh "$o/after/audit"
diff -qr "$o/before/audit" "$o/after/audit"
for group in graphs threads scale; do
    python3 -B benchmarks/external/paired_graphs.py "$o/check-$group" "$o/old" "$o/new" \
        --group "$group" --recheck "docs/data/vrx-12.4/trials-$group.txt"
done
for arm in old new; do
    python3 -B benchmarks/external/paired_graphs.py "$o/confirm-$arm" "$o/old" "$o/$arm" \
        --recheck docs/data/vrx-12.4/confirm.txt
done
```

Replay the saved series with Python alone. The [comparison](../../benchmarks/external/specialization.py)
checks keys and physical work, then reports medians of per-run ratios.
Use the same command with the first control and paired control directories
to measure unchanged builds.

```bash
d=docs/data/vrx-12.4
for group in graphs core threads scale; do
    python3 -B benchmarks/external/specialization.py "$group" "$d/before/$group" "$d/after/$group" --replay
done
python3 -B benchmarks/external/specialization.py graphs "$d/paired/before" "$d/paired/after" --replay
for group in graphs threads scale; do
    python3 -B benchmarks/external/specialization.py "$group" "$d/check-$group/before" "$d/check-$group/after" \
        --replay --recheck "$d/trials-$group.txt"
done
for arm in old new; do
    python3 -B benchmarks/external/specialization.py graphs "$d/confirm-$arm/before" "$d/confirm-$arm/after" \
        --replay --recheck "$d/confirm.txt"
done
```
