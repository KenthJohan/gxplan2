# Work graph compilation consolidation

[Milestone 23 design](../work-graph-compilation.md) ·
[Caller audit criteria](../work-graph-compilation.md#4-close-the-migration) ·
[Checks and measurements](../data/vrx-23/closure/checks.txt)

The comparison runs from `ea437e334429be8ad7091dcfe276a11300f74ffb`
(Milestone 22) to `fb37504313eadb4b9e0a217daab655cb114e6e00` on
`work-model`, 2027-01-01. Step 4 changes documentation and retains
evidence. The production, test and probe sources match Step 3 exactly.
All changes below are cumulative. The [state](graph-state.md),
[portable driver](graph-driver.md) and [renderer](renderer-graph.md)
reports isolate the three implementation changes.

**Outcome.** The four entry paths now use one graph lifecycle. The
independent comparisons preserved public behavior and command streams.
This costs linked code and more temporary memory on small Work inputs.
Complete bridge builds changed less than 0.2% despite a slower live sort.
The [frame measurements](#paired-completed-frames) show some repeated
losses that compilation time alone cannot explain.

## Ownership and deletions

At the control, each caller could start a sort or rewind its own graph.
Now the only production calls to the full and live sorts, choice restore
and trial rollback are in [one typed C11 driver](../../vendor/vrx/src/work/graph/compile.h).
Its two instantiations share [state](../../vendor/vrx/src/work/graph/state.h)
and [traversals](../../vendor/vrx/src/work/graph/traversal.h). The driver validates
all declarations before culling, closes each choice over data, bridges
explicit paths, applies storage rules and stages an accepted order.
The [fixed-order batch scheduler](../../vendor/vrx/src/work/scheduling/prefix.h)
and [exchange search](../../vendor/vrx/src/work/scheduling/exchange.h) are unchanged.
See the [rollback and failure paths](../work-graph-compilation.md#state-and-control-flow).

The paths below use the [current private names](../../TODO-DONE.md#242-name-functions-for-the-work-they-perform).
Measurements and reproduction commands retain the symbols at the measured revisions.

| Entry to `work_graph_compile` | Domain facts and use of the accepted order |
|---|---|
| [`work_compile`](../../vendor/vrx/src/work/compiler/compile.c) → [`work_prepare_schedule`](../../vendor/vrx/src/work/compiler/prepare.c) | Sorted `size_t` ranks make name order dense. Resolve every cell, including omitted reads. Seed events and exit writers. Imports can supply all outputs of an empty plan. Combine semantic pairs before cycle diagnosis and after projection. Stage just that prefix. [Exchange and batches](../../vendor/vrx/src/work/compiler/batch.c) retain the graph through lifetime repair and emission. |
| [`vrx_graph_build`](../../vendor/vrx/src/rendering/constraints/projection.c) → `build_single_projection` → `vrx_build_render_projections` | Use 32-bit declaration indices and stable work IDs. Keep parallel arcs through cycle diagnosis. Publish a reduced copy of live ID pairs, borrowed groups in schedule order and [lifetimes](../../vendor/vrx/src/rendering/constraints/lifetimes.c) by byte, mip, layer and aspect. |
| [`vrx_lower_graph_schedule`](../../vendor/vrx/src/rendering/compiler/lower.c) → `vrx_build_compact_schedule` → `build_single_projection` → `vrx_build_render_projections` | After [`vrx_recording_join_inputs`](../../vendor/vrx/src/rendering/recording/declarations.c), request only indices and outgoing explicit order cuts for copies. Lower and free these steps. Grouping, device limits, packet emission, validation and retirement stay in rendering. |
| [`vrx_plan_compile`](../../vendor/vrx/src/rendering/compiler/execution.c) → `build_execution_plan` → `vrx_build_render_projections` | Submit every captured root set together. Each [projection](../../vendor/vrx/src/rendering/constraints/projection.h) owns both views. After all succeed, derive physical passes, transient bounds and synchronization. Reuse borrows the selected steps directly. |

**Deleted owners.** The combined portable step and node, `vrx_node_t`,
`vrx_arc_t`, both sets of topology fields, `work_link`, `vrx_graph_link`
and the bridge callback are gone. So are `work_schedule`, `work_project`,
`work_store`, its direction stack and repeated adjacency rebuilds.
Rendering lost its order routine, `vrx_graph_cull`, `vrx_graph_select`,
`vrx_graph_reaches`, manual checkpoints and rewind, choice loop, live
pair and copy-edge walks, two parallel result arrays and publication
counter. `vrx_build_render_projections` supplies rules and releases scratch. No
migration switch, old source unit or alternate production path remains.
The [Bake project](../../vendor/vrx/project.json) and standalone test
builds still pick up the same C translation units. The new private
headers instantiate their algorithms at the two call sites.

**Why the rules differ.** [Cell storage](../../vendor/vrx/src/work/compiler/storage.c)
can propose either safe direction for two overlapping writers. It must
protect readers, honor entry and exit, and account for reads before
writes in the same step. Work saves alternatives and pops one only on
a blocked trial. [Rendering](../../vendor/vrx/src/rendering/constraints/dependencies.c)
requires proof from terminal ownership, ancestry or a live path.
Its pending-pair loop propagates writer and reader protections without
sorting or undoing. A pass without progress rejects ambiguity.
A version's inheritance walk and the lifetime sweep operate on ranges.
Neither orders work. Phase order crosses omitted groups, data alone
cannot create a copy cut, and reducing renderer arcs early changes the
[cycle witness](specialization.md#graph-projections) from A/B to A/C.

## Caller verification

| Control | Result |
|---|---|
| [Work observations](../data/vrx-23/state/observations.log.gz) | GCC and Clang matched all 19,441 calls, diagnostics, operands, lifetimes, retained bytes, events, cuts and replay. The original driver also matched. The new collision and nested-search assertions reuse existing inputs. The independent reference, decoder and 16 faults per policy remain intact. The separate partition check agreed on 54,253 cases. |
| [Policies](../../vendor/vrx/tests/work/policies.c), [regions](../../vendor/vrx/tests/work/regions.h), [batch](../../benchmarks/vrx/cpu/work-batches.c) and [planner](../../benchmarks/vrx/cpu/specialization.c) probes | Use dense ranks. Classes borrow the queue and region membership borrows pending counts only after storage succeeds. Four policies still use the same inputs. Prepared scoring and emission preserved 64 and 576 batches for widths one and 17. |
| [Graphs](../data/vrx-12.4/cpu/before-graph.txt) and [plans](../data/vrx-23/renderer/plans.txt) | Matched 932 + 19 live and 23 + 20 rejected projections with current fixtures on both sides. All 990 original lines survive. Two revisions each add the repeated A after A, B, empty and a rejected fourth choice. Fresh and retained views agree, including declaration indices, copy cuts, reasons, lifetimes and exact diagnostics. |
| [Driver](../../vendor/vrx/tests/work/driver.c), [faults](../../vendor/vrx/tests/work/allocations.c), [arrays](../../vendor/vrx/tests/arrays.c) and [reuse](../../vendor/vrx/tests/reuse.c) | Added independent 32-bit staging and discard, all positive allocation failures across ten storage choices, bridge relocation and failed growth, and failure of the second compact allocation after inspection. Kept the parallel-edge rewind check. The previous plan remained usable. One declaration pass, two root, hazard and lifetime calls for two choices, none per reused frame through 10k draws. |
| [Renderer runner](../../vendor/vrx/tests/run.sh) and [six headless controls](../data/vrx-22/native/) | Each SDL and Vulkan production, exchange and selection report matched its own fresh and archived control. Each passed 384 legal streams, 88 expected rejections, 234 correctness faults and 99 count faults. Grouping and compact variants matched. No case removed. |
| [Projection clocks](../../benchmarks/vrx/cpu/projection-times.c), [plan setup](../../benchmarks/vrx/gpu/graph/setup.h) and [temporal replay](../../benchmarks/vrx/gpu/temporal/replay.c) | Verified linked boundaries. The paired setup fixture observed one build, two schedules and nested lifetime timing. [SDL](../data/vrx-23/closure/sdl-burst-full-0.log.gz) and [Vulkan](../data/vrx-23/closure/vulkan-burst-full-0.log.gz) each held two structural builds across 544 image checks. No scheduling comparison. |

The old field names and hook spellings in the [runner](../../benchmarks/vrx/cpu/specialization.sh)
apply only to the exported control. Each revision compiles its own
projection timer. Keep the [historical batch fixture](../../benchmarks/vrx/cpu/batches.sh)
with its combined node layout and the [pinned package comparison](../../benchmarks/tools/check-specialization.sh)
with its original revisions. No compatibility code enters VRX.

## Source and linked size

All files under each VRX directory, including test scripts. Work and
renderer graph are subsets. The probe row counts the eleven changed
files under `benchmarks/vrx`.

| Source | Control lines / B | Final lines / B | Change lines / B |
|---|---:|---:|---:|
| Production | 13,574 / 516,767 | 13,804 / 524,805 | +230 / +8,038 |
| Work | 1,161 / 37,328 | 1,465 / 47,649 | +304 / +10,321 |
| Renderer graph | 1,246 / 45,927 | 1,167 / 43,432 | −79 / −2,495 |
| Tests | 25,765 / 1,073,060 | 26,138 / 1,086,698 | +373 / +13,638 |
| Work tests | 4,958 / 171,324 | 5,194 / 179,150 | +236 / +7,826 |
| Probes and scripts | 960 / 42,515 | 965 / 42,554 | +5 / +39 |

Optimized linked `.text`, bytes. GCC except where noted. Test links
include production code and cannot be added to the production rows.

| Link | Control | Final | Change |
|---|---:|---:|---:|
| Work consumer, GCC / Clang | 14,726 / 14,730 | 17,830 / 17,226 | +3,104 / +2,496 |
| Renderer core without device backends | 133,446 | 135,366 | +1,920 |
| Work comparison, each revision's tests, GCC / Clang | 89,600 / 118,999 | 92,888 / 121,886 | +3,288 / +2,887 |
| Work comparison with current assertions, GCC / Clang | 89,856 / 119,223 | 92,888 / 121,886 | +3,032 / +2,663 |
| Allocation sweep, GCC / Clang | 16,326 / 16,394 | 19,366 / 18,890 | +3,040 / +2,496 |
| Independent 32-bit driver test, GCC / Clang | Absent | 7,408 / 7,376 | New test |
| Graph / expanded plan tests | 163,078 / 152,710 | 164,998 / 154,630 | +1,920 each |
| SDL production / exchange / selection tests | 194,526 / 196,158 / 198,206 | 196,446 / 198,078 / 200,126 | +1,920 each |
| Vulkan production / exchange / selection tests | 220,046 / 221,694 / 223,806 | 221,966 / 223,614 / 225,726 | +1,920 each |

Typed instantiations share source and can emit separate machine code.
GCC estimates for individual stack frames rose from 320 to 352 B in
`work_compile` and 288 to 320 B in `vrx_graph_project`. These estimates
do not establish peak stack.

## Traversals and heap

For V nodes and E arcs, Work orders the full structure once and live
work once per attempt in O(E + V log V), with O(V + E) graph storage.
Each order resets V nodes, counts active arcs and seeds the heap.
This adds a reset in rendering.
One reverse pass closes over data. Each explicit bridge search or live
reachability query visits at most V nodes and E arcs. Only multiple
choices save a full order. Restoring it copies V indices, clears V live
flags and unlinks the appended suffix. No traversal runs on plan reuse.

Portable Work adds one seed pass over operations and exit cells and
still sorts and combines semantic pairs twice. Reindexing costs O(V + E)
per reduction. A trial now undoes just its suffix, keeping bridges and
liveness. Each saved branch uses 24 B here. Search remains exponential
in conflicting pairs. Renderer inspection scans the prefix twice, reduces
P live pairs in O(P log P) and inverts the order once. Compact output
checks outgoing order only on copies. Range and packet representations
stay native.

Positive requests and requested heap bytes from [the allocation probe](../../benchmarks/vrx/cpu/consolidation.c).
Resizing retires the old block first. Temporary peak excludes surviving
results. Peaks need not coincide. No stack, allocator overhead or libc
internals are counted.

| Production boundary | Requests | Maximum temporary B | Maximum retained B |
|---|---:|---:|---:|
| Work, 19,441 calls [before](../data/vrx-23/state/before-costs.log.gz) and [after](../data/vrx-23/driver/after-costs.log.gz) | 308,801 → 325,367 | 880,000 | 639,976 |
| [Inspection](../data/vrx-23/state/graph.log.gz), 955 calls | 14,085 | 589,824 | 1,084 |
| [Compact](../data/vrx-23/renderer/compact.log.gz), 955 calls | 10,149 | 589,824 | 60 |
| Plan setup, 43 calls [before](../data/vrx-23/renderer/before-plans-space.txt) and [after](../data/vrx-23/renderer/after-plans-space.txt) | 1,546 → 1,520 | 7,272 → 7,264 | 7,144 → 7,136 |

A 72 B combined record became a 40 B step and 32 B node. Separating
steps adds a request for a nonempty table. Starting at 16 arcs instead
of eight saves a doubling for larger graphs. Staging dependencies after
acceptance saves one request on 1,645 unsafe calls relative to Step 1.
Cumulatively, temporary peaks rose on 13,246 calls by up to 320 B, fell
on 778 by 96–216 B and matched on 5,417. Every retained Work size matched.
At 10,000 unit events five requests became six. Peak including results
stayed 1,519,976 B. The [four-cell overwrite](../data/vrx-23/state/before-space.txt)
went from 16 requests and 992 B temporary to [17 and 1,312 B](../data/vrx-23/state/after-space.txt).
At 1,024 cells both used 32 and 164,192 B. Range analysis stayed at 26 and
1,976 B. Pairing plan results saved one request on 26 calls and 8 B
retained on all eight successes with unchanged successful scratch.
The smaller plan owner reduced temporary peak on all 35 rejections.

| Whole test process | Positive requests | Zero-size calls | Peak live B including results |
|---|---:|---:|---:|
| Four Work policies | 809,943 → 848,547 | 239,069 → 238,926 | 2,320,000 |
| Allocation sweep | 1,771 → 1,770 | 1,329 → 1,289 | 15,360 |
| New 32-bit driver test | 20 | 0 | 644 |
| Graph | 33,015 | 782 | 1,900,672 |
| Expanded plans | 2,487 → 2,461 | 101 | 15,364 → 15,340 |

All balances returned to zero. At 10,000 events private selection still
uses one extra 160,000 B buffer, 50,000 visits and 140,000 copies.
[Frame arrays](../data/vrx-23/state/arrays.csv) and [joins](../data/vrx-23/state/joins.csv)
matched. Every linked historical allocation sample above matched a fresh run.

## CPU comparison

Ryzen 7 7800X3D, Linux 7.3.0-27 x86-64, logical CPU 4, performance
governor. GCC 15.3 `-O2` without LTO. One warm-up and 101 monotonic
wall-clock samples per case, side and run. Alternate first revision.
The [20 graph shapes](../data/vrx-23/closure/projections.csv.gz)
include logical expansion through returned results, excluding checks
and release. Four pairs, then four independent [profile pairs](../data/vrx-23/closure/profile.csv.gz).
The first stage runs from declaration return to hazard return. The second
ends at lifetime entry. Use the corresponding dependency and selection
returns at the control. Sum both intervals per sample before taking medians.
[Planner clocks](../data/vrx-23/closure/planners.csv.gz) cover twelve
pairs each for interleaved cells and ranges, prepared batches and separate
range builds. Reverse inner path order every two interleaved pairs.
The 72 raw files round-trip byte for byte after removing the suite,
pair and side labels and restoring the header.

Times are medians of run medians. Changes are medians of the percentage
change within each pair, so they can differ from ratios of the columns.
All outputs must match. These comparisons have no speed threshold.

| Boundary | Control µs | Final µs | Paired change |
|---|---:|---:|---:|
| Four cells, public compilation through batches | 0.827 | 0.872 | +5.41% |
| 1,024 cells, same boundary | 2,448.88 | 2,472.73 | +0.93% |
| 1,024 words as ranges, interleaved / isolated | 2.054 / 1.072 | 2.220 / 1.072 | +9.08% / +0.47% |
| 8,192-writer bridge, full sort through hazards | 242.00 | 242.81 | −0.55% |
| Bridge, live sort and pair publication | 26.61 | 30.99 | +16.57% |
| Bridge, both stages | 268.64 | 273.91 | +1.12% |
| Bridge, complete inspection / compact | 2,726.17 / 2,674.98 | 2,721.43 / 2,673.78 | −0.07% / −0.13% |
| Fully live chain, inspection / compact | 3,692.27 / 2,700.54 | 3,708.49 / 2,718.72 | +0.40% / +0.69% |
| 100k reads, inspection / compact | 13,702.63 / 5,063.67 | 13,476.31 / 5,146.33 | −1.65% / +0.04% |
| 64 separate writers, compact | 23.98 | 23.97 | −0.42% |

The bridge keeps only two writers. Its live stage rose in both orders
(+17.68% / +15.59%), consistent with resetting all nodes even for sparse
survivors. The clocks include code layout and cannot isolate that reset.
Combined stages changed +2.85% / −0.14%. Fully live chain preparation
through hazards rose 4.83%. The [Step 3](renderer-graph.md#cpu-cost)
increase on 64 separate writers did not recur against the original control.
The four-cell increase persisted in both orders (+4.74% / +6.04%).
The larger interleaved range change nearly vanished in isolation.
Keep that distinction when interpreting sub-microsecond differences.

## Renderer checks

The [warnings-as-errors suite](../data/vrx-23/closure/gpu.log) passed
merged and separate passes on SDL GPU and native Vulkan, corruption
and retry, shader IDs, synchronization, images, buffers and Vulkan
recovery. [RTX](../data/vrx-23/closure/placement.log) and
[Radeon](../data/vrx-23/closure/radeon-default.log) each passed eight
placements in both modes. Both revisions reproduced the [graph audits](../data/vrx-12.4/after/audit/)
byte for byte, including 52 fresh, 52 plan and 48 pass-chain rows,
command streams, tables, retained capacities and output hashes.

The [control](../data/vrx-23/closure/before-smoke.log.gz) and
[final](../data/vrx-23/closure/after-smoke.log.gz) standard CPU runs
matched all 32 cases on result, physical work, peak bytes and T1/T2.
Time covers begin through compilation on the test device. Report the
middle elapsed sample after warm-up, five trials or 101 for two inputs.
Median final/control ratios were 1.008 elapsed and 1.002 compile.
Across 22 keys shared with [Milestone 1](../data/vrx-baseline.csv),
the median elapsed ratio was 0.735.

| One worker, optimized | Milestone 1 | Control | Final |
|---|---:|---:|---:|
| Empty CPU ns | 160 | 521 | 521 |
| Sorted 100k CPU ms | 3.228 | 2.349 | 2.345 |
| Sorted 100k compile ms | 1.083 | 0.906 | 0.887 |
| Sorted 100k peak B | 15,725,164 | 20,800,372 | 20,800,372 |
| Smoke GPU µs / CPU ms including waits | 10.048 / 15.19 | 8.576 / 15.82 | 7.968 / 16.59 |

[Milestone 1](early.md#1-establish-correctness-and-performance-baselines)
omitted backend setup and copied 24 MB in three regions for sorted draws.
Both current arms copied 8 MB in one region. Empty frames remain slower
and the 100k peak remains larger than at Milestone 1. It has no graph
or completed-frame series. Both Bake debug smoke runs matched 480,000
pixels and returned twelve positive GPU timestamps. These paced samples
are too short for performance conclusions.

## Paired completed frames

We used the [graph matrix](../../benchmarks/external/paired_graphs.py)
with temporal scheduling off. It compares all affected routes and
includes two unchanged controls, explicit VRX and sequential bgfx.
The [full integration matrix](../../TODO.md#permanent-external-comparisons)
applies to replay, synchronization or strategy changes. This migration
preserves all three. No direct backend, scaling or threading sweep.

We ran offscreen on an RTX 5080, driver 620.85.02, GCC 15.3 `-O3`,
three slots and one renderer thread. The five scenes have 10k inputs
or 50k for asteroids. The matrix includes strict, resident, automatic
and binned workloads where supported. We matched physical work within
each workload, backend and path across revisions, using the strict VRX
images as reference.
The [runner](../../benchmarks/external/integrated.py) separates image
probes from timing. Each workload uses fresh processes, control first
in the forward order, final first in reverse. Each timed process has
one cold frame, four more warm-ups, 101 continuous and 101 individually
drained frames. Plan definition happens once during setup.

Compare the medians of ratios within a workload and order. The CPU
column divides process CPU through the final drain by 101. Host FPS
uses the same wall interval including preparation. Device FPS uses
successive GPU completion intervals. Compilation, validation and
GPU time use the continuous median. Latency runs from render entry
through device idle, excluding preparation. P99 is the second slowest
of 101. Lower is better for time, higher for throughput.

Replayed both the original and archived [control samples](../data/vrx-23/closure/paired/before/samples.log.gz)
and [final samples](../data/vrx-23/closure/paired/after/samples.log.gz).
The [control summary](../data/vrx-23/closure/paired/before/summary.csv.gz)
and [final summary](../data/vrx-23/closure/paired/after/summary.csv.gz)
reproduced byte for byte. All 113 probes and 226 timed pairs passed.
Images, T2 digests, placement, native work, transfer bytes and recorded
sizes matched. No binding differences. Each VRX row covers 17 workloads
twice. The bgfx row covers eleven twice.

| Final / control | Compile | Validate | CPU | GPU | Device FPS | Host FPS | Drained P50 / P95 / P99 |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDL explicit | 0.995 | 1.004 | 1.004 | 1.000 | 0.999 | 0.999 | 1.000 / 1.008 / 1.010 |
| SDL fresh | 0.992 | 0.994 | 0.996 | 0.999 | 1.005 | 1.005 | 0.996 / 1.009 / 0.999 |
| SDL plan | 1.000 | 0.997 | 1.002 | 1.000 | 0.998 | 0.998 | 0.998 / 0.998 / 1.007 |
| Vulkan explicit | 0.989 | 1.000 | 0.992 | 1.000 | 1.007 | 1.007 | 1.005 / 1.008 / 0.981 |
| Vulkan fresh | 0.999 | 1.001 | 1.005 | 1.002 | 0.995 | 0.995 | 1.000 / 1.012 / 1.022 |
| Vulkan plan | 0.999 | 0.999 | 0.995 | 1.000 | 1.007 | 1.005 | 0.998 / 0.999 / 1.014 |
| Sequential bgfx | — | — | 0.993 | 1.000 | 1.006 | 1.005 | 0.999 / 0.971 / 0.920 |

Retained and peak Vulkan allocations matched for all pairs. Median
retained device bytes for fresh and plan were 106,964,992 on SDL and
12,909,568 on Vulkan. Median frame peaks were 4,646,352 B fresh and
4,646,472 B with a plan on either backend. Process RSS after draining
varied by −249,856 to +4,182,016 B across all pairs. RSS includes the
driver and cannot resolve an 8 B plan saving.

Plan definition medians moved from 17.78 to 19.91 µs on SDL and 25.41
to 27.82 µs on Vulkan. Median paired changes were −0.4% and +11.33%.
Vulkan rose in both orders on nine of 17 workloads. Each process gives
only one cold measurement. Per-frame plan compilation below measures
the remaining binding and command work after definition.

| 10k unique resident, mean of two orders | Compile µs | Process µs | GPU µs | Device FPS | P99 µs |
|---|---:|---:|---:|---:|---:|
| SDL explicit | 293 → 291 | 1,812 → 1,831 | 214 → 214 | 553 → 546 | 2,388 → 2,390 |
| SDL fresh | 947 → 948 | 2,585 → 2,585 | 214 → 214 | 387 → 387 | 3,201 → 3,072 |
| SDL plan | 876 → 879 | 2,502 → 2,505 | 214 → 214 | 400 → 400 | 3,097 → 3,039 |
| Vulkan explicit | 291 → 291 | 1,417 → 1,423 | 201 → 201 | 706 → 704 | 2,011 → 1,898 |
| Vulkan fresh | 951 → 949 | 2,157 → 2,184 | 201 → 201 | 464 → 458 | 2,623 → 2,831 |
| Vulkan plan | 874 → 873 | 2,112 → 2,090 | 201 → 201 | 474 → 479 | 2,621 → 2,693 |

### Limits and repeated losses

The path medians conceal individual losses. On 10k repeated resident
inputs fresh device FPS fell 3.06% and 10.29% on SDL and 6.38% and
3.90% on Vulkan. Both orders used more process CPU. SDL median
compilation actually fell in each order. Vulkan moved from 6.43 to
6.44 µs and 6.26 to 6.61 µs. Those changes alone cannot account for
the lost throughput. The same SDL scene with explicit recording saw
P99 more than triple in both orders.

On resident asteroids fresh Vulkan compilation rose 2.10% and 5.49%,
while P99 rose 14.85% and 18.48%. Even reused plans saw P99 rise
26.55% and 31.05% on SDL and 15.06% and 18.30% on Vulkan. Reuse
bypasses the graph driver. The [per-order results](../data/vrx-23/closure/checks.txt)
do not establish a common cause. Keep the two-order limit. Attribution
would require repeating these exact inputs with separate preparation,
submission and wait measurements and checking the effect of instrumentation
in the [per-frame study](../../TODO.md#per-frame-graph-compilation).
There is no speed requirement for sharing ownership.

## Build and verification notes

GCC 15.3 and Clang 19.1.7 passed direct and isolated C11 tests. The
installed archive linked a Work consumer without renderer libraries.
The [package and shared checks](../../TODO.md#package-checks) included
a recursive Bake rebuild, every example on its supported backends,
both incremental modes, the Flecs benchmark rebuild and 75 cases,
the plan and view models and a fresh Doxygen build. Clang address,
undefined behavior and leak checks passed for Work, driver, allocation
faults, arrays, graph, plans and reuse. Reuse linked the real call sites
directly so the linker intercepted each intended function.

Checked all public headers individually and against the installed copies,
example includes, dependency direction, old symbols and build inputs.
Shell syntax, Clang renderer syntax, clang-format 18 on changed C sources
and headers, strict mypy 2.5 on 43 affected tool and comparison files
and the external sample and grouping checks passed. All 15 architecture
and design diagrams rendered with Mermaid.

The [check record](../data/vrx-23/closure/checks.txt) distinguishes retries
and additional diagnostics. The Flecs run needed host display access.
Forcing X11 on RADV failed at swapchain creation. With SDL's default
driver and the same Radeon ICD the entire placement test passed. This
does not settle [secondary GPU presentation](../../TODO.md#radeon-presentation).
An additional strict mypy run outside graph compilation found 12
annotation or untyped-call errors in two unchanged GPU-driven scripts.
The repository has no configured strict Python check for those tools.
They are outside this migration.

## Reproduction

Use a fresh destination, full history, GNU binutils, SDL 3.5.0 and
Vulkan 1.4.357 headers. Run from the repository root with the sources
at `fb37504` or the original closure revision `cff96da`.
Use the [package and headless procedure](graph-state.md#reproduction)
through the headless comparisons. For the original portable log compare
after excluding only the four new `plan 3` lines. Keep them all in the
expanded fixture on both sides. Use the [Step 3 heap probes](renderer-graph.md#reproduction)
and private plan field substitution with `ea437e3` in
place of `6f877ae`. Apply the [original driver check](work-comparisons.md#reproduction)
on that same export, comparing its full log with the control, then compare
observations and costs separately. The [consolidation runner](../../benchmarks/vrx/cpu/consolidation.sh)
passes its explicit revision to the selection runner.

```bash
set -euo pipefail
out=$(mktemp -d)
mkdir "$out/base"
git archive ea437e3 vendor/vrx benchmarks support | tar -xf - -C "$out/base"
bash benchmarks/vrx/cpu/consolidation.sh "$out/links" ea437e3
VRX_GRAPH_CONTROL=ea437e3 bash benchmarks/vrx/cpu/specialization.sh "$out/matched"
VRX_GRAPH_CONTROL=ea437e3 bash benchmarks/vrx/cpu/specialization.sh "$out/profile" --profile
bake rebuild -r
bake rebuild benchmarks/flecs
sh vendor/vrx/tests/archive.sh
bash vendor/vrx/tests/run.sh --models
bash examples/smoke.sh
bake run benchmarks/flecs -- check
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
env -u SDL_VIDEO_DRIVER VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json \
    bash vendor/vrx/tests/run.sh --placement
bash benchmarks/vrx/gpu/graph/current.sh "$out/audit-before" "$out/base/vendor/vrx"
bash benchmarks/vrx/gpu/graph/current.sh "$out/audit-after"
diff -qr "$out/audit-before" "$out/audit-after"
(
    cd "$out/base"
    export HOME="$out/home"
    mkdir "$HOME"
    bake rebuild vendor/vrx
    bash benchmarks/run.sh --gpu > "$out/before-smoke.log"
)
bash benchmarks/run.sh --gpu > "$out/after-smoke.log"
```

Build the [pinned dependencies](../../benchmarks/external/README.md#reproduction)
through shaderc. Use absolute BGFX_DIR and FLECS_DIR paths in both trees.
The [control](../data/vrx-23/closure/old.sha256) and
[final](../data/vrx-23/closure/new.sha256) hashes match for the shaders,
simulation and timing layers. Use a display on the target device.

```bash
(cd "$out/base" && bash benchmarks/external/build.sh "$out/old" --vulkan --controls)
bash benchmarks/external/build.sh "$out/new" --vulkan --controls
python3 -B benchmarks/external/paired_graphs.py "$out/paired" "$out/old" "$out/new"
python3 -B benchmarks/external/specialization.py graphs "$out/paired/before" "$out/paired/after" --replay

# Replay the retained samples without a GPU from the closure tree.
data=docs/data/vrx-23/closure/paired
python3 -B benchmarks/external/specialization.py graphs "$data/before" "$data/after" --replay
```
