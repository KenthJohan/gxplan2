# Grouping and scheduling

9B synthesis and independent evaluation, 2026-12-31. Reviewed `9a96a38`
on `work-model` with the unchanged `cc82332` renderer.
[Work equivalence](../work-equivalence.md) · [Early recording](grouping.md) ·
[Graph and view models](contraction.md) · [Review evidence](../data/vrx-9b/)

## Decisions

**Keep the production compiler unchanged.** The strongest candidate for
implementation is a separate producer for repeated state with observable
IDs. Sharing that state saved frame time even when every physical draw
remained. Putting the prototype into ordinary compiler loops slowed
compilation for callers that supplied no groups. The evidence supports
isolating the experiment before considering adoption.

| Decision | Basis and counterexample | What would change it |
|---|---|---|
| Keep the independent work model, VRX mapping and native packet spans. Correct the interval check in the comparison. | A cut can outlive the draw that first denoted it. The bounded tests below distinguish a legal extra call from a wrong merge. Grouping 4,096 packets of 17 instances took [85.5 µs on materialized records vs 14.4 µs on packets](specialization.md#grouping-a-fixed-order), excluding input construction. | A shared implementation must preserve admission, observations, diagnostics and the native costs with realistic fragmented inputs. Keep directional copies separate. |
| For the next renderer experiment, isolate sharing for known runs and distribution of scattered repeated materials where legal. Reject the mixed implementation for production. | At fixed calls, compact won every counter-off pair on hashed materials and asteroids. It lost every pair on unique geometry and strict UI. Ordinary plan frames also paid when disabled. | Require independent equivalence, recovery against the unchanged control, and gains after selection, worker merge, scratch, tails and splitting on representative mixes. Reverse the priority if those costs consume the saving. |
| Retain fixed-order batching. Defer a general geometry key or search for the fewest draws. | On disjoint unordered triples, reordering at fixed calls helped. Equal-state opaque and UI forbid that order. The key was a dense integer. | Test real key construction and equality, sparse handles, locality, overdraw, effects and multiple workers at fixed capacity, then vary capacity at fixed order. Require a completed-frame gain including tails. |
| Keep the whole-partition test as a feasibility check. Defer a new scheduler and dense graph representation. | Only one original overlay opportunity. Two kinds of overwrite and an observable clear defeat merging. No timing of candidate schedules. | The separate [adjacency comparison](../../TODO.md#pass-adjacency) must improve frames with actual barriers and lifetimes. Time graph representations only if planning is then material. |
| Keep full per-view rebuilding as the control. Defer incremental order maintenance. | All 2,736 results matched, with 126,679 shifted rows and two invalidations invisible to the description log. No timing of maintenance. | First [isolate extraction and publication](../../TODO.md#flecs-extraction-and-revision-costs). Then require sparse complete deltas and lower total costs than rebuilding at equal selections, uploads and reader lifetimes. |

## What has to be preserved

**Legality.** Given a versioned program, selected outputs, effects and
fixed binding, expand each proposed execution back to the original
occurrences. Preserve required order, multiplicity, read sources, event
order, identities and exit values. Validate the original program before
culling. Follow data backwards for liveness and preserve explicit paths
through dead steps. Protect old readers at reused locations. Neither
equal payloads nor the final image certify this.

**Capability.** For a legal trace, can this renderer encode it with
these bindings, cuts, counts and supported commands? Three indivisible
instances exceed capacity two even with a safe order. Two inputs with
different owners can share a draw using separate selections while the
experimental header requires one array. An ordering cut alone issues no
GPU barrier.

**Policy.** Choose among admitted orders and partitions. VRX uses the
smallest ready group ID and phase-specific rules. It may keep A B A
even when A A B is legal. A reusable plan fixes a schedule for its root
choice. A physical pass may continue only at a compatible adjacency.
Changing one of these choices requires a separate comparison.

**Performance.** Charge the work that finds and constructs the answer,
including preparation and validation. Count original inputs, recorded
headers, selections, instances, commands and passes separately. Measure
frame delivery, device execution, tails and retained storage. A legal
order with fewer commands need not minimize any of those costs.

## 9B.1 — Work equivalence

I checked [the reference](../../vendor/vrx/tests/work/reference.c) against
the [worked cases](../work-model.md#checks-for-an-independent-reference)
and ran the [isolated package](../data/vrx-9b/checks/work.log.gz).
The reference enumerates permutations and record cuts, replays tagged
cells and checks batches against a capability profile. It does not use
the compiler to pick a schedule or orient storage conflicts. Bounds
include five operations, six versions, four cells per version and eight
expanded records. A cycle through unused work is still invalid.

- The ten groups include 1,364 declaration layouts and 25 faults. Of
  7,011 compiler comparisons, 2,792 were invalid, 1,662 unsafe, 412
  unsupported and 2,145 feasible. Among feasible comparisons 154 used
  one extra batch, none above the minimum **at the chosen order**.
  Counts include repeated declarations. In partial shared replacement
  the chosen order costs four batches and another safe order costs three.
- For a fixed sequence of compatible records and a count limit, take
  the longest permitted prefix up to a mandatory break. An optimal
  first batch can extend to this cut by consuming whole later batches
  and possibly shortening one at a legal gap. The suffix stays valid.
  This argument requires hereditary compatibility and no new constraints
  on the shortened batch. It gives no global ordering rule or solution
  for arbitrary alignment, directional copy or pass constraints.
- In the [two-writer case](../work-model.md#two-writers-sharing-one-location)
  P A Q B and Q B P A protect both readers. VRX rejects an ambiguous
  shared binding at graph or plan setup. Supplying the chosen direction
  as a semantic edge would hide this admission difference. Conversely,
  an equal-valued replacement before an old read preserves exit bytes
  and loses the source. Check the [public version](../../vendor/vrx/tests/equivalence/graph.c)
  even where T2 operands cannot distinguish names.

The [VRX decoder](../../vendor/vrx/tests/equivalence/decode.c) follows
actual uploads, geometry, bindings, bases, records, groups and actions.
The two production modes share ordering code. Agreement between them
alone could miss an illegal move. The symbolic shaders expose maxima
and a distinct effect. The fixtures have unique sequences, direct
definitions and distinguishable operands. They do not reconstruct
arbitrary version aliases, indirect execution, pixels or races.

### A moving interval exposed a false minimum

At `9a96a38` the [fixture mapping](../../vendor/vrx/tests/equivalence/compiler.c)
put the interval break on the marked operation. For same-geometry
materials `A1 | B2 A3`, unordered within intervals, the renderer can
emit `1 | 3 2`. The old mapping also admitted `[1 3][2]`. The
[counterexample](../data/vrx-9b/checks/counterexample.log.gz) from the
unmodified mapping plus this input gave two calls and three partitions.
The true minimum is three calls across two orders, one partition each.
The converse error forbids joining 3 and 2 after depth sorting inside
their own interval.

[Sorting](../../vendor/vrx/src/rendering/compiler/sort.c) already preserves the
interval end for [batching](../../vendor/vrx/src/rendering/compiler/batch.c).
The comparison now derives required cuts independently from the original
sequence and record counts, intersects the legal masks and ranks the
survivors. This works because every draw in these phases is live and no
scheduled copy intervenes. Keep per-operation breaks for isolated steps.
A future mixed fixture must recover the interval transitions of each
expanded trace. The work API and renderer required no change.

| [Verified scope](../work-equivalence.md#batch-counts) | Legal streams | Above minimum | Expected rejects | Faults detected |
|---|---:|---:|---:|---:|
| Original explicit and fresh | 150 | 36 | 60 | 120 |
| With plans | 240 | 54 | 88 | 180 |
| Private producer including plans | 330 | 45 | 88 | 216 |
| [Current production comparison](../data/vrx-9b/checks/equivalence.log.gz) | 252 | 57 | 88 | 186 |
| Current private comparison | 342 | 48 | 88 | 222 |

Every [previous row matched](../data/vrx-9b/checks/identity.log.gz).
Two explicit controls add three layouts × two modes each. Removing
the real cut fails all six times in each build. The three additional
nonminimal streams are deliberate reference calls. All nine optimized
production misses remain unordered A B A. At capacity two it needs two
calls, whereas the equal-state opaque tie and strict UI require three.
This is a demonstrated opportunity for the [ordering experiment](#order-and-capacity),
with no timing from the bounded tests.

## 9B.2 — Early draw grouping

### Controls and timing

I [replayed](../data/vrx-9b/checks/replay.log.gz) the original checks
and separately [recalculated](../data/vrx-9b/checks/recomputed.log.gz)
from the [sweep](../data/vrx-9b2/sweep/time.log.gz),
[counter-off repeat](../data/vrx-9b2/repeat/time.log.gz) and
[singleton order](../data/vrx-9b2/order/time.log.gz) logs. These are
archived active experiments, 456, 256 and 48 timed processes respectively.
The new [analysis](../../benchmarks/external/grouping_review.py) imports
no runner code. It aligns all 207 host and device records per process and
compares physical counts and bytes frame by frame for the contrasts
below. The disabled repeats and shared checks later in this report are fresh.

- Ryzen 7 7800X3D, Linux 7.3.0-27, GCC 15.3 `-O3` release controls,
  SDL 3.5.0 on X11, Vulkan 1.4.357, RTX 5080 driver 620.85.02.
  One recording worker, resident geometry, offscreen, one pass, one
  render group on graph paths. These trials cannot measure a better
  inter-group schedule. No controlled clocks or desktop load.
- Drop cold frame 1 and warm frames 2–5. For frames 6–106 compute
  continuous host FPS as 101 divided by the wall window through final
  drain. Device FPS uses the sum of completion intervals. Process CPU
  includes other threads and drain. GPU time covers transfers and
  rendering. Use the other 101 frames for individually drained latency,
  adding preparation per frame. Nearest-rank P95 and P99 are samples
  96 and 100 in sorted order. Tails have few observations.
- Times below are µs. Take medians across process rates, P50s or named
  percentiles. Use ratios **within** matched run, path and backend
  before summarizing ratios. Two sweep orders and four confirmation
  orders support descriptive ranges only. The sweep counts
  draws. The repeat removes native draw counters after separate audits.
  Setup, plan creation and initial scratch reservation are outside.
  [Measurement details](grouping.md#timing-and-checks) include exclusions.

**Correctness controls.** The [producer](../../vendor/vrx/tests/grouping/producer.h)
must establish unique sequence order across workers and cut intervals
before distribution. Concatenation fails for interleaved or scattered
lists. Local ordering within a [header](../../vendor/vrx/tests/grouping/early.h)
cannot prove the global invariant. Retain each selection and range,
including repeated addresses and gaps. With capacity two, counts 1 and
3 must yield local IDs `0 0 | 1 2`. The variant's reference mode emits
per header subject to capacity. Its output is also checked against the
original draws.

The [shader](../../benchmarks/external/grouping.vert) derives the expected
ID from the address and expects local ID zero. A coordinated change of
both could pass that check. The separate [audit](../../benchmarks/external/grouping.c)
orders original tuples independently, follows T2, checks all four words,
effective matrices and cuts, corrupts address, sequence and local ID
separately, then restores before submission. The [harness](../../benchmarks/external/main.c)
also checks storage download and complete images against the respective
upload and strict SDL reference. The archived [probe logs](../data/vrx-9b2/sweep/audit.log.gz)
record outcomes without the pixel arrays. Replay checked 243, 71 and 14 audit
cases. Probes sampled frames 1 and 4 or seven asteroid frames including
wraparound. Timings did not revalidate every pixel. Active frames have
one instance per input, one fixed array and 64-byte stride. Multi-instance
splits, multiple owners and worker merge have bounded correctness evidence
only. Repeated prefix scans in [early_fill](../../vendor/vrx/tests/grouping/early.h)
can cost quadratic work when a long list repeatedly splits.

### Recording at fixed order and calls

10k hashed inputs, 256 materials, explicit Vulkan, identical logical
IDs, 256 draws, 11,428 B T2 (11,432 on graphs), 257 requests, 800,000
useful bytes in one copy. Header count and call count coincide only in
the compact row. The [checks](../../benchmarks/external/grouping.py)
compare digests on audited frames within the same path.

| Method | Pack | Count + scatter | Record excluding distribution | Ready | Compile | Ready + compile | Process CPU | GPU | Host FPS | Drained P99 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Ordinary | 13.8 | 0 | 144.2 | 239.8 | 114.1 | 355.9 | 419 | 43.3 | 2,384 | 557 |
| Staged single packets | 15.1 | 21.7 | 152.8 | 270.5 | 116.1 | 387.8 | 449 | 43.2 | 2,225 | 634 |
| Linear runs | 14.5 | 2.3 | 233.9 | 332.6 | 230.3 | 564.5 | 630 | 43.3 | 1,587 | 834 |
| Compact after distribution | 14.3 | 21.7 | 19.1 | 134.0 | 33.4 | 167.7 | 228 | 43.5 | 4,384 | 365 |

Ready includes projection and begin. Count and scatter are nested in
recording here. Compute totals before percentiles. Validation was
24.4 → 24.3, device FPS 2,388 → 4,398 and drained P95 516 → 318 for
ordinary → compact. The device completes frames more frequently while
spending about the same GPU time on each. Preparation and compilation
explain the change. The graph comparison includes per-frame checking
of fewer headers while retaining original ranges. Fresh / reused Vulkan
compilation went from 792 / 680 to 109 / 123. Plan reuse lost its lead. Host FPS
for explicit / fresh / plan went from 2,191 / 821 / 905 to
3,633 / 2,820 / 2,672 on SDL and 2,384 / 849 / 941 to
4,384 / 3,237 / 3,096 on Vulkan.

**Attribution limit.** Distribution by itself lost time. The staged
and compact arms each spent 21.7 on distribution, with differences
of 134 recording and 83 compiling. [grouping_record](../../benchmarks/external/grouping.c)
assigns original sequence `j` to a staged ordinary packet, but physical
rank `i` to a grouped header with separate logical members. This also
changes the compiler's sequence restoration and subsequent ordering
work. The contrast estimates the whole representation change. To price
sharing alone, compare identical preordered member records at one per
header and many per header in the **same** build with the same rank,
checks and physical output. The singleton geometry study below keeps
the header count fixed while changing order and capacity.

**Storage.** With n members, g headers and o odd-sized groups,
`12n + 88g + 4o` for 10,000 / 256 / 154 gives 143,144 B versus
800,000 B occupied T1, down 82.1%. A singleton costs 104 B versus
80 B. Two 16-byte arrays save 311,808 B, producer scratch adds
122,048 B and 160,000 B of frozen selections remain. Retained capacity
fell 1,621,836 → 1,432,076 B (11.7%). The worst-case arena remains.
The separate working peak was 2,100,788 → 1,132,124 B. Neither
measure covers all allocator, driver and cold plan costs.

| Counter-off compact / ordinary | Pairs | Host FPS range | Drained P99 range |
|---|---:|---:|---:|
| One material, explicit | 8 | 1.910–2.046 | 0.564–0.723 |
| Hashed 256 materials | 24 | 1.623–3.918 | 0.309–0.807 |
| 50k clustered asteroids | 24 | 1.504–3.067 | 0.343–0.761 |
| Unique geometry | 24 | 0.874–0.976 | 0.952–1.172 |
| Strict UI | 24 | 0.902–0.987 | 0.935–1.399 |

A known run avoids unnecessary distribution. Sorted 256-material Vulkan
explicit reached 4,770 linear versus 4,400 compact. On hashed input
linear instead wrote 1.04 MB. For asteroids, linear / compact had
2,000 / 1,000 median headers, 12 / 129 distribution, 1,635 / 1,716
ready and 485 / 475 FPS against ordinary 296. Both transfer 4 MB.
Calls vary at wraparound. Graph paths do not consistently favor one.
These inputs establish no universal crossover. The strict loss applies
to these singleton runs. Strict order still permits sharing compatible
neighbors where a legal cut allows it.

### Order and capacity

In the [singleton build](../../benchmarks/external/grouping.sh) keep
10k headers, 1,040,000 B T1, 10k selections, one 800 kB transfer and
3,333 disjoint A B A triples plus one input. Each triple uses its own
dense mesh pair. Only unordered work permits the tested permutation.

| Explicit Vulkan | Calls | T2 B | Distribution | Replay | GPU | Host FPS | Drained P99 |
|---|---:|---:|---:|---:|---:|---:|---:|
| A B A, capacity 1 | 10,000 | 680,140 | 20.4 | 595 | 201 | 632 | 1,891 |
| A A B, capacity 1 | 10,000 | 520,156 | 26.2 | 552 | 180 | 684 | 1,927 |
| A A B, capacity 2 | 6,667 | 453,496 | 26.1 | 393 | 146 | 813 | 1,482 |

1. At capacity one the [audit](../data/vrx-9b2/order/audit.log.gz)
   shows savings of 3,333 vertex and 3,333 index binds. At 24 B each this explains
   159,984 B exactly. Paired host FPS ratios were 1.101–1.150 SDL and
   1.069–1.090 Vulkan including key preparation. Vulkan median P99 rose.
2. At fixed A A B, capacity two saves 3,333 base/draw pairs × 20 B.
   Ratios were 1.169–1.205 SDL and 1.156–1.206 Vulkan. Requests also
   fall 10,001 → 6,668 as tables change. This measures the downstream
   effects of fewer calls, including validation and replay.
3. At fixed A B A, raising capacity leaves calls and T2 unchanged.
   Median ratios were 0.989 SDL and 1.000 Vulkan. Comparing the main
   mesh sweep directly with ordinary would mix order, headers and calls.

### Historical controls

[Runs and bins](grouping.md#permanent-controls) permit renumbering or
matrix relocation. The binned material case retains only 256 selections
and 20,480 B of T1. It cannot replace the ID-observing path. The earlier
[9.6](integrated-9.md#permanent-external-comparisons), [12.4](../data/vrx-12.4/after/graphs/)
and [unchanged control](../data/vrx-9b2/before/graphs/) gave respectively
2,305 / 5,174, 2,433 / 5,442 and 2,469 / 5,353 explicit Vulkan host
FPS for runs / bins. The last series includes sequential bgfx at 4,178.
[Direct Vulkan and SDL](../data/vrx-9b2/before/core/) reached 7,044
and 5,301. These describe the weaker workload. Active and permanent
builds differ, so use within-build contrasts for attribution.

Replay covered 570 rows per build across graphs, core, threads and
scale, both disabled vs control and control vs 12.4. Exclude eight
threaded rows with variable binds and two unmatched scale rows.
The [original rechecks](../data/vrx-9b2/pairs/) reversed the three
thread losses (1.011–1.020 host FPS ratios). Those measurements cover
ordinary packets. They say nothing about parallel active grouping.

## Disabled regression

I repeated the [five disputed inputs](../data/vrx-9b2/pairs/stages.txt)
without diagnostic clocks using the retained ordinary executables.
The [manifest checks](../data/vrx-9b/checks/symbols.log.gz) matched
[unchanged](../data/vrx-9b2/checks/old.sha256) and
[disabled](../data/vrx-9b2/checks/new.sha256) binaries and layers.
Same machine and protocol as above. The source difference between
those builds is the [private compiler variant](../../vendor/vrx/tests/grouping/compiler.patch).
Neither receives grouped inputs. The automatic repeated case includes
geometry transfers. Its 1,460,000 B over three regions stay fixed within
the pair. Compare each input only against its own control.

I ran [20 adjacent pairs](../data/vrx-9b/pairs/), then
[20 control pairs](../data/vrx-9b/self/) using the unchanged executable
on both sides. Each series includes probes before timing and reverses
case and executable order on even repetitions. The historical ordinary
and [instrumented](../data/vrx-9b2/pairs/stages/) comparisons remain
separate. Each entry is the median of four within-order ratios,
second / first. Below 1 favors the second build for time, above 1
for FPS. [Individual values and ranges](../data/vrx-9b/checks/recomputed.log.gz)
include process CPU, device throughput, GPU time and drained P99.

| Ordinary input | Historical FPS | New FPS | New compile time | Same binary FPS | Same binary compile time |
|---|---:|---:|---:|---:|---:|
| SDL automatic repeated, plan | 0.9764 | 0.9832 | 1.0326 | 1.0015 | 1.0008 |
| SDL resident materials, plan | 0.9842 | 0.9811 | 1.0317 | 1.0032 | 0.9949 |
| Vulkan resident materials, plan | 0.9847 | 0.9788 | 1.0216 | 1.0052 | 0.9993 |
| Vulkan resident materials, fresh | 0.9906 | 1.0063 | 1.0129 | 0.9965 | 1.0034 |
| Vulkan asteroid bins, fresh | 0.9693 | 0.9947 | 1.0285 | 1.0265 | 0.9583 |

**Block adoption on the plan result.** Compile P50 rose in all 24
ordinary plan pairs across the two series and all 12 diagnostic plan
pairs. Host FPS fell in 22 of 24 ordinary pairs. Fresh Vulkan materials
also spent longer compiling, but the throughput loss reversed. Time
changes do not map one-to-one to continuous rates. The three plan cases
give new median compile penalties of 2.2–3.3%, with unchanged counts,
transfers, T1, T2 and peak working bytes. Same-binary median compile
ratios for these plans stayed within 0.6% of one.

The [diagnostic boundaries](grouping.md#disabled-costs) localize added
work across resolution and join (1.017–1.036), partition and schedule
(1.013–1.030) and allocation including freezing selections
(1.069–1.119). These are ranges of paired medians for the three plans.
Allocation starts near 15–21 µs. Its relative change cannot explain
the whole loss. Ordinary loops now handle optional member lists.
[Symbol sizes](../data/vrx-9b/checks/symbols.log.gz) also changed,
including `vrx_instantiate` (0x1193 → 0x126f bytes) and
`vrx_allocate_tables` (0x882 → 0xa6d). Command validation kept length
0x21d3 and moved. Neither source inspection nor these timings isolate
one branch or separate layout effects.

**Keep the asteroid case open as a control.** The original 1.139
validation ratio became 0.998 with diagnostics and 1.006 on the fresh
ordinary build comparison. The same-binary validation ratios span
0.806–1.099. The original spike did not repeat reliably. This case is
a fresh graph. It gives no estimate for a binned asteroid plan.

These cases were selected after observing losses. Four orders, one
machine and separate blocks for same-binary repeats limit inference.
Before adoption, interleave identical-binary controls and isolated
producer builds on the same inputs with fixed affinity, repeated link
layouts and both build orders. Compare raw compile stages and delivered
frames against control variation, then repeat the wider ordinary
matrices. Check validation on the asteroid case without diagnostic
instrumentation first. A persistent loss on unused paths outweighs
selective gains. Keep this gate in [renderer priorities](../../TODO.md#renderer-performance-priorities).

## 9B.3 — Untimed feasibility

### Contiguity

Given a **validated live DAG for one storage choice**, a partition has a
contiguous execution exactly when its cross-block graph is acyclic.
Every witness orders the blocks. Conversely restrict an original
topological order to each block and concatenate in quotient order.
Internal edges hold by restriction, all crossing edges by construction.
Validate internal cycles before clearing the diagonal of Boolean
`Pᵀ A P`. With 0 → 1 and 2 → 3, either {0,3} or {1,2} can be kept
together alone. Requiring both produces opposite block edges. Testing
each block in isolation fails. Unioning exclusive storage directions
can also manufacture a cycle.

I checked the [permutation, sparse and Boolean tests](../../vendor/vrx/tests/work/blocks.c)
and counted witnesses independently in [Python](../../benchmarks/external/grouping_review.py).
Start with each permutation, choose any subset of its compatible
forward edges and cut it at every subset of gaps. Deduplicate by edge
set and unordered set of block bit masks. This reverses the C
[generator](../../vendor/vrx/tests/work/partitions.c), which starts from
graphs and partitions. For n = 1…5, feasible counts were
1, 4, 38, 786 and 33,742. Total **34,571** out of
Σ 2^(n(n−1)/2) × Bell(n) = **54,253**. Weighting legal graph/order
counts by Bell(n) gives 512,617 orders tested, with 158,851 contiguous.
Forward numberings give no workload frequencies. The sparse
method buckets by source block and marks destinations to deduplicate
arcs in linear work. With k blocks, dense multiplication and closure
take order n²k + nk² + k³ and quadratic space.
The [bounded implementation](contraction.md#three-independent-checks)
establishes agreement only. There is no measured planning bottleneck.

### Application to VRX

The [plan experiment](../../vendor/vrx/tests/models/adjacency.c) starts
from published live edges, checks expected reasons and scopes, searches
orders and asks the production pass rule about candidate steps. It
does not independently derive all dependencies from resource declarations.
The [twelve results](../data/vrx-9b/checks/models.log.gz) reproduce the
[original plan evidence](contraction.md#renderer-counterexamples).

- Scene alone uses group 2. With overlay, 2 3 1 → 3 2 1 keeps IDs,
  orders generation before consumption and permits two passes → one.
  Generation must be synchronized before the merged render pass.
  A scope mask gives no barrier count. Generated vertices span [2,3]
  → [1,3]. Up to 92,160 B stay live earlier, with no demonstrated
  increase in allocation. Making the clear observable still costs two
  passes. The adjacent 32 20 4 chain already uses one.
- An explicit bridge through a culled load can force 2 → 3. A data
  edge into that dead load alone cannot. For both copy and dispatch,
  8 → 1 protects the old read. Vertex replacement forces 1 → 12 by
  data. Matrix replacement forces it by explicit order with zero stage
  masks. Both need two passes. Omitting one required edge at a time
  gave nine false positives including the bridge.
- Only production order has GPU evidence. The [earlier gains of
  23% / 25%](passes.md#repeat-and-limits) for three draws measured
  merging already adjacent loads. They do not price moving generation.
  A scheduling test needs both orders with merging off and on on both
  backends, fixed IDs and roots, actual barriers, copy cuts, rounded
  transient lifetimes, pin and retirement checks, complete images and
  buffers, observable effects, peak overlap, planning cost and frame tails.

### Ordered views

[Maintenance](../../vendor/vrx/tests/models/views.c) retracts every
occurrence at the edited slot and inserts visible replacements in
order. Only inserted rows and immediate successors can have new
predecessors, so only their run starts need repair. This relies on
complete changes, fixed intervals and stable unaffected keys. Missing
a revision requires accumulated changes or a rebuild. A set of objects
would collapse repetitions. A single range for [0,3) and [5,8) reads
the gap. A removed B in strict A B A can join the two A runs.

[Rebuilding](../../vendor/vrx/tests/models/rebuild.c) derives from
source slots with stable key passes and independent run comparisons.
It shares the chosen view policies. Across 70 slots, two cameras and
two arrays per camera, 264 insertions + 264 removals + 297 material
edits + 543 replacements gave 1,368 single-slot revisions. These
include 273 equal-valued identity changes and two explicit array
switches. Two readers retained an earlier snapshot across 210 changes.
All 2,736 derivations agreed and 30 mutations failed. With no
description writes, visibility and alpha tie changes each invalidated
one view. Real camera changes can affect many slots.

There were 2,199 insertions, as many retractions and 126,679 shifted
rows versus 150,238 members checked across full results. A shift,
a linear search and an extracted member have different costs. Runs
give no physical draw count. The [historical 10% clustered case](elements.md#flecs-updates)
lost 10.5% / 11.0% completed FPS on SDL / Vulkan including immutable
publication. That result cannot price ordered maintenance. The missing
comparison needs view invalidation, order maintenance, traversal and
reader retention against complete rebuilding at the same bindings,
grouping and transferred bytes. Neither timing study ran here.

## Verification

The [criteria for all three studies](../../TODO-DONE.md#9b-grouping-and-scheduling)
and the [shared checks](../../TODO.md#shared-renderer-checks) passed
for evaluation. This closes the research question at the stated
bounds. Production adoption remains blocked. The work and renderer
library sources, public headers and project definitions match `cc82332`. The only C change is to the VRX comparison. No execution
boundary, public API, benchmark workload or historical dataset changed.

### Standard controls

The [fresh CPU and GPU log](../data/vrx-9b/checks/bench.log.gz) uses
the [standard boundaries](../benchmarks.md#sources-and-measurement-boundaries).
Ryzen as above, GCC 15.3 `-O2`, CPU test doubles, one warm-up then the
trial with median elapsed time of five, begin through compilation.
The [script](../../benchmarks/external/grouping_review.py) compares
matching scene, worker and mode keys, results, useful bytes, input,
draws, batches, instances, pipelines, materials and requests. All recent
rows also matched buffer, copy, transfer, peak, T1 and T2 counts.

| Fresh / historical median of per-key ratios | Rows | CPU elapsed | Compile |
|---|---:|---:|---:|
| [9B.2 final](../data/vrx-9b2/checks/new-bench.log.gz) | 32 | 1.0134 | 1.0054 |
| [9B.2 unchanged](../data/vrx-9b2/checks/old-bench.log.gz) | 32 | 1.0019 | 0.9970 |
| [12.4](../data/vrx-12.4/checks/new-bench.log.gz) | 32 | 1.0161 | 0.9997 |
| [Original M1](../data/vrx-baseline.csv) | 22 | 0.7855 | 0.7996 |

9B.3 was untimed. The last renderer measures are from 9B.2. For
100k sorted inputs, one worker optimized, elapsed / compile was
2.508 / 0.925 ms now and 3.228 / 1.083 ms at M1. Working peak rose
15,725,164 → 20,800,372 B while three copies totaling 24 MB became
one of 8 MB. Empty elapsed rose 160 → 642 ns. M1 omits backend and
stream begin and excludes sorting from compile. It lacks T1 and
detailed stage and tail data. On RTX, 480,000 pixels matched and
12 GPU timestamps gave a 9,232 ns median versus 8,960 ns in 9B.2.
These short unpaired checks cannot establish speed changes. Only
the disputed disabled comparisons warranted fresh paired measurements.
Production compilation, replay and synchronization are unchanged.

### Reproduction and exceptions

Run from the root. Use the [active and historical replay commands](../../benchmarks/external/README.md#early-draw-grouping)
and [new pairs and independent recomputation](../../benchmarks/external/README.md#grouping-review).
The [exit record](../data/vrx-9b/checks/status.txt) includes attempts
and the intentional counterexample. The [archive check](../data/vrx-9b/checks/published.log.gz)
replayed the new pairs and matched the recalculated output byte for byte.
Checks below are fresh.

- [Isolated C11 and Bake](../../vendor/vrx/WORK.md#build-and-test)
  passed with matching source and archive output, also checked with
  Clang 19. Run `bash vendor/vrx/tests/run.sh` separately with
  `--equivalence` and `--models`. Both [sanitized comparisons](../data/vrx-9b/checks/sanitized.log.gz)
  reproduced the normal output using the same sources and defines with
  `-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer`.
- [Recursive build](../data/vrx-9b/checks/recursive.log.gz) via
  `bake rebuild -r`, [Flecs build](../data/vrx-9b/checks/flecs-build.log.gz)
  via `bake rebuild benchmarks/flecs`, [524 correctness frames](../data/vrx-9b/checks/flecs-check.log.gz)
  via `bake run benchmarks/flecs -- check`, [both example backends](../data/vrx-9b/checks/examples.log.gz)
  via `bash examples/smoke.sh` and `bash benchmarks/run.sh --gpu` passed.
- [Warnings-as-errors renderer suite](../data/vrx-9b/checks/gpu.log.gz)
  via `bash vendor/vrx/tests/run.sh --gpu` passed both pass policies,
  images, buffers, corruptions and Vulkan recovery. Eight placements
  in both modes passed via `--placement` on [RTX](../data/vrx-9b/checks/rtx.log.gz)
  and [RADV](../data/vrx-9b/checks/rad-default.log.gz).
  [Forced X11](../data/vrx-9b/checks/radeon.log.gz) failed to create
  the Radeon swapchain. The same test passed with
  `env -u SDL_VIDEO_DRIVER VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json bash vendor/vrx/tests/run.sh --placement`.
  No Radeon X11 presentation or performance conclusion follows.
- [Static checks](../data/vrx-9b/checks/final.log.gz) cover installed
  headers, dependencies, public consumer includes, standalone headers,
  Doxygen, `bash format.sh --check`, shell syntax, shader validation,
  23 external tests and strict mypy 2.5.0. The first Doxygen attempt
  lacked the section link. Separate module roots resolved two files
  named `samples.py`. All external and Flecs tools and the
  [previous strict targets](../data/vrx-9/integrated/checks/all-static.log.gz)
  passed. An [additional wildcard check](../data/vrx-9b/checks/static-final.log.gz)
  beyond those targets reports 12 untyped definitions or calls in
  GPU-driven `run.py` and `audit_updates.py`, unchanged since
  `23b318a`. This remains a separate limitation outside 9B.
