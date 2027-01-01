# Whole-frame recording choice

14.2 on `work-model`, verified 2026-12-31 from `cba5df1`.
[Command checks](../work-equivalence.md#whole-frame-recording-choice) ·
[Reproduction](../../benchmarks/external/README.md#whole-frame-recording-choice) ·
[Samples](../data/vrx-14.2/) · [All paired ranges](../data/vrx-14.2/checks/analysis.log.gz)

**Keep ordinary packets in production and hold the wider comparison.**
The frame owns the choice and the per-plan implementation recovered
ordinary plan compilation. At fixed physical work, runs reduced preparation
through compilation in all 72 eligible pairs. Fresh Vulkan asteroid bins
still compiled more slowly in eight of eight rotated release pairs.
The [placement follow-up](#isolate-code-placement) matched ordinary
function entries but could not attribute the loss. Adoption stays deferred.

## Frame contract

In [14.1](compact-recording.md) callers could mix producers or pair
a recording with the wrong compiler. The [private candidate](../../vendor/vrx/tests/compact/)
fixes both decisions when the frame claims the mapped generation.
[`vrx_begin_recording`](../../vendor/vrx/tests/compact/runs.h) takes the
format and an explicit pass description or graph target with an optional
plan. The frame stores the live generation in the selected draw slot
and zero in the other. Typed entry points use a constant slot in their
existing generation comparison. An incompatible draw fails before
pinning, logging or reserving any space. Non-draw operations continue to
use the frame generation. Begin and compile bracket the worker interval.

Only one compiler entry point is needed. It derives the format from the
recording, including on sealed retries. Run frames require optimized
serial compilation. Choosing a different format requires a new generation.
The [private build](../../vendor/vrx/tests/compact/build.sh) applies a
[source patch](../../vendor/vrx/tests/compact/compiler.patch) in a temporary
tree. Production sources, installed headers, packet layout, batching,
submission validation and replay remain unchanged. The ordinary draw
loops have no optional member traversal. Gather and packet checks
specialize on a constant inside each loop. The enclosing routines and
code addresses can still change.

Runs reserve a direct indexed header and all members together. After
resolution, [member checks](../../vendor/vrx/tests/compact/runs.c) cover
the tail length, owner, stride, selection ranges and sequence, before
culling. Each member has an exact graph read, a frozen selection and its
original logical ID. Overlap and gaps survive. The dense generated records
come from a separate pass over the members. A physical split continues the
current local ID. A new member restarts it. Stable material distribution
requires a complete dense permutation with stable ties in an uncut,
zero-depth opaque or unordered interval. The tests retain strict order,
effect, capacity and undeclared-read failures.

## Measurement boundaries

Ryzen 7 7800X3D, Linux 7.3.0-27, GCC 15.3 `-O3 -DNDEBUG`, SDL 3.5.0
on X11, Vulkan 1.4.357, RTX 5080 driver 620.85.02. Offscreen with affinity
to CPUs 0–7. Clocks and desktop load uncontrolled. Before implementation,
[verified the manifest](../data/vrx-14.2/checks/before.log.gz), ran the
[compiler](../data/vrx-14.2/checks/before-equivalence.log.gz) and
[Vulkan](../data/vrx-14.2/checks/before-vulkan-commands.log.gz) checks,
and captured [five ordinary controls at cc82332 and eight ID controls at cba5df1](../data/vrx-14.2/controls/).
These single observations verify inputs. The paired repeats below measure cost.

Each process discards one cold and four warm frames. Measure 101 continuous
frames, then 101 individually drained frames. Host rate includes final
drain, device rate uses completion intervals, process CPU includes all
threads and GPU time covers transfers and rendering. Drained latency in
the ordinary controls starts at begin. The ID comparisons add preparation.
P95 and P99 are samples 96 and 100 in sorted order. Exclude setup,
initial scratch allocation and plan construction. Times are µs and use
the median of four process statistics. Ratios are medians of four
within-repeat ratios. Independent medians need not divide or add exactly.
With four repeats and one machine, isolated extremes warrant a repeat
and cannot establish equivalence.

## Ordinary packets against cc82332

[Normal](../data/vrx-14.2/gate-normal/) · [Rotated](../data/vrx-14.2/gate-rotated/) ·
[Normal stages](../data/vrx-14.2/stages-normal/) · [Rotated stages](../data/vrx-14.2/stages-rotated/) ·
[Builds and symbols](../data/vrx-14.2/checks/pair.log.gz)

The [paired build](../../benchmarks/external/compact.sh) uses the pinned
ordinary harness. Only the candidate replaces its timed begin call with
the new entry point selecting packets. Build base then candidate for
repeats 1–2 and candidate then base for 3–4. Rebuilds match byte for
byte. The normal base also matches the [original manifest](../data/vrx-9b2/checks/old.sha256).
Rotate the first seven renderer objects to the end for the second
layout. For each of the [five disputed inputs](grouping-review.md#disabled-regression)
interleave four candidate/base pairs with four identical base/base pairs.
Reverse case and arm order on even repeats. Run the identical pair first
on repeats two and three. Repeat both layouts with extra stage reporting.
Each series has 80 timed processes plus untimed reference probes. Check
images, bindings, placement, transfers, T1, T2, calls and peak working bytes.

**Rejected per-group choice.** Selecting a specialized permission walk
once per render group enlarged `vrx_instantiate` from 0x1193 to 0x150d
bytes. Ordinary plan compilation rose in 20/24 release pairs (self 8/24).
Vulkan materials rose in all eight. Diagnostic partitioning, including
plan instantiation, rose in 23/24 pairs. Its six paired medians were
1.0220–1.0433 against 0.9946–1.0109 for self. Host rate fell in 12/24
release pairs. Even though compact inputs kept their gains, a stage
regression this consistent disqualifies the implementation.
[First build](../data/vrx-14.2/shared/checks/pair.log.gz) ·
[Raw series](../data/vrx-14.2/shared/) ·
[Paired ranges](../data/vrx-14.2/shared/checks/analysis.log.gz) ·
[Source delta](../data/vrx-14.2/shared/per-group.patch.gz)

**Per-plan choice.** Move dispatch outside plan instantiation.
[Compile the same source twice](../../vendor/vrx/tests/compact/run_plan.c)
with only indexed permission checks specialized. This keeps one definition
of plan semantics and duplicates some machine code. In both build orders
the ordinary planner object matches `cc82332` byte for byte. The release
text increase is 15,488 / 15,552 B for normal / rotated, versus
10,632 / 10,696 B per group and 37,888 B for the unused compiler in
[14.1](compact-recording.md#ordinary-paths-against-cc82332).
These builds also move other functions. A change in one branch alone
cannot be identified as the cause.

The following entries give normal / rotated ratios. Lower time and
higher completion rate are better. The repeated case uses automatic
placement, materials use resident geometry and the fresh asteroid
control uses producer bins.

| Ordinary input | Compile | Self compile | Host rate | Self host rate |
|---|---:|---:|---:|---:|
| SDL repeated, plan | 0.9990 / 1.0000 | 1.0033 / 1.0009 | 0.9580 / 1.0166 | 1.0052 / 1.0075 |
| SDL materials, plan | 1.0034 / 0.9926 | 1.0051 / 0.9913 | 0.9966 / 1.0008 | 0.9788 / 1.0166 |
| Vulkan materials, plan | 1.0029 / 0.9975 | 1.0064 / 0.9955 | 1.0284 / 1.0026 | 1.0280 / 0.9903 |
| Vulkan materials, fresh | 1.0163 / 0.9933 | 0.9856 / 1.0049 | 1.0149 / 0.9924 | 0.9843 / 0.9834 |
| Vulkan bins, fresh | 0.9909 / 1.0524 | 1.0261 / 0.9816 | 1.0044 / 1.0067 | 1.0005 / 1.0011 |

Release plan compilation rose in 12/24 pairs versus 14/24 for self.
All six candidate medians (0.9926–1.0034) lie inside the overall range
of self medians (0.9913–1.0064). Host rate fell in 10/24 pairs and
device ratios ranged from 0.9581 to 1.0286. Plan GPU ratios were
0.9963–1.0041. Plan recording rose in 6/24 pairs, with all six medians
below one. Begin includes backend mapping, descriptor choice and claiming
the generation. The six baseline plan medians were 0.53–1.52 µs and the
candidate took 0.51–1.59 µs. Begin ratios of 0.9201–1.0142 overlap
0.9768–1.0781 for self. These clocks cannot isolate a single branch.

| Diagnostic input | Resolve and join | Self resolve | Partition | Self partition |
|---|---:|---:|---:|---:|
| SDL repeated, plan | 1.0349 / 1.0158 | 0.9944 / 1.0002 | 0.9949 / 0.9974 | 0.9983 / 1.0020 |
| SDL materials, plan | 1.0082 / 1.0278 | 0.9888 / 0.9847 | 0.9917 / 1.0070 | 0.9990 / 0.9830 |
| Vulkan materials, plan | 0.9722 / 0.9861 | 0.9987 / 1.0032 | 0.9966 / 0.9953 | 0.9993 / 1.0012 |
| Vulkan materials, fresh | 0.9986 / 1.0072 | 1.0005 / 0.9924 | 1.0044 / 1.0085 | 0.9949 / 0.9975 |
| Vulkan bins, fresh | 0.9864 / 0.9829 | 1.0296 / 0.9887 | 0.9767 / 0.9707 | 1.0225 / 0.9557 |

Diagnostic plan partitioning rose in 10/24 pairs, identical to the
self count. Allocation including freezing selections had six medians
of 0.9810–1.0118. Gather ran at 0.9320–0.9855 and packet checks at
0.9635–1.0222. Compilation rose in 12/24 diagnostics. Resolve and
join rose in 14/16 SDL plan pairs (self 8/16) and only 1/8 Vulkan
plan pairs. The two SDL plan cases use the same CPU code as the Vulkan
material plan. Pooling them would hide the difference.

### Targeted repeats

The SDL repeated release case had a 0.9580 normal host ratio, a range
of 0.8951–1.0036 against self 0.9596–1.0293, and higher P99 in 7/8
pairs across layouts. Fresh Vulkan bins in the rotated release build
had four compilation and four validation increases. The validation
median of 1.1011 exceeded the self range of 0.9672–1.0458. In the
rotated diagnostic build it was 0.9703. Repeat only these two release
cases and the two SDL resolution diagnostics, preserving executables,
probes, affinity, alternating orders and interleaved identical controls.
Keep the repeats separate because the cases were selected after inspection.
[Release normal](../data/vrx-14.2/confirm-normal/) ·
[Release rotated](../data/vrx-14.2/confirm-rotated/) ·
[Stages normal](../data/vrx-14.2/resolve-normal/) ·
[Stages rotated](../data/vrx-14.2/resolve-rotated/)

| Repeated input and metric | Normal / rotated | Identical normal / rotated |
|---|---:|---:|
| SDL repeated host rate | 1.0135 / 0.9821 | 0.9965 / 1.0066 |
| SDL repeated drained P99 | 0.8133 / 1.2029 | 0.9413 / 1.3223 |
| Vulkan bins host rate | 1.0049 / 0.9895 | 1.0054 / 1.0019 |
| Vulkan bins compile | 0.9311 / 1.0221 | 0.9712 / 0.9998 |
| Vulkan bins validation | 1.0085 / 0.9758 | 0.9986 / 0.9987 |
| SDL repeated resolve | 0.9921 / 0.9899 | 0.9995 / 1.0094 |
| SDL materials resolve | 1.0103 / 0.9978 | 0.9637 / 0.9832 |

The earlier drop in SDL repeated host rate reversed in normal layout.
Its rotated P99 increase was smaller than the self increase. SDL
resolution rose in 9/16 pairs on repeat versus 7/16 self. The Vulkan
validation spike also reversed in the affected layout. Across both
diagnostic series the four SDL resolve medians still favor the base
by 0.7–1.6%, with overlapping ranges and a 150 µs outlier. Retain the
SDL plans as controls.

**One release comparison still fails to demonstrate recovery.** In
the rotated layout, fresh Vulkan bins compiled slower in all eight
pairs across the two series, against four increases for self. Each
candidate ratio exceeded its corresponding self ratio. Across those
eight pairs the median increase was 4.83 µs (median ratio 1.0347,
self 0.9998). The largest increase was 51.95 µs. Even excluding that
sample leaves seven increases. In the first series every increase
exceeded the largest self increase. The second median lies within
its self range of 0.9513–1.0524. The normal layout rose only 3/8 times.
Rotated diagnostics gave 0.9658, and release host rate switched from
1.0067 to 0.9895. This is a repeatable result for one binary layout.
It does not demonstrate a general cost per ordinary packet or a
repeatable completed-frame loss.

## Fixed physical work

[Audits and frames](../data/vrx-14.2/choice/ids.log.gz) ·
[192 process summaries](../data/vrx-14.2/choice/summary.csv.gz) ·
[Renderer build and sizes](../data/vrx-14.2/checks/split-build.log.gz)

The ID-observing build uses the same candidate renderer sources. Each
method selects the format inside the timed begin interval. Use serial
compilation, resident geometry, one pass, one render group on plans and
one instance per input. Alternate the order of the 48 processes four
times. Compare only within the same order, scene, backend, path, worker
count and device limit. Each untimed [audit](../../benchmarks/external/grouping.c)
checks matrices, selections, generated addresses, sequence and local IDs,
injects three corruptions and compares storage readback. Match T2 digest
and bytes across producers and backends within a path. Check color
against strict SDL on grid frames 1 and 4 and asteroid frames 1, 49, 50,
99, 100, 106 and 207. Audit all 207 asteroid shapes through wrap. Time
with native draw counters off.

Rows show **ordinary → runs**. Recording includes selection construction,
count and scatter, dispatch, join, merge and encoder calls. Front end
adds preparation, begin, packing and compilation. Four workers use
explicit recording. All other producers run inline. VK means native
Vulkan. The 10k sorted and hashed material cases keep 256 physical draws.
50k live asteroids keep 1,000–1,001. Unique geometry and strict UI keep
10k. One material with a limit of 64 keeps 157.

| Input | API | Record | Compile | Front end | Process CPU/frame | Drained P99 |
|---|---|---:|---:|---:|---:|---:|
| Sorted, explicit | SDL | 143 → 18 | 99 → 37 | 338 → 150 | 448 → 259 | 759 → 488 |
| Sorted, explicit | VK | 137 → 19 | 98 → 38 | 335 → 151 | 402 → 216 | 665 → 382 |
| Sorted, plan | SDL | 223 → 20 | 666 → 125 | 993 → 246 | 1,121 → 351 | 1,590 → 570 |
| Sorted, plan | VK | 226 → 21 | 666 → 127 | 998 → 247 | 1,089 → 308 | 1,516 → 589 |
| Sorted, four workers | SDL | 55 → 39 | 108 → 37 | 268 → 173 | 515 → 297 | 669 → 528 |
| Sorted, four workers | VK | 54 → 38 | 109 → 37 | 268 → 172 | 475 → 250 | 565 → 437 |
| Asteroids, explicit | SDL | 744 → 109 | 795 → 222 | 3,230 → 1,842 | 3,483 → 2,108 | 4,103 → 2,573 |
| Asteroids, explicit | VK | 737 → 108 | 805 → 223 | 3,239 → 1,828 | 3,470 → 2,066 | 4,380 → 2,487 |
| Asteroids, plan | SDL | 1,084 → 128 | 3,642 → 703 | 6,451 → 2,429 | 6,764 → 2,699 | 7,708 → 3,411 |
| Asteroids, plan | VK | 1,113 → 128 | 3,658 → 699 | 6,498 → 2,414 | 6,807 → 2,661 | 8,052 → 3,228 |
| Asteroids, four workers | SDL | 232 → 163 | 977 → 215 | 2,796 → 1,848 | 3,697 → 2,164 | 3,851 → 2,637 |
| Asteroids, four workers | VK | 233 → 164 | 955 → 223 | 2,783 → 1,897 | 3,677 → 2,161 | 3,645 → 2,785 |
| Unique, explicit | SDL | 138 → 170 | 301 → 368 | 541 → 640 | 1,850 → 1,922 | 2,363 → 2,478 |
| Unique, explicit | VK | 142 → 172 | 301 → 367 | 542 → 643 | 1,428 → 1,523 | 2,077 → 2,320 |
| Strict UI, explicit | SDL | 141 → 174 | 265 → 335 | 765 → 864 | 1,886 → 2,026 | 2,453 → 2,850 |
| Strict UI, explicit | VK | 142 → 172 | 266 → 336 | 763 → 868 | 1,557 → 1,674 | 2,372 → 2,171 |
| Hashed, explicit | SDL | 136 → 34 | 113 → 43 | 351 → 174 | 458 → 280 | 728 → 618 |
| Hashed, explicit | VK | 139 → 34 | 113 → 43 | 351 → 171 | 416 → 235 | 669 → 432 |
| Hashed, plan | SDL | 222 → 36 | 678 → 138 | 1,003 → 273 | 1,122 → 380 | 1,424 → 558 |
| Hashed, plan | VK | 227 → 36 | 685 → 140 | 1,016 → 270 | 1,095 → 335 | 1,317 → 530 |
| Split, explicit | SDL | 142 → 14 | 92 → 31 | 329 → 138 | 376 → 186 | 607 → 394 |
| Split, explicit | VK | 142 → 14 | 93 → 30 | 330 → 136 | 379 → 179 | 800 → 361 |

For these material, asteroid and split workloads, recording, compilation,
front end and total process CPU each fell in **72/72** pairs. Across
workloads the paired median front end ratios were 0.2490–0.6833 with
begin included (0.47–2.01 µs across both arms). The rejected per-group
build also won all 72 front end pairs, ratios 0.2406–0.6741. Gains on
eligible inputs alone cannot justify changing the ordinary path.

**Negative controls.** Forcing runs on unique geometry and strict UI
raised front end time in 16/16 pairs by 13–19% across the four medians.
There is no header sharing. With the same compact members and ranks,
forcing singleton headers on sorted and hashed explicit materials raised
front end time versus packets in 16/16 pairs by 26–49%. Singleton
recording took 164 / 171 µs on sorted inputs and 238 / 243 µs on hashed
inputs (SDL / VK). The [producer](../../benchmarks/external/compact.c)
shared headers in 18 / 19 and 34 / 34 µs respectively, including 7.4 /
7.5 µs counting and 12.8 / 12.6 µs scattering for the hashed case.

**Selection and merge.** Constructing consecutive members inline took
4.4 / 4.5 µs on materials and 23.2 / 23.1 µs on asteroids. Four workers
produce interleaved lists. Dispatch through join took 12.7 / 11.6 µs
and 18.8 / 19.2 µs respectively. The coordinator restored and checked
every rank in another 12.1 and 59.9 µs. The ordinary four-worker controls
record directly. Compact recording won each matched comparison but
was faster inline. Allocation including the independent selection freeze
fell from 14.6 / 14.3 to 9.1 / 9.4 µs for explicit sorted materials and
from 89.3 / 89.2 to 53.3 / 52.8 µs for explicit asteroids. Gather now
includes member checks. Neither the allocation timer nor begin isolates
the cost of an individual operation.

### Instance generation and submission validation

Generation increased in **72/72** material, asteroid and split pairs.
The 14.1 [inline validation increase](compact-recording.md#fixed-physical-work)
repeated on asteroid plans in all eight pairs. It was much smaller
for explicit inline recording and reversed in all eight worker pairs.
The last column reports the paired validation ratio, range and number
of increases in four repeats.

| Input | API | Generation | Validation | Median [min, max] and increases |
|---|---|---:|---:|---:|
| Sorted, explicit | SDL | 10.4 → 13.6 | 24.0 → 23.8 | 0.9871 [0.9826, 1.0005] 1/4 |
| Sorted, explicit | VK | 10.1 → 14.1 | 23.9 → 24.0 | 1.0038 [0.9962, 1.0264] 2/4 |
| Asteroids, explicit | SDL | 60.1 → 79.2 | 117.1 → 121.2 | 1.0301 [0.9937, 1.1661] 3/4 |
| Asteroids, explicit | VK | 60.9 → 79.4 | 117.0 → 119.9 | 1.0223 [0.9999, 1.0488] 3/4 |
| Asteroids, plan | SDL | 56.8 → 80.1 | 119.2 → 142.6 | 1.1971 [1.0658, 1.2088] 4/4 |
| Asteroids, plan | VK | 56.9 → 80.5 | 119.1 → 139.0 | 1.1592 [1.0729, 1.2016] 4/4 |
| Asteroids, four workers | SDL | 70.7 → 75.1 | 140.2 → 114.8 | 0.8203 [0.8139, 0.8376] 0/4 |
| Asteroids, four workers | VK | 69.6 → 78.4 | 140.8 → 117.2 | 0.8282 [0.8040, 0.8937] 0/4 |
| Split, explicit | SDL | 10.4 → 13.3 | 20.5 → 20.7 | 1.0001 [0.9583, 1.0450] 2/4 |
| Split, explicit | VK | 10.2 → 13.2 | 20.8 → 20.7 | 0.9973 [0.9582, 1.0294] 2/4 |

GPU medians on the 256-material inputs were 42.45–43.47 µs. Asteroid
GPU time increased in 22/24 pairs. The largest median ratio was 1.0581
for Vulkan plans (170.0 → 179.9 µs). The earlier per-group series gave
1.0145 on that case. Commands, sequence, selected addresses, transfers
and backend code match. These measurements do not separate cache
effects, clocks and the rate of CPU submission. Retain the GPU intervals
alongside the validation cost in any further comparison.

### Split tails

The single run of 10,000 members still needs 157 tables and calls.
Drained P95 fell in all eight split pairs. SDL went from 557 to 336 µs
and Vulkan from 545 to 283 µs. P99 paired ratios were 0.6132
[0.5242, 1.8877] and 0.4810 [0.2648, 0.5612] respectively. The first
SDL pair went from 598 to 1,128 µs. The other seven improved. Across
all 72 positive pairs P95 fell every time and P99 rose five times.
The short drains do not establish a bound on rare stalls.

## Memory

A [recording](../data/vrx-14.2/checks/split-build.log.gz) grows from
704 to 720 B for the two generation slots. Worker, workspace, joined
graph, selection and packet sizes stay fixed. The following medians in
bytes apply to both backends. Peak is the renderer's working estimate.
Retained counts selected array capacities, worker arenas, graph and
compiler storage, command lists, frozen selections and producer scratch.
The scratch column is included in retained. Neither estimate measures
process RSS or includes the fixed 16 B frame increase.

| Case | Headers | T1 | Peak working | Retained | Scratch |
|---|---:|---:|---:|---:|---:|
| Sorted, explicit | 10,000 → 256 | 800,000 → 143,488 | 2,100,788 → 1,132,468 | 1,621,836 → 1,430,028 | 0 → 120,000 |
| Sorted, plan | 10,000 → 256 | 800,000 → 143,488 | 3,421,400 → 1,283,800 | 6,106,480 → 5,914,672 | 0 → 120,000 |
| Sorted, four workers | 10,000 → 256 | 800,000 → 143,488 | 2,100,788 → 1,132,468 | 1,621,836 → 1,550,028 | 0 → 240,000 |
| Asteroids, explicit | 50,000 → 2,000 | 4,000,000 → 780,000 | 10,504,500 → 5,748,500 | 8,151,884 → 7,215,884 | 0 → 600,000 |
| Asteroids, plan | 50,000 → 2,000 | 4,000,000 → 780,000 | 16,566,408 → 6,050,408 | 29,272,984 → 28,336,984 | 0 → 600,000 |
| Asteroids, four workers | 50,000 → 2,000 | 4,000,000 → 780,000 | 10,504,500 → 5,748,500 | 8,151,884 → 7,815,884 | 0 → 1,200,000 |
| Unique, explicit | 10,000 → 10,000 | 800,000 → 1,040,000 | 3,120,284 → 3,360,284 | 2,976,588 → 3,096,588 | 0 → 120,000 |
| Strict UI, explicit | 10,000 → 10,000 | 800,000 → 1,040,000 | 2,880,308 → 3,120,308 | 2,452,300 → 2,572,300 | 0 → 120,000 |
| Hashed, explicit | 10,000 → 256 | 800,000 → 143,144 | 2,100,788 → 1,132,124 | 1,621,836 → 1,432,076 | 0 → 122,048 |
| Hashed, plan | 10,000 → 256 | 800,000 → 143,144 | 3,421,400 → 1,283,456 | 6,106,480 → 5,916,720 | 0 → 122,048 |
| Split, explicit | 10,000 → 1 | 800,000 → 120,088 | 2,089,124 → 1,089,244 | 1,609,548 → 1,409,580 | 0 → 120,000 |

For n members in g headers, T1 is 88g + 12n bytes plus four bytes
per odd-length run. Each input keeps one 16 B selection and each instance
one 16 B generated record, 160,000 B each at 10k or 800,000 B each at
50k. There is one matrix request plus one request per physical draw.
Four workers require a second member list for merging. The hashed
permutation proof adds 1,250 transient bytes inside compile time and
outside both memory counters. T1 savings do not shrink reserved arenas.

## Decision and limits

The [historical plan regression](grouping-review.md#disabled-regression)
is no longer the blocker. Keep the generation contract and per-plan
specialization private. The [fresh binned result](#targeted-repeats)
survived both build orders and a repeat in the affected layout. This
justifies holding the [wider comparisons](../../TODO.md#compact-recording-adoption)
despite the gains at fixed work. It does not justify attributing the
loss to the selection check.

14.2 required [isolation of code placement](#isolate-code-placement)
on the same fresh Vulkan input before repeating the five controls.
The targeted comparison leaves arbitrary
lane ownership, run performance with fresh graphs, parallel run
compilation and other devices unmeasured. Caller knowledge of eligibility
is assumed. The timed choice includes no speculative search for runs.

Both [headless targets](../work-equivalence.md#whole-frame-recording-choice)
passed. The [VRX library rebuild](../data/vrx-14.2/checks/library.log.gz),
[type, size and source checks](../data/vrx-14.2/checks/verify.log.gz) and
[sample replay](../data/vrx-14.2/checks/replay.log.gz) cover this private
comparison. No renderer milestone or production change is accepted here.

## Isolate code placement

14.3 on `work-model`, verified 2027-01-01 from `1b19876`.
[Reproduction](../../benchmarks/external/README.md#isolate-code-placement) ·
[Builds and offsets](../data/vrx-14.3/checks/build.log.gz) ·
[Probes and samples](../data/vrx-14.3/samples.log.gz) ·
[Process summaries](../data/vrx-14.3/summary.csv) ·
[Paired results](../data/vrx-14.3/checks/replay.log)

**Inconclusive. Keep ordinary packets and defer adoption.**
The [8/8 rotated loss](#targeted-repeats) did not follow the private
build's function offsets when the compiler was held fixed. Nor did
selecting ordinary packets in the private build cause a consistent loss
at matched offsets. Neither result clears the five unforced controls.

### Placement and work checks

Only the fresh graph with 50,000 producer-binned asteroids on native
Vulkan was timed. One producer, serial optimized compilation, no competing
simulation. Same [machine and measurement boundaries](#measurement-boundaries)
as 14.2, including GCC 15.3 release flags, X11, RTX 5080 driver 620.85.02
and CPUs 0–7. The host clock surrounds `vrx_frame_compile` from the end
of recording to its return, before submission. No extra stage reporting.

The [builder](../../benchmarks/external/compact.sh) exported the
`cc82332` harness for both arms. Only the private arm used the `9af4e82`
compiler patch and begin call selecting `VRX_PACKETS`. Initial clean
builds missed the [release manifest](../data/vrx-9b2/checks/old.sha256)
because the dependencies embed paths and a compilation timestamp.
Mapping the paths and fixing the bx timestamp reproduced every hash,
including both original rotated executables in the [14.2 log](../data/vrx-14.2/checks/pair.log.gz).
Both build orders and a [fresh rebuild](../data/vrx-14.3/checks/rebuild.log.gz)
matched byte for byte. [Check statuses](../data/vrx-14.3/checks/status.txt)

The two layouts use the **two sides of the rotated comparison**.
The [layout tool](../../benchmarks/external/compact_layout.py) groups
adjacent functions while their relative offsets agree. Where they
diverge, it splits GCC's emitted assembly at function boundaries and
preserves internal alignment. Both links reuse the same assembled
objects per arm. The linker reserves the larger extent across arms
and moves conflicting blocks by whole 4 KiB pages.

Before timing, the [linked checks](../data/vrx-14.3/checks/timing.log.gz)
matched the executable-relative addresses of **250 shared entries**
in each layout, including local helpers in recording, graph, compiler
and resources. 247 moved between layouts. All kept the target's page
offset, and 209 / 223 kept the exact historical address in the base /
private layouts. For each arm, symbol sizes and instruction bytes outside
four-byte linker relocations matched its own rotated release across 251 /
265 functions. Offsets below are hexadecimal relative to the image base.

| Shared function | Original base | Original private | Both at base placement | Both at private placement |
|---|---:|---:|---:|---:|
| `vrx_frame_compile` | 3ddd0 | 3de00 | 43dd0 | 43e00 |
| `vrx_compile` | 3ce30 | 3ce00 | 3ce30 | 3ce00 |
| `vrx_graph_join` | 5ae90 | 5e410 | 5ae90 | 5e410 |
| `vrx_schedule_gather` | 45930 | 47670 | 46930 | 47670 |
| `vrx_validate_packets` | 46890 | 48990 | 48890 | 48990 |
| `vrx_schedule_graph` | 42600 | 42640 | 42600 | 42640 |
| `vrx_allocate_tables` | 432c0 | 43380 | 472c0 | 43380 |
| `vrx_emit` | 3ffe0 | 40020 | 3ffe0 | 40020 |

One untimed strict asteroid reference supplied full images for frames
1 and 4. All four Vulkan probes passed before timing and matched the
[historical probe](../data/vrx-14.2/confirm-rotated/ordinary.log.gz),
including image CRCs and four T2 digests. One pass, 1,000 indexed draws,
50,000 instances, one pipeline bind, 1,011 set binds, 1,000 vertex and
1,000 index binds. One 4,000,000 B transfer from memory flags 14 to 1.
Every timed frame retained the draw, instance and transfer counts,
80,000 B T1, 68,360 B T2 and 4,414,288 B peak working estimate.

### Matched entries and fixed compilers

Four repeats per layout interleaved the private/base pair with a
base/base pair. The identical pair went first on repeats 2 and 3.
Even repeats reversed both arm and layout order. Repeats 1–2 used
the base-first build, 3–4 the private-first rebuild. Each of the 32
processes discarded five frames and measured 101 continuous and 101
drained frames. [Sample checks](../data/vrx-14.3/checks/verify.log)
confirmed the order and all 32 compile medians. Entries are medians
of four continuous compile medians in µs and medians [ranges] of
four within-repeat time ratios.

| Matched placement | Base → private (µs) | Private / base | Private slower | Identical base / base | Second arm slower |
|---|---:|---:|---:|---:|---:|
| Base | 141.64 → 146.51 | 1.0379 [0.9733, 1.0978] | 3/4 | 1.0053 [0.9552, 1.0413] | 2/4 |
| Private | 143.06 → 135.98 | 0.9573 [0.9211, 0.9764] | 0/4 | 0.9755 [0.9297, 1.0131] | 1/4 |

Both paired medians fell inside their layout's identical-run range.
This is a weak recovery test. At base offsets the last two ratios
were 1.0743 and 1.0978, both above the largest identical increase.
The first two were 1.0014 and 0.9733. The binaries were identical
across rebuilds, so this split also coincides with elapsed run order.
The private build exceeded the corresponding identical ratio in 2/4
and 1/4 pairs respectively.

| Fixed executable, private / base placement | First build order | Reverse build order | All four [range] | Slower |
|---|---:|---:|---:|---:|
| `cc82332` | 0.9715 | 1.0464 | 0.9917 [0.9522, 1.1001] | 1/4 |
| `9af4e82`, packets | 0.9331 | 0.9212 | 0.9331 [0.9017, 0.9407] | 0/4 |

Neither fixed executable slowed at private offsets in both orders or
exceeded the largest identical slowdown (1.0413) on the four-pair
median. The two identical-control positions also favored private offsets
on median (0.9866 and 0.9395). These comparisons reuse the same repeats
across layouts. They are less closely paired in time than adjacent
within-layout arms. Host rate ratios at matched base / private offsets
were 0.9990 / 1.0028 and drained P99 ratios were 0.9922 / 1.1367.
This establishes no repeatable completed-frame advantage.

**Limit and reopening condition.** Entry placement leaves internal
loop locations and instructions free to differ between compilers.
For example, gather grew from 0x4cb to 0x824 bytes. Padding also
changes page distances and moves surrounding host and backend code
relative to the historical releases. The study does not control load
addresses across processes, clocks or desktop activity. Four identical
pairs cannot establish equivalence.

Reconsider only with a way to isolate selection itself. One option
is a private build that routes both entry points into the same ordinary
compiler object, verifying the hot loops' bytes and offsets, with the
unforced rotated pair alongside to establish that the loss still
reproduces. Separate run code may cost text space. Until a cause is
distinguishable and recovery holds, keep the [adoption checks](../../TODO.md#compact-recording-adoption)
deferred. No additional inputs or repeats were run.
