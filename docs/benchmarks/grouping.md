# Early draw grouping

9B.2 on `work-model`, 2026-12-31. [Original observations](../work-equivalence.md#early-draw-grouping) ·
[Compiler experiment](../../vendor/vrx/tests/grouping/) · [Frame experiment](../../benchmarks/external/grouping.c) ·
[Measurements](../data/vrx-9b2/) · [Parent review and new pairs](grouping-review.md#disabled-regression)

For 10,000 hashed inputs and 256 materials, sharing state removed
**82.1% of recorded bytes** while preserving every original selection
and emitting the same commands. Explicit Vulkan host FPS rose from
2,384 to 4,384. The [full comparisons](#same-order-same-draws) also
show where grouping lost. Unique geometry and strict UI had no state
to share across adjacent inputs. [Disabled plan regressions](#disabled-costs)
rule out adopting this implementation as the default.

## What can be factored out

In the [work model](../work-model.md), grouping can share a description
only if expanding it recovers a permitted execution of the **original**
operations. Source identity, multiplicity, required order, effects and
observable cuts must survive. The legality of an order and the capacity
of a call are independent. The tests use no renderer types in the
[reference](../../vendor/vrx/tests/work/reference.c).

In VRX a packet normally supplies both the sort position and the logical
sequence. Replacing several inputs with one range therefore loses their
individual names and local instance origins. Copying matrices into bin
order can also change the selected addresses. To separate these decisions
the experiment keeps one typed frame array in place and gives the shared
header a physical rank. A member supplies its original sequence, first
element and count. The owner and version come from the bound array. A
different owner starts another header, even where one physical draw can
use both headers. The experiment keeps a 16-byte frozen selection per
original draw and a 16-byte shader record per instance. It checks every
read against the binding and plan, including disjoint reads of one array.

For `n` original draws and `g` headers, of which `o` have an odd number of
members, occupied T1 is `12n + 88g + 4o` bytes. Each header uses the
existing 80 bytes, two 32-bit counts and 8-byte alignment. Compare with
`80n` for ordinary recording. A singleton costs 104 B, a pair costs 112 B
and a long group approaches an 85% saving. This is a cost for one
representation. It is not a lower bound. Addresses and counts happen to
be derivable from sequence on the grid. The [repeated, split and gapped
inputs](../../vendor/vrx/tests/equivalence/compiler.c) disprove that
shortcut for the stated contract.

## Equivalence before measurement

The [test producer](../../vendor/vrx/tests/grouping/producer.h) distributes
reverse declarations over three worker lists. Each local list is ordered
by sequence. For consecutive ranges, concatenating corresponding lists
in range order agrees with the global order. With four occurrences of
one element, simple concatenation fails on both interleaved and shuffled
assignments. Merging by sequence restores all four occurrences. Cut the
merged list at required boundaries and effects before using any state key.
This checks the merge law, with no speed claim for a concurrent producer.

The bounded oracle receives the original program. The independent
decoder follows actual T2 bindings and uploaded records. At capacity two,
strict A B A needs three calls. Opaque also needs three at the same
pipeline, material and depth because sequence breaks the tie. Only the
unordered case here permits A A B. Optimized execution achieves two calls
even across two owners. The same-owner case shares one A header.
A one-instance member followed by three produces local IDs
`0 0 | 1 2`. A group reading elements zero and three leaves the gap out
of fresh analysis. The sealed retry checks a read past the array and a
read of element one outside the plan's permission. The restored stream
must compile. A replacement from an equal-valued owner and a reset local
ID both fail observation and submission checks.

The unchanged renderer gives 240 accepted streams, 54 above the minimum,
88 expected rejections and 180 detected faults. The disposable compiler
with five more cases gives 330, 45, 88 and 216 respectively. Its reference
mode emits individual **headers** subject to capacity. The production
reference still receives individual input draws. The two excess counts
therefore describe different populations and policies.

## Isolating the work

Each timed candidate uses one worker, resident geometry, one render pass,
one phase, one frame array and a fixed group schedule. Explicit passes,
a fresh one-work graph and one reused plan are separate comparisons. The
grid keeps all 256 sampled imports in each graph as the number used varies.
There is no temporal scheduling. The [original producer](../../benchmarks/external/sdl.c)
already combines consecutive runs in resident mode. Calling it one packet
per input on clustered data would give the wrong control.

| Method | Producer work | Observable identity |
|---|---|---|
| `ordinary` | One batchable packet per input. The compiler orders them. | Original |
| `staged` | Count materials, prefix sum and scatter members, then emit one ordinary packet per member. | Original |
| `linear` | Build members in input order and share only consecutive compatible state. | Original |
| `compact` | Same distribution as staged, then share consecutive compatible state. Strict UI stays in input order. | Original |
| `mesh` | Count by mesh inside a single unordered material. Compare with compact at each capacity. | Original, legal permutation |
| `runs` | Combine consecutive compatible inputs into one conventional range. | Matrix order retained, IDs unobserved |
| `bins` | Count by material or asteroid mesh, scatter the matrices and record a range per bin. | Renumbering permitted, IDs unobserved |

Only the first five use the [ID shader](../../benchmarks/external/grouping.vert).
It checks the sequence against the matrix index within the current
storage slot, plus local ID and reserved word against zero. All frame
inputs have one instance. The oracle separately checks general ranges,
copies, effects, splits, cuts and invalid invocations. Compare ordinary
with compact for the net result at fixed order and draws. Compare staged
with compact for the combined header and rank change after identical
distribution. Compare linear with compact for the value of distribution,
including its cost. The last two rows have a weaker shader contract.

For the 125 × 80 grid use 1, 8, 64 or 256 materials. Hash uses the high
byte of `j * 2654435761` modulo 2³², scaled into the material range.
Sorted uses `floor(j * materials / 10000)`. Blocks cycle through materials
every eight inputs. These are separate matched comparisons. Histograms
and pixels need only match *within* a comparison. The one-material orders
coincide. The controls include live 50k Flecs asteroids, 10k unique meshes
and overlapping 10k painter-ordered UI. In the geometry experiment, 3,333
triples use distinct mesh pairs, followed by one singleton. All share one
material and pipeline. Capacity one allows reordering while forcing the
same call count. Capacity two additionally permits one fewer draw per
triple. The mesh lookup and equality checks run inside the frame.

## Timing and checks

Use the [permanent frame protocol](specialization.md#external-comparisons)
on a Ryzen 7 7800X3D, Linux 7.3.0-27, GCC 15.3, SDL 3.5 on X11 and
Vulkan 1.4.357, RTX 5080 driver 620.85.02. These are offscreen samples
from one desktop. Clock rates and desktop activity were uncontrolled.

- One cold drained frame and four warm frames precede 101 continuous
  frames and 101 individually drained frames in each fresh process.
  Host FPS divides 101 by elapsed time including preparation and the final
  drain. Device FPS uses the 101 completion intervals. Process CPU includes
  preparation, submission, driver threads and drain. GPU time includes
  transfers and rendering. Plan creation and renderer setup are cold costs.
  Input and producer scratch allocation precede the setup timer. They
  are reused across frames. No per-frame grouping work is cached.
- The [runner](../../benchmarks/external/grouping.py) reports nearest
  ranks within a process. P99 is the second slowest sample. Drained
  latency adds preparation to renderer latency through completion.
  `ready_ns` adds projection, begin, packing, counting including prefix,
  scattering and recording. Bin scatter includes matrix packing.
  `front_ns` adds compilation. Recording includes comparing geometry,
  checking input order and copying members. Packet checks, graph resolution,
  ordering, table generation and emission lie inside compilation.
  Submission contains independent validation, replay, waits and the
  capacity counters. Nested clocks are included in enclosing intervals.
  Aggregate intervals are measured or summed per frame before percentiles.
- `retained_B` counts packet arena, graph log and join storage, the
  schedule, batch, copy, phase, operation, selection, frozen draw and T2
  capacities and dynamic producer scratch. All methods reserve the same
  worst-case arena within a path. Bin counts and cursors use 8,000 stack
  bytes and the common binary reserves a static 20,000-byte draw array.
  The sum excludes fixed renderer objects, plan definitions, transient
  analysis, driver and allocator overhead. The CSV separately records
  [working bytes](../../vendor/vrx/README.md), RSS and Vulkan allocations.
- Before timing, compare complete images with strict dynamic SDL VRX at
  frames 1 and 4, or 1, 49, 50, 99, 100, 106 and 207 for asteroids.
  Independently sort input tuples, check all matrix bytes and four record
  words at the effective T2 addresses and check physical draw cuts.
  Compare the GPU storage download with the audited upload on every
  candidate audit frame. Corrupt each of the address, sequence and local
  ID in turn. Require rejection, restore and submit. The audit layer
  counts bindings and transfer placement. Match T2 digests across the
  stable ID methods separately for explicit and graph commands. The
  [cross-check](../data/vrx-9b2/checks/coverage.log.gz) counted 8,220
  candidate storage comparisons in the sweep and matched probe digests
  across the singleton and counter-off experiments.

## Same order, same draws

The [sweep](../data/vrx-9b2/sweep/summary.csv.gz) covers 228 candidates
in both orders. Take the median across process P50s, rates or indicated
percentiles. Times in tables are µs. Paired cells give ordinary → compact.
The [audit log](../data/vrx-9b2/sweep/audit.log.gz) includes 15 strict
references. The [timing log](../data/vrx-9b2/sweep/time.log.gz) includes
all 207 frames per process.

### Hashed materials

At 256 materials, the shader sees all 10,000 original IDs in exactly
the same order. T1 falls from 800,000 to **143,144 B** (82.1%).
The 256 headers have 154 odd member counts. Each method emits 256 draws,
11,428 B of explicit T2 or 11,432 B of graph T2. All request 257 uploads
and transfer 800,000 useful bytes in one copy. Both backends keep the
same command digests across the four ID methods within each path.

| Backend and path | Ready | Compile | Submit validation | GPU | Device FPS | Host FPS | Drained P95 | Drained P99 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| SDL explicit | 235 → 136 | 114 → 34 | 24.6 → 24.2 | 43.1 → 43.4 | 2,196 → 3,648 | 2,191 → 3,633 | 586 → 399 | 624 → 442 |
| SDL fresh | 313 → 140 | 793 → 108 | 25.3 → 26.0 | 43.0 → 42.8 | 822 → 2,829 | 821 → 2,820 | 1,364 → 495 | 1,448 → 577 |
| SDL plan | 313 → 139 | 685 → 128 | 25.4 → 25.2 | 43.1 → 42.8 | 906 → 2,681 | 905 → 2,672 | 1,315 → 539 | 1,455 → 567 |
| Vulkan explicit | 240 → 134 | 114 → 33 | 24.4 → 24.3 | 43.3 → 43.5 | 2,388 → 4,398 | 2,384 → 4,384 | 516 → 318 | 557 → 365 |
| Vulkan fresh | 313 → 140 | 792 → 109 | 26.1 → 24.9 | 43.2 → 43.3 | 850 → 3,244 | 849 → 3,237 | 1,282 → 402 | 1,335 → 449 |
| Vulkan plan | 317 → 137 | 680 → 123 | 25.3 → 25.0 | 43.2 → 43.4 | 942 → 3,103 | 941 → 3,096 | 1,187 → 424 | 1,238 → 495 |

Cold plan creation medians were 102 → 100 on SDL and 133 → 129 on Vulkan.
Reusing a definition still requires checking every selected range.
The fresh graph became cheaper to compile than instantiating the plan on
this compact input. Neither submission validation nor GPU time explains
the frame gains.

| Explicit Vulkan | Pack | Count | Scatter | Record | Compile | Retained B | Host FPS |
|---|---:|---:|---:|---:|---:|---:|---:|
| Ordinary | 13.8 | 0 | 0 | 144.2 | 114.1 | 1,621,836 | 2,384 |
| Staged | 15.1 | 7.6 | 14.1 | 152.8 | 116.1 | 1,743,884 | 2,225 |
| Linear | 14.6 | 0 | 2.4 | 233.9 | 230.3 | 1,741,836 | 1,587 |
| Compact | 14.3 | 7.7 | 14.0 | 19.1 | 33.4 | 1,432,076 | 4,384 |
| Runs | 14.8 | 0 | 0 | 136.5 | 112.5 | 1,621,836 | 2,459 |
| Bins | 0.1 | 6.8 | 26.7 | 3.7 | 12.7 | 1,154,124 | 5,238 |

Including projection and begin, Vulkan explicit preparation through
compilation fell from 356 to 168 µs. Process CPU per completed frame
fell from 419 to 228 µs. Packet validation fell from 43.7 to 4.7 µs,
sorting from 17.2 to 0.3 µs. Table generation rose from 11.4 to 13.5 µs.
Recording cost per original input was 14.4 → 1.9 ns excluding distribution
and emission was 14.0 → 12.9 ns per physical draw.

Staging alone lost time. At equal distribution cost, compact saved
134 µs recording and 83 µs compiling relative to staged. The
[review](grouping-review.md#recording-at-fixed-order-and-calls) explains
why this includes changing the sequence used for sorting. Compact
removed 311,808 B from the two 16-byte schedule arrays, with 122,048 B
of producer scratch. All 160,000 B of frozen selections remain.
The 20,480 B bin representation retains only 256 selections and scatters
the matrices themselves. It cannot implement the stronger contract.

### Material count and input order

Explicit Vulkan host FPS with one draw per material. The rows use the
same inputs across methods. Within the first four columns of measurements
the final instance order is also identical.

| Order | Materials | Ordinary | Staged | Linear | Compact | Runs | Bins |
|---|---:|---:|---:|---:|---:|---:|---:|
| Any | 1 | 2,795 | 2,621 | 6,046 | 5,505 | 7,338 | 7,373 |
| Hash | 8 | 2,644 | 2,433 | 1,711 | 5,233 | 2,692 | 7,405 |
| Sorted | 8 | 2,677 | 2,585 | 6,007 | 5,570 | 7,351 | 7,421 |
| Blocks | 8 | 2,580 | 2,301 | 4,807 | 5,267 | 5,852 | 7,161 |
| Hash | 64 | 2,526 | 2,357 | 1,672 | 5,106 | 2,391 | 6,526 |
| Sorted | 64 | 2,677 | 2,503 | 5,531 | 5,104 | 6,858 | 7,108 |
| Blocks | 64 | 2,511 | 2,331 | 4,724 | 5,109 | 5,778 | 6,847 |
| Hash | 256 | 2,384 | 2,225 | 1,587 | 4,384 | 2,459 | 5,238 |
| Sorted | 256 | 2,483 | 2,372 | 4,770 | 4,400 | 5,803 | 5,546 |
| Blocks | 256 | 2,382 | 2,233 | 4,126 | 4,399 | 5,017 | 5,637 |

Sorted input already exposes every run. On SDL, linear beat compact
6,021 to 5,328, 5,439 to 4,664 and 3,945 to 3,641 at 8, 64 and 256
materials. The hash has no adjacent matches at these counts. Linear then
expanded T1 to 1,040,000 B and fell below ordinary. Eight-element blocks
expose 1,250 runs. Distribution still helped in the medians, by only 2.1%
on SDL at 256 materials. These discrete samples establish no general
break-even run length.

### Clustered and singleton inputs

With 50k asteroids, all ID methods keep 50,000 selections and upload
4,000,000 B in one copy. Both backends emit 1,000 or 1,001 draws as
the moving range wraps. The first audit exposed a measurement error.
The checker compared every early frame with frame one. The compact
headers alternated between 692,000 and 688,000 B because padding depends
on each group's parity. That series stopped before completing the first
order. We retained its [failure log](../data/vrx-9b2/checks/sweep.log.gz),
checked all 207 shapes against the matching audit frames, added a
[negative control](../../benchmarks/external/test_grouping.py) that
substitutes frame one's size on frame two, then restarted the sweep.

| Asteroids, host FPS | Ordinary | Linear | Compact | Runs | Bins |
|---|---:|---:|---:|---:|---:|
| SDL explicit | 288 | 495 | 482 | 536 | 527 |
| SDL fresh | 143 | 393 | 405 | 490 | 515 |
| SDL plan | 150 | 420 | 375 | 491 | 501 |
| Vulkan explicit | 296 | 485 | 475 | 548 | 542 |
| Vulkan fresh | 144 | 399 | 401 | 497 | 510 |
| Vulkan plan | 151 | 381 | 406 | 496 | 534 |

Here the choice of baseline changes the conclusion. Sharing existing
runs saved most of the cost relative to individual draws. On explicit
Vulkan, linear recorded 2,000 headers in the median frame. Compact
saved 42 µs compiling and 23 µs recording, but counting and scattering
cost 129 µs against 12 µs of linear member construction. Full preparation
through recording increased from 1,635 to 1,716 µs. The comparison between
linear and compact varies across graph paths. When identity is unobserved,
the historical run producer already avoids most repeated state and
requires no member array.

| Explicit Vulkan | Ordinary → compact, unique | Ordinary → compact, strict UI |
|---|---:|---:|
| Ready | 263 → 358 | 500 → 579 |
| Compile | 293 → 351 | 263 → 334 |
| Submission validation | 266 → 258 | 250 → 250 |
| GPU | 201 → 201 | 147 → 147 |
| Host FPS | 701 → 636 | 648 → 584 |
| Drained P99 | 1,756 → 1,913 | 1,890 → 2,124 |

Each workload still needs 10,000 calls, one 800,000 B upload and
10,000 frozen selections. Every header is a singleton. The penalty
survives removing distribution on strict UI. There is 30% more T1, an
extra copy of 10,000 members and a general table fill instead of
the ordinary single-instance path. The stable GPU and submission costs
locate the loss before replay. Both orders lost host FPS on both
backends across all three paths.

### Removing draw counters

The [confirmation series](../data/vrx-9b2/repeat/summary.csv.gz) ran
[fresh audits](../data/vrx-9b2/repeat/audit.log.gz) before removing the
native draw counter in [four orders](../data/vrx-9b2/repeat/time.log.gz).
For each API, path and run, divide compact by ordinary. The intervals
below span **all** those ratios, including slow orders. All 48 hash-256
and asteroid comparisons gained throughput. All 48 unique and UI
comparisons lost throughput. Individual tail estimates can disagree.

| Input | Pairs | Host FPS | Device FPS | Drained P95 | Drained P99 |
|---|---:|---:|---:|---:|---:|
| One material, explicit | 8 | 1.91–2.05 | 1.91–2.05 | 0.53–0.64 | 0.56–0.72 |
| 256 hashed | 24 | 1.62–3.92 | 1.63–3.93 | 0.31–0.74 | 0.31–0.81 |
| Asteroids | 24 | 1.50–3.07 | 1.50–3.07 | 0.34–0.74 | 0.34–0.76 |
| Unique | 24 | 0.87–0.98 | 0.87–0.98 | 1.00–1.12 | 0.95–1.17 |
| Strict UI | 24 | 0.90–0.99 | 0.90–0.99 | 0.96–1.14 | 0.94–1.40 |

## Separating reordering from draw reduction

Changing the producer key in the main sweep also changed how many
headers could be shared. The [singleton experiment](../data/vrx-9b2/order/summary.csv)
therefore disabled sharing during recording. Its [probes](../data/vrx-9b2/order/audit.log.gz)
and [four alternating orders](../data/vrx-9b2/order/time.log.gz) keep
10,000 single-member headers, 1,040,000 B of T1, 10,000 selections and
one 800,000 B upload throughout. Each row uses both backends. Timing
columns before the two FPS columns are Vulkan µs.

| Order and capacity | Draws | T2 B | Count + scatter | Compile | Validation | Replay | GPU | SDL host FPS | Vulkan host FPS | Vulkan P95 / P99 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| A B A, 1 | 10,000 | 680,140 | 7.7 + 12.7 | 348 | 270 | 595 | 201 | 500 | 632 | 1,850 / 1,891 |
| A A B, 1 | 10,000 | 520,156 | 12.0 + 14.1 | 310 | 222 | 552 | 180 | 559 | 684 | 1,768 / 1,927 |
| A B A, 2 | 10,000 | 680,140 | 7.4 + 11.9 | 351 | 258 | 581 | 201 | 489 | 638 | 1,853 / 1,985 |
| A A B, 2 | 6,667 | 453,496 | 11.8 + 14.3 | 289 | 181 | 393 | 146 | 665 | 813 | 1,431 / 1,482 |

1. **Order alone at capacity one.** Equal A bindings become adjacent.
   The native audit counts 6,667 vertex and index binds each, down from
   10,000. Saving two 24-byte commands per triple explains all 159,984
   removed T2 bytes. The mesh lookup costs about 6 µs extra. Host FPS
   improved 6.9–9.0% on Vulkan and 10.1–15.0% on SDL across orders.
   Vulkan P99 still rose in the median.
2. **Capacity at fixed A A B order.** The extra 3,333 calls disappear,
   saving 20 B per call for its base and draw. Host FPS rose another
   15.6–20.6% on Vulkan and 16.9–20.5% on SDL. Capacity alone left the
   A B A stream unchanged.
3. **Allow sharing again.** The main mesh arm kept those command sizes
   with 6,667 headers and 720,032 B of T1. It reached 588 / 743 host FPS
   at capacity one and 700 / 908 at two on SDL / Vulkan. With counters
   off, the combined change beat ordinary recording by 2.5–11.8% and
   27.1–33.7% respectively. The two builds were separate series. Use
   the within-build contrasts above for attribution.

These are disjoint grid triangles with dense mesh IDs. An opaque tie or
a painter constraint forbids this permutation even if it happens to give
the same pixels. The experiment supplies no cost for hashing arbitrary
geometry, finding independent operations in a general graph or repeatedly
splitting a very large group. The prototype walks preceding members again
when a later fragment starts inside a header, so very small capacities
can cause quadratic work on long lists.

## Permanent controls

Before implementation we exported `cc82332`, ran the original
equivalence and standard checks and captured the [unchanged matrices](../data/vrx-9b2/before/).
The branch started at `b905e21`. Its renderer and benchmark sources
matched that export. The [disabled build](../data/vrx-9b2/after/) uses
the same control tree plus just the private compiler variant. It takes
ordinary packets throughout. All original comparison paths and workloads
remain intact. The separate active build uses the control's Flecs object,
shaders for the historical arms and measurement layers. It covers the
applicable one-worker resident workloads with logical IDs. The multi-worker
and scale runs measure disabled cost. No parallel grouping speedup is
inferred.

The unchanged 10k hashed material comparison has 256 draws and one
800,000 B upload throughout. Host FPS medians use the two orders from
[graphs](../data/vrx-9b2/before/graphs/summary.csv.gz) and the direct
paths from [core](../data/vrx-9b2/before/core/summary.csv). These shaders
observe the matrix and material. Use the ID arms above to isolate the
cost of preserving logical identity.

| Backend | Explicit runs / bins | Fresh runs / bins | Plan runs / bins | Direct | Sequential bgfx |
|---|---:|---:|---:|---:|---:|
| SDL GPU | 2,233 / 4,432 | 826 / 3,756 | 916 / 3,883 | 5,301 | — |
| Vulkan | 2,469 / 5,353 | 859 / 4,450 | 891 / 4,635 | 7,044 | 4,178 |

The [matrix replay](../data/vrx-9b2/checks/replay.log.gz) compares
all 570 timed rows per build and separately compares the unchanged build
with [12.4](../data/vrx-12.4/after/). Probe images, command digests,
capacity responses and physical work matched. Eight threaded bgfx rows
allow different vertex bind counts as encoders interleave and two scale
rows lack matched placement. They are excluded from matched ratios.
Across the four matrices the median disabled / unchanged host FPS ratios
for explicit VRX ranged from 0.989 to 1.007. The same control / 12.4
ratios ranged from 0.996 to 1.016. The two complete matrices ran as
separate blocks. Use alternating runs below for closer attribution.

### Disabled costs

We selected VRX trials where both orders showed a host loss over 3%,
a compile increase over 7% or a drained median increase over 5%.
[Graph trials](../data/vrx-9b2/pairs/graphs.txt) also include the
overlapping core case and all resident and binned 256-material paths.
The [threading list](../data/vrx-9b2/pairs/threads.txt) covers three
additional losses. All [76 graph](../data/vrx-9b2/pairs/graphs/) and
[12 threading](../data/vrx-9b2/pairs/threads/) pairs alternated the
unchanged and disabled binaries over four orders. Median host ratios
for the three thread cases reversed to 1.011–1.020. The resident
asteroid explicit losses reversed or disappeared at 1.001 SDL and
0.999 Vulkan. Binned Vulkan asteroids on fresh graphs still measured
0.969, with submission validation at 1.139. Reused plans also retained
a small penalty. SDL automatic repeated input and SDL resident materials
lost host FPS in all four pairs, at median ratios of 0.976 and 0.984.

[Twenty additional pairs](../data/vrx-9b2/pairs/stages/) used two
[diagnostic builds](../../benchmarks/external/grouping-stages.sh) that
report the same existing substage clocks after the frame. The
[stage analysis](../data/vrx-9b2/checks/stage-analysis2.log.gz) gives
median P50s in ns and separate medians of paired ratios. The table shows
µs for unchanged → disabled. Allocation includes freezing selections.

| Diagnostic input | Resolve and join | Partition and schedule | Allocate | Total compile | Host ratio |
|---|---:|---:|---:|---:|---:|
| SDL automatic repeated, plan | 256 → 265 | 286 → 290 | 14.6 → 15.6 | 637 → 649 | 0.978 |
| SDL materials, plan | 262 → 267 | 293 → 301 | 20.9 → 22.7 | 671 → 683 | 0.980 |
| Vulkan materials, plan | 259 → 265 | 294 → 298 | 20.7 → 23.2 | 669 → 680 | 0.987 |
| Vulkan materials, fresh | 267 → 272 | 401 → 408 | 22.8 → 25.4 | 786 → 797 | 0.987 |
| Vulkan asteroid bins, fresh | 30 → 30 | 41 → 42 | 5.7 → 5.9 | 145 → 142 | 0.998 |

The asteroid validation increase did not repeat in the diagnostic build
(0.998×). Its cause remains unresolved. In contrast, the three plan
cases all spent longer joining and checking reads and freezing inputs.
Gather saved about 2 µs on these same cases. Inspect the
[variant](../../vendor/vrx/tests/grouping/compiler.patch) alongside
[the stage boundaries](../../vendor/vrx/src/rendering/compiler/compile.c).
The changed loops test for a member list even on the ordinary path.
This localizes a repeatable cost to the modified stages. Code generation
also changed, so the numbers cannot isolate the cost of one branch.
Shipping this mixed implementation would expose the loss to callers
who never group.

## Verification

The [unchanged control](../data/vrx-9b2/checks/old-bench.log.gz) and
[final standard checks](../data/vrx-9b2/checks/new-bench.log.gz) measure
the same production renderer. The latter matched all 32 result, input,
physical work, peak and T1/T2 rows in both the control and
[12.4](../data/vrx-12.4/checks/new-bench.log.gz).
Median per-key elapsed / compile ratios were 0.987 / 0.991 against the
control and 0.998 / 0.985 against 12.4. At the 22 shared keys with
[M1](../data/vrx-baseline.csv) those ratios were 0.737 / 0.790.
Use the [standard timing limits](specialization.md#standard-controls).
M1 omitted backend setup and lacks comparable graph, ID or tail series.
One-worker optimized empty CPU rose from 160 to 642 ns. Sorted 100k
CPU changed from 3.228 to 2.341 ms, compilation from 1.083 to 0.905 ms
and peak from 15,725,164 to 20,800,372 B. With 8 MB useful, transfers
fell from 24 MB in three copies to 8 MB in one. Both current image checks
matched all 480,000 pixels. Median GPU time over 12 command buffers
was 9,056 and 8,960 ns. These smoke measurements cannot establish a
grouping speedup.

Reproduce with the [build and replay commands](../../benchmarks/external/README.md#early-draw-grouping).
Use the absolute dependency paths there, GCC `-O3` and the same device
for both orders. The [unchanged](../data/vrx-9b2/checks/old.sha256),
[disabled](../data/vrx-9b2/checks/new.sha256) and
[active](../data/vrx-9b2/checks/active.sha256) manifests identify the
binaries. The [exit statuses](../data/vrx-9b2/checks/status.txt) and
logs cover the following checks.

- [Isolated source and Bake archive](../data/vrx-9b2/checks/isolated.log.gz)
  per the [work contract](../../vendor/vrx/WORK.md#build-and-test),
  [equivalence](../data/vrx-9b2/checks/oracle-final.log.gz) and
  [address, undefined behavior and leak sanitizers](../data/vrx-9b2/checks/sanitized2.log.gz)
  on the private equivalence build. For the latter, use the same test
  sources and defines with `-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer`.
- [Renderer suite](../data/vrx-9b2/checks/gpu.log.gz) with
  `bash vendor/vrx/tests/run.sh --gpu`, then `--placement` on
  [RTX](../data/vrx-9b2/checks/rtx.log.gz) and
  [Radeon](../data/vrx-9b2/checks/radeon.log.gz). Both passed eight
  placements in both modes. The active timing claims cover RTX only.
- `bake rebuild -r`, `bake rebuild benchmarks/flecs`,
  `bake run benchmarks/flecs -- check`, [example rebuilds and runs](../data/vrx-9b2/checks/examples.log.gz)
  with `bash examples/smoke.sh`, and `bash benchmarks/run.sh --gpu`.
  [Installed headers, dependencies, Doxygen and strict types](../data/vrx-9b2/checks/static5.log.gz)
  passed. Use `MYPYPATH=benchmarks/flecs/tools` for mypy 2.5.0.
  [Replays, 23 tests](../data/vrx-9b2/checks/active-replay.log.gz),
  shell syntax, `bash format.sh --check` and SPIR-V validation passed.

## Decision

Keep the domain-independent rule at the level of permitted traces and
partitions. A compact header can factor out state without erasing any
selection. The renderer must still prove the order, represent the
binding and enforce capacity. Keep the experiment private.

- For producers that already know dense material keys, have lawful
  state order and need the original IDs, the repeated frame gains justify
  considering a **separate opt-in** compact path. Require a repeat of
  the disabled controls without the plan penalty before adoption.
- Use consecutive groups where order already exposes runs. Prefer the
  existing bins only when suppliers can renumber and repack. Avoid a
  general prepass for unique geometry or strict UI. A new measurement
  with substantial adjacent repetition could change the UI result.
- Consider mesh ordering only for genuinely unordered intervals with
  cheap keys. The capacity-one result shows that fewer bindings can
  matter independently of draw reduction. There is no evidence for a
  general mesh search, an automatic threshold or a public API change.
