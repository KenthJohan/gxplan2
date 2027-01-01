# GPU-driven rendering

## Resident tables

Against `537d503`, the [resident contract](../../vendor/vrx/README.md#resident-gpu-tables)
separates the typed payload allocation from the generated index records.
No temporal choices or persistent CPU descriptions participate.

[Tests](../../vendor/vrx/tests/support/table_images.h) compare every pixel
and the selected models against frame allocations on SDL GPU and Vulkan.
Both compile modes cover combining two inputs, changing payload allocation
at fixed state, separating an observable draw, replacement and cancellation.
A stale generation fails even on retry. Substituting another pinned table
with identical contents fails before unmap. Release while sealed preserves
the binding for resubmission. Two earlier submitted slots still retain
their references. Injecting a wait failure preserves the pending slot.
The [window test](../../vendor/vrx/tests/support/compute_window.h) checks a
resident destination after a skipped graph and after the next actual copy.
No claim about concurrent hardware execution follows from pending fences.

### Full uploads and unchanged records

The [scene](../../benchmarks/vrx/gpu/driven/main.c) uses 100,000 64-byte
transforms, a resident triangle, one sampled material and a strict order.
Each instance shades a separate pixel on a 512 × 512 RGBA8 target.
The shader verifies sequence plus local ID against the transform's object
index. Both APIs matched all six full images per [audit](../data/vrx-9/tables/audit.txt)
and all 6.4 MB of selected matrix bytes each time. Timing omits inspection.
Each new process warms six frames, then runs 101 continuously and 101
individually drained. Repeat in reverse order. A table per slot retains
19.2 MB on device and 1.2 MB of generation words on CPU in addition to
the frame arenas, allocation metadata and driver storage. Initial upload
and registration of all three took 4.21–4.28 ms on SDL and 5.43–5.80 ms
on Vulkan. Base setup includes device, target, arena, shader and scene setup.

[Completed FPS](../data/vrx-9/tables/summary.csv) in forward / reverse order
on an RTX 5080, driver 620.73.04, Ryzen 7 7800X3D, Linux x86-64.
The one-draw case uses one input. The other issues 1,000 draws of 100
instances each. Geometry, visibility, shader and ordering are fixed.

| Payload | Transfer MB | SDL one | Vulkan one | SDL 1,000 | Vulkan 1,000 |
|---|---:|---:|---:|---:|---:|
| Repack | 8 | 1606 / 1597 | 1584 / 1611 | 1224 / 1211 | 1247 / 1251 |
| Full table copy | 14.4 | 1368 / 1370 | 1368 / 1370 | 1054 / 1047 | 1065 / 1078 |
| Static resident | 1.6 | 2647 / 2616 | 2600 / 2615 | 1380 / 1690 | 1766 / 1768 |

Repacking transfers matrices and generated records together. Full table
uploads add a scheduled device copy of the entire matrix range. Static
residency saves the matrix transfer on every frame. In the first SDL
one-draw run it reduced GPU P50 from 343 to 117 µs and drained P99 from
804 to 570 µs despite submission rising from 209 to 274 µs. Full copies
increased GPU P50 to 357 µs. The SDL static 1,000-draw continuous result
varied much more than its drained median (711 / 718 µs). Retain static
residency as an option for stable data. Keep full repacking as the dynamic
control. Do not select full table copies by default.

### Measurement boundaries

[Raw samples](../data/vrx-9/tables/samples.log.gz) preserve both orders.
In the summary API 0 is SDL and 1 Vulkan. Strategy 0 repacks, 1 copies the
whole table, 2 uses unchanged data. Span is instances per input.
Times are ns. Setup excludes warm-up. Wall covers begin through submission
including slot acquisition, recording includes begin, instance generation
is nested in compilation. FPS and process CPU include the final drain.
Device timestamps cover the command buffer. The extra pre-render timestamp
includes copies and barriers and can affect scheduling. Native draw counts
are instrumented. Two SDL setup clears precede warm-up. Latency columns
use separate drained trials and nearest ranks. Short windows limit tail
comparisons. Peak is compiler-reported occupied memory. Retained counts
only the added resource payloads and generation arrays. Never add separate
percentiles or overlapping CPU and GPU intervals.

### Shared checks

[Unmodified baseline](../data/vrx-9/baseline.log) and [verification log](../data/vrx-9/tables/checks.log.gz).
All 32 CPU cases preserved inputs, emitted draws, T1, T2, transfer and
peak bytes. Median per-case elapsed ratio was 1.024 versus the baseline
and 0.780 across 22 common [M1](../data/vrx-baseline.csv) rows. M1 differs
in setup, validation and transfer policy. Single five-trial medians cannot
establish small regressions. Both GPU smoke images matched 480,000 pixels.
The standard commands below passed, including Vulkan lifetime and recovery,
both pass policies, both devices for placement and all examples.

The [five-path core](../data/vrx-9/tables/core/) used the pinned
[build and runner](../../benchmarks/external/README.md#integrated-controls)
with `--vulkan --controls` and group `core`. All 142 timing windows
matched placement. Median FPS ratios against the [window series](../data/vrx-windows/core/)
were 0.977 / 0.982 for VRX SDL / Vulkan, 0.987 / 0.990 for direct SDL /
Vulkan and 1.004 for bgfx. Median validation P50 ratios rose to
1.101 / 1.104. These historical comparisons include run variation.

### Independent review and correction

At `0991518`, recalculating FPS, GPU P50 and drained P99 from all
24 raw runs reproduced the summaries. Replaying the core checker
reproduced 142 rows. A fresh offscreen run passed. The draw loop in
`backend/validate.c` checked binding identity even when the owner, pipeline
and payload binding had not changed. The [four paired rounds](../data/vrx-9/tables/pairs/)
compared `537d503` (old) with `0991518` (ext91) on resident 10k repeated
and unique scenes using both normal and light native counters.
Both backends lost unique FPS in every pair. Median losses were
3.2% / 2.8% SDL / Vulkan. Validation P50 rose 9.3% / 12.5%.

The [correction](../../vendor/vrx/src/rendering/resources/upload.h) caches identity and
layout across a single owner's records. Each pipeline or payload bind
resets the proof. Compilation reserves its global state-only proof for
frame payloads. Complete comparisons remain available locally. Every record
still has its own bounds, alignment, offset and ID checks. The new
[inherited binding test](../../vendor/vrx/tests/support/table_images.h)
warms the proof before inserting another valid table on draw two. The
[GPU suite](../data/vrx-9/tables/recheck/checks.log) passed again.
The x86-64 upload plan grew 11,640 → 12,664 B against graph, Vulkan slots
160 → 408 B each and stack owner cache 12 → 24 B. Graph draw input stayed
112 B, T1 payload 64 B and frozen selection 16 B. These exclude driver
descriptor allocation and each allocation's table metadata.

[Rechecking against a fresh original](../data/vrx-9/tables/recheck/) gave
median FPS ratios of 1.004 / 1.016 repeated and 0.990 / 0.983 unique.
Unique compile P50 rose 1.9% / 2.0% and validation P50 changed by
−1.1% / +9.0%. Unique P99 ratios were 1.056 / 1.093. The Vulkan validation
loss persisted in eight of eight trials. Preserve the controls for
integration. On the [corrected table runs](../data/vrx-9/tables/recheck/tables/summary.csv)
static one-draw FPS rose to 3,411–3,542, full copy to 1,534–1,578
and repacking to 1,657–1,698. Keep the cached proof for this repeated
benefit. No automatic strategy selection follows from these simple shaders.

Build both source revisions with the [external instructions](../../benchmarks/external/README.md#reproduction),
using `--vulkan --controls` into separate directories named old and ext91
or old and fixed under one parent. Use
`python3 -B benchmarks/external/paired_tables.py PARENT DEST old fixed`.
To verify any one saved build, pass only its result directory and compare
stdout with its summary. The table runner below reproduces the corrected
case with the same options.

### Review of the correction

An independent read of `ff7a2b0` confirmed that the global shortcut
requires frame owners in every compiler slice. Rebinding either pipeline
or payload resets the submission cache before the next record. The
second-draw substitution test exercises a warm cache. Recomputing both
the fixed paired summary and the 24 table windows reproduced the saved
CSVs byte for byte. Proceed to revision tracking. Keep the 10k unique
validation cost in the integration comparison with counters on and off.

## Incremental updates

The [update contract](../../vendor/vrx/README.md#incremental-gpu-table-updates)
uses the last successful revision of each physical allocation. Three copies
rotate. A transform edit marks a slot even if geometry and membership stay
fixed. Changes in occupancy start a new allocation and generation map.
[Window checks](../../vendor/vrx/tests/support/compute_window.h) leave a
reader pending, reject patching its allocation, skip a different destination,
cancel after sealing, inject partial submission and then compare every byte
after reuse. Unknown contents require a rebuild. The [sibling test](../../vendor/vrx/tests/graph.c)
checks inherited and direct reads and conflicting patches.

### Matched workloads

Use the resident setup, hardware and timing definitions above. Replay
the [8B inputs](elements.md#flecs-updates) at one draw, changing only
matrix contents. Update the same CPU arrays in all cases. Computing the
edits is inside completed FPS and process CPU and precedes frame recording.
Every measured frame updates a slot last used three steps earlier. At 1%
this requires 1,274 current records, including 274 missed by a single-step
delta. At 10% scattered it requires 10,274 in 7,919 runs during continuous measurement.
At step 58 one run crosses the physical end, giving 7,920 runs for the
rest of the drained window. In addition to
the resident cost above, the shared source stamps use 800,000 bytes.
Exact and rounded paths pack one source allocation and transfer the
selected matrix bytes twice. Scatter transfers a four-byte destination
and 64 payload bytes once per dirty slot. All issue the same 1.6 MB
instance-index upload. The scratch column `peak` excludes driver memory,
transient graph analysis allocations and process-wide reservations.

API, strategy and timer units follow the resident table controls.
Pattern 0 is clustered, 1 scattered. Strategy 3 uses exact runs, 4 and 5
round to pages of 8 and 64 records, 6 uses [scatter](../../benchmarks/vrx/gpu/driven/scatter.comp).
`useful` counts changed matrix bytes. `index`, `coverage` and `overlap`
measure use indexing, coverage including ambiguous writes and storage
conflict analysis inside compilation. Only this benchmark build adds
these clocks. The [initial probe](../data/vrx-9/updates/probe.log)
runs both APIs (Vulkan first) on the same updates before the graph change.
Two continuous and two drained samples after six warm-ups revealed three
quadratic scans. Sorted insertion, all-pairs coverage and checking inherited
gaps against the very writes they excluded took 50, 91–94 and 183–193 ms
respectively. Sorting once, comparing adjacent intervals and distinguishing
direct readers for a single child preserves each conflict test.

### Results and limitations

[Initial audit](../data/vrx-9/updates/first/audit.txt) covers 216 cases.
Each checked 6 × 6.4 MB against current CPU contents and 6 full images
against the repacked SDL control. The shader independently checks logical
identity. The first run's [summary](../data/vrx-9/updates/first/summary.csv)
and [raw samples](../data/vrx-9/updates/first/samples.log.gz) include
windows overlapping the end of shared verification. Both directions use
six warm-ups and 31 continuous plus 31 drained frames. P99 is a maximum.
Use [isolated results](../data/vrx-9/updates/isolated/summary.csv)
and [raw samples](../data/vrx-9/updates/isolated/samples.log.gz) for
strategy selection. Between builds, validation started counting logical
writes in merged copies and verifying the live table identity at lookup.
Disjoint update runs have no eligible merges.

For 10% edits, isolated forward and reverse medians span the following
ranges over both APIs. The 657,536 useful matrix bytes are constant.
Latency covers begin through drain and excludes building the shared edits.

| Pattern and policy | Transfer B | Copies | Peak B | CPU record µs | GPU µs | FPS |
|---|---:|---:|---:|---:|---:|---:|
| Clustered, page 64 | 2,923,008 | 3 | 2,267,056 | 83–86 | 141–146 | 2,102–2,146 |
| Scattered, repack | 8,000,000 | 1 | 8,003,320 | 105–117 | 338–345 | 1,513–1,539 |
| Scattered, exact | 2,915,072 | 7,920 | 8,375,012 | 368–374 | 6,053–6,067 | 113–148 |
| Scattered, scatter | 2,298,632 | 2 | 2,304,276 | 319–323 | 157–162 | 1,323–1,347 |

In the exact case, indexing took 315–319 µs, coverage 257–264 µs
and overlap 66–69 µs. Total compilation fell to 2.59–2.63 ms, but
submission still took 3.49–3.50 ms Vulkan and 5.49–5.57 ms SDL.
Use the sorted graph checks. Defer thousands of independent range copies.
Scatter reduces GPU time but CPU packing outweighed it for every nonempty
scattered rate. Keep repacking there. Revisit with compact producer-side
dirty lists or heavier GPU contention.

Use page 64 as an explicit clustered option through 25% on this scene.
At 1–25% it improved completed FPS by 11–49% across both runs, both
orders and APIs. It reduced process CPU per frame and drained median
latency. Page 8 is competitive. At 50% the gain fell to 2–8% with
peak latency moving in both directions. At 100% it lost 12–16%.
Prefer repacking for those dense cases. Refresh a stale table from its
own revision when switching back. No general density threshold follows
for other sizes, hardware or change patterns.

The [unchanged control](../data/vrx-9/updates/control.log),
[shared checks](../data/vrx-9/updates/checks.log.gz) and
[isolated benchmark](../data/vrx-9/updates/bench.log) agree on the
32 CPU workloads' inputs, draws, transferred bytes, T1, T2 and peak.
The isolated median CPU ratio was 1.006 versus the preceding build and
0.733 over the 22 comparable M1 rows with the same limitations as above.
The largest per-case regressions moved between workloads on repeat.
Checks included recursive and Flecs builds, the 75-case Flecs check,
GPU suite, both placement devices, examples and the two GPU smoke images.
[Additional offscreen checks](../data/vrx-9/updates/vacancy.log)
exercise a vacant generation followed by replacement and a partial patch.

### Independent review of 9.2

At `23b318a`, both summaries reproduced exactly and the independent
traffic check agreed on 53,568 frames across the two sweeps, including
the extra region from step 58. A fresh graph test rerun passed. The
adjacent test applies only after sorting buffer updates. Siblings and
conditional writes still see inherited readers. Submission counts
logical copies within a combined transfer and invalidates history on
partial replay. No blocker for 9.3. Keep its full uploads fixed because
page policy alone changed completed FPS more than the expected cost of
encoding one argument. Do not infer indirect benefit from traffic savings.

### Reproduce the sweep

Build as below. Run the first command for both inspection and measurements.
The second command repeats only timing with the specified completed audit.
The last check derives transfer volumes from the inverse permutation.

```sh
python3 -B "$src/run.py" --updates "$out/build" "$out/updates"
python3 -B "$src/run.py" --updates "$out/build" "$out/repeat" "$out/updates/audit.txt"
python3 -B "$src/audit_updates.py" "$out/repeat/samples.log.gz"
```

## CPU-generated indirect draws

The [contract](../../vendor/vrx/README.md#cpu-generated-indexed-indirect-draws)
ties a CPU argument range to its source reservation. The [GPU tests](../../vendor/vrx/tests/support/table_images.h)
compare every pixel against direct and batched draws, check vertex and
logical instance IDs, preserve strict order and isolate an observable
second group. The direct sequence runs unchanged. A second sequence
covers both compile modes, a two-instance run, mixed strategies, upload
or copy followed by indirect fetch, readback before and after overwrite
on separate frames, sealed recompile, release before replay and slot
retirement. Mutating any of five words,
substituting another valid address, changing a handle, misaligning an
offset, changing strategy or disabling support fails before unmap.
The [declaration tests](../../vendor/vrx/tests/integration.c) also reject
overflow, unproven imports, partial writes, wrong usage and batch permission.
Another worker supplies a valid 20-byte copy from offset zero to four.
The test checks the resulting group requirement and validates T2 against
the original CPU location. Only frame-local graphs support this selection.
The application reserves worker payload space before recording. Source
resolution and growth of the frozen array run after the join.

### Matching the Vulkan reference

Use the [independent controls](../../benchmarks/external/README.md#indexed-indirect-controls)
on the same RTX setup. The benchmark uses its own [Vulkan command generator](../../benchmarks/external/vulkan.c)
and the existing [VRX producer](../../benchmarks/external/sdl.c) on both
APIs. Each 800 × 600 offscreen frame has 10,000 visible inputs on a
125 × 80 grid, bound slices of packed resident
geometry, one material, one pass and a full 800 kB matrix and index upload.
Each strategy uses the same scene, shader and ordering. The direct control
issues 10,000 commands, including for repeated geometry. The instanced
and indirect versions issue 1, 2,001 or 10,000 commands for repeated, mixed
or unique geometry. Indirect adds exactly 20 B per command.
The reference packs arguments after the full payload in one upload.
VRX places them before the compiler's aligned index table. At 1 and
2,001 commands that gap splits the transfer into two regions. At 10,000
commands all three paths transfer 1,000,000 B in one region. No dirty
updates, visibility changes, temporal selection or per-frame readbacks
participate. The arguments use zero base vertex, first index and first
instance. The base uniform and bound slices select the same records.

The first independent validation caught a reference allocation sized for
one repeated batch despite requesting individual draws. Deriving uniform
page capacity from the draw plan fixed the invalid descriptor write.
All 30 [validation processes](../data/vrx-9/indirect/audit/audit.log.gz)
then passed with synchronization validation. The first and fourth full
images of each variant matched the ungrouped SDL reference byte for byte.
Readback and validation layers are outside timing.

### Recovered measurements

The [first summary](../data/vrx-9/indirect/timed/summary.csv) reproduced
from [raw samples](../data/vrx-9/indirect/timed/samples.log.gz). Rebuilding
with the [pinned sources](../../benchmarks/external/README.md#reproduction)
reproduced the comparison executable, simulation and time, light and audit
layers byte for byte. These runs precede the group metadata correction
below. The permanent controls do not issue indirect draws.
API 5 is independent Vulkan, 0 VRX SDL, 6 VRX Vulkan. Scenes 0, 5 and 1
are repeated, mixed and unique. Completed FPS in forward / reverse order
includes final drain. One cold and four warm frames precede 101 continuous and 101
individually drained samples. Process CPU covers the continuous window,
including scene preparation. Frame wall and latency begin after preparation.
`argument_ns` is part of packing. It includes the VRX graph reservation.
Native Vulkan command generation and recording are in `record_ns` for
API 5. VRX records T1 there and reports backend replay separately inside
submission. Zeros in unused stage and command columns mean inapplicable.
The timestamp layer counts argument fetch calls and counts direct instances
only. Indirect visibility is checked by inspection and command validation.
VK peak measures Vulkan allocations tracked by the layer. RSS includes
the whole process. T1, T2 and compiler peak are VRX measures.

| Geometry | API | Direct | Instanced | CPU indirect |
|---|---|---:|---:|---:|
| Repeated | Independent Vulkan | 1793 / 1787 | 9889 / 10138 | 10127 / 10164 |
| Repeated | VRX SDL | 510 / 513 | 7288 / 7430 | 7661 / 7460 |
| Repeated | VRX Vulkan | 610 / 609 | 7926 / 7647 | 7373 / 7142 |
| Mixed | Independent Vulkan | 1622 / 1648 | 4122 / 4440 | 3514 / 3593 |
| Mixed | VRX SDL | 496 / 477 | 1670 / 1644 | 1413 / 1390 |
| Mixed | VRX Vulkan | 575 / 564 | 1873 / 1888 | 1551 / 1554 |
| Unique | Independent Vulkan | 1336 / 1290 | 1303 / 1344 | 968 / 948 |
| Unique | VRX SDL | 403 / 397 | 401 / 387 | 316 / 317 |
| Unique | VRX Vulkan | 469 / 474 | 454 / 460 | 370 / 369 |

Keep direct instancing for fixed CPU visibility. One indirect call per
draw loses 15–19% on mixed and 18–30% on unique against the same physical
draw counts in this sweep. The small repeated gains on two paths shrink in reverse order
and native VRX loses 7%. On unique work the reference spent 6.8–7.1 µs
filling arguments, but recording rose from 624–655 to 728–735 µs and GPU
time rose from 218 to 314–317 µs. VRX Vulkan generation took under 6 µs,
yet replay rose from 588–592 to 675–684 µs and drained P99 from 2.36–2.40
to 2.91–3.06 ms. The indirect T1 extension costs 40 B per packet, and
the frozen source consumes another 24 B per live draw. Keep this explicit
path for comparison with device-generated work.

### Direct controls

The [core](../data/vrx-9/indirect/core/), [threading](../data/vrx-9/indirect/threads/)
and [scale](../data/vrx-9/indirect/scale/) runs finished before recovery.
The additional [recording paths](../data/vrx-9/indirect/graphs/) use that
same build. Replaying all four logs reproduced all 570 rows. Draws,
regions, bytes, T1, T2, compiler peak and placement classifications
matched the [window series](windows.md#external-controls). For matched
placements the table gives median ratios of paired FPS by workload and
run against that series. The integrated CSV's FPS uses successive GPU
completion intervals. For consistency with the indirect comparison these
tables use `n * 1e9 / (window_end - window_start)` through the final drain.

| Group | Matched / timed | VRX SDL | VRX Vulkan | SDL | Vulkan | bgfx |
|---|---:|---:|---:|---:|---:|---:|
| Core | 142 / 142 | 0.982 | 0.973 | 0.987 | 0.998 | 0.995 |
| Threads | 88 / 88 | 0.993 | 0.983 | — | — | 1.006 |
| Scale | 112 / 114 | 1.003 | 0.998 | 1.016 | 1.011 | 1.009 |
| Recording paths | 226 / 226 | 0.978 | 0.978 | — | — | 1.003 |

Against the [9.1 core](../data/vrx-9/tables/core/) VRX reached 1.006 /
1.001. Against the window series, threads with 50k unique draws, one
worker and competing simulation lost at least 6.5% / 5.4% in both orders.
With that simulation the coordinator alone averaged 96.9 / 134.3 FPS,
one worker 87.9 / 123.2, and four workers 102.3 / 135.0. Four workers
raised renderer process CPU per frame from 10.32 / 7.45 to 12.01 / 9.72 ms.
Simulation tick P99 ranged from 0.14 to 0.21 ms. Keep thread budgets
workload-specific. These historical comparisons include machine variation.

At 1M inputs the grid repeats ten times. bgfx exceeded 65,535 draws at
100k and 1M unique and 1M mixed. Exclude its two 1M repeated rows with
source flags 6 instead of the selected placement. For 1M unique, VRX
averaged 1.47 / 6.31 FPS. Replay P50 was 589–593 / 68 ms, device P50
20–21 / 18–20 ms. Direct SDL recording alone took about 579 ms in the
forward run. A single indirect call per mesh preserves that call count.

Mean FPS across orders for the recording paths follows. Each VRX cell
gives SDL / Vulkan. The 10k cases upload 800 kB. Asteroids upload 4 MB.
The ordinary material workload submits 10k inputs for grouping. Producer
binning submits 256. Sequential bgfx uses resident groups for both and
ordered slices for binned asteroids. The end of the reverse run overlapped
the start of the shared checks, so use paired runs for small differences.

| Workload | Draws | Explicit | Fresh graph | Reused plan | bgfx |
|---|---:|---:|---:|---:|---:|
| Repeated resident | 1 | 7712 / 7629 | 7620 / 7614 | 7708 / 7778 | 7792 |
| Unique resident | 10000 | 554 / 723 | 394 / 462 | 402 / 460 | 737 |
| Materials resident | 256 | 2164 / 2368 | 811 / 835 | 899 / 780 | 3391 |
| Materials binned | 256 | 4444 / 5631 | 3822 / 4707 | 3982 / 4588 | 3391 |
| Asteroids binned | 1000 | 523 / 535 | 518 / 519 | 490 / 506 | 576 |

On unique resident inputs, mean cold plan compilation took 18.5 / 33.0 µs
outside the steady windows. Per-frame compile P50 averaged 298 / 297 µs
explicit, 954 / 953 fresh and 888 / 872 reused. Keep setup separate from
per-frame binding. No indirect plan performance is implied.

The [9.2 table control](../data/vrx-9/indirect/tables/) and
[repeat](../data/vrx-9/indirect/table-repeat/) matched all 12 six-image
digests and 24 timed workloads in draw, copy, transfer and peak counts.
Median FPS ratios at one draw were 0.993 / 0.975 and at 1,000 draws
0.988 / 0.978. Static one-draw reuse still exceeded 3,200 FPS on both
APIs. These independent windows do not isolate small implementation costs.

### Implied requirements and expansion cost

The initial join supplied a valid range and dependency, but the fast path
for resolved reads bypassed the code that inferred group requirements.
The [two-worker copy](../../vendor/vrx/tests/integration.c) failed its
`VRX_REQUIRE_INDIRECT` assertion. Derive the requirement from the actual
read in [logical expansion](../../vendor/vrx/src/rendering/recording/logical.c).
Unlike an upload, resolving a copied argument can scan the declared
operations for a covering copy per draw. The timed graph selects uploads
directly. These measurements do not establish scaling for many copies.

The first correction passed each access by value through a shared append
function. It passed the [shared checks](../data/vrx-9/indirect/verified.log.gz)
but [paired fresh graphs](../data/vrx-9/indirect/by-value/pairs/) lost FPS
against `56a0bcb` in all 16 comparisons at 10k unique meshes. With native
draw counters on / off, median compile P50 ratios were 1.285 / 1.291
on SDL and 1.284 / 1.287 on Vulkan. Median throughput losses reached
10–13%. This affected ordinary direct draws too. GCC 15.3 at `-O3`
generated 172 instructions mentioning both an XMM register and the
stack pointer in `expand.constprop.0`, up from 120. That static count
indicates extra stack traffic and cannot measure execution time.
Keep resolved writes in place. Only the requirement inference needs to
be shared. The count returned to 120.

The [rejected patch](../data/vrx-9/indirect/by-value/expansion.patch)
applies to the final library with `git apply --unidiff-zero` in a separate source copy.
Its [audit](../data/vrx-9/indirect/by-value/audit/),
[counted](../data/vrx-9/indirect/by-value/time/) and
[light](../data/vrx-9/indirect/by-value/light/) trials keep the same
inputs. In both sets of paired results `previous` denotes `56a0bcb`
and `final` denotes the candidate for that experiment.

### Final indirect comparison

The [audit](../data/vrx-9/indirect/final/audit/audit.log.gz) repeated
all 30 processes. The [counted sweep](../data/vrx-9/indirect/final/time/)
checked pass, upload and native command counts over 11,178 paired CPU
and GPU frames. [Removing the per-draw counter](../data/vrx-9/indirect/final/light/)
kept copy counters, command-buffer timestamps and all VRX validation.
Completed FPS below uses these light runs in forward / reverse order.
The independent reference records native commands itself. VRX uses a
fresh graph, including for direct and instanced controls. An instanced
run has one instance when all geometry is unique.

| Geometry | API | Direct | Instanced | CPU indirect |
|---|---|---:|---:|---:|
| Repeated | Independent Vulkan | 1783 / 1780 | 10587 / 9919 | 10242 / 9354 |
| Repeated | VRX SDL | 518 / 516 | 7541 / 7561 | 7256 / 7264 |
| Repeated | VRX Vulkan | 601 / 584 | 7370 / 7097 | 7387 / 7667 |
| Mixed | Independent Vulkan | 1693 / 1655 | 4436 / 4247 | 3510 / 3541 |
| Mixed | VRX SDL | 495 / 485 | 1624 / 1634 | 1374 / 1385 |
| Mixed | VRX Vulkan | 567 / 558 | 1852 / 1878 | 1557 / 1544 |
| Unique | Independent Vulkan | 1334 / 1218 | 1301 / 1296 | 925 / 953 |
| Unique | VRX SDL | 397 / 396 | 395 / 394 | 320 / 321 |
| Unique | VRX Vulkan | 469 / 469 | 464 / 463 | 366 / 369 |

At 10k unique meshes the table gives instanced → indirect in µs, means
of the two run medians except for process CPU per frame and drained
P95/P99. Generation is the extra argument fill only. Native recording
includes bindings and draw commands. Validation and replay are nested in
VRX submission. CPU stages overlap device execution.

| API | Generation | Compile | Validation | Replay or native recording | GPU | Process CPU | Drained P50 / P95 / P99 |
|---|---:|---:|---:|---:|---:|---:|---|
| Independent Vulkan | 7.2 | — | — | 642 → 734 | 217 → 317 | 768 → 1064 | 923 / 1089 / 1297 → 1149 / 1237 / 1410 |
| VRX SDL | 5.6 | 957 → 1139 | 289 → 382 | 941 → 1068 | 214 → 293 | 2534 → 3124 | 2696 / 3030 / 3265 → 3202 / 3289 / 3308 |
| VRX Vulkan | 5.9 | 960 → 1142 | 286 → 383 | 575 → 677 | 201 → 246 | 2157 → 2721 | 2249 / 2397 / 2477 → 2716 / 2928 / 3310 |

VRX T1 grew from 800,000 to 1,200,000 B, T2 from 680,144 to 720,144 B
and occupied compiler peak from 4,882,904 to 5,763,272 B. Peak tracked
Vulkan allocations rose 0.80 / 0.60 / 1.20 MB for the reference, SDL
and native VRX. Capacity allows one argument per input even at one
emitted draw. These figures exclude additional driver-internal storage.
The implementation freezes 24 B per indirect draw with geometric growth,
so retained capacity can exceed occupied bytes.

At equal native counts, light runs lost 15–21% on mixed and 19–29% on
unique. The independent path also spent about 180 µs submitting unique
indirect commands against 3 µs direct. The cost extends beyond argument
generation and VRX validation. No evidence here separates driver work
from the cost of the new fetches and transfer. Short drained windows
make P99 sensitive to individual frames. Keep direct instancing as the
default. One-command results changed direction across builds and orders.
Retain CPU indirect as the fixed-count control for 9.4. Isolate command
count reduction in 9.5.

One counted unique VRX Vulkan indirect window ran at 324 FPS with
480 µs GPU P50, compared with 355 FPS and 246 µs in the other order.
The longer device interval persisted across the window and drained
frames. Submission rose from 1.25 to 1.59 ms with replay steady at
690–692 µs. A [full counted repeat](../data/vrx-9/indirect/final/confirm/)
returned 367 / 368 FPS and 246 µs in both orders. The light windows
also measured 246 µs. Retain the slow sample. These runs cannot identify
the cause. All three sweeps favor instancing on mixed and unique meshes.

### Direct costs after 9.3

The [paired comparisons](../data/vrx-9/indirect/final/pairs/) alternate
the final build and `56a0bcb` within each trial. Each cell gives the median
of four final / previous ratios with native draw counters on / off.
FPS uses elapsed host time through drain. The other columns compare
continuous stage medians. All draws are direct, with the same physical
work. The 10k cases use resident geometry. The 50k cases upload geometry
and run one worker alongside the competing simulation.

| API and workload | FPS | Compile | Validation | Replay | GPU |
|---|---:|---:|---:|---:|---:|
| SDL 10k explicit | 0.986 / 0.984 | 1.029 / 1.028 | 1.065 / 1.075 | 0.992 / 1.008 | 0.996 / 0.995 |
| SDL 10k fresh | 0.976 / 0.990 | 1.005 / 0.994 | 1.096 / 1.075 | 1.023 / 0.985 | 0.996 / 0.998 |
| SDL 50k explicit | 0.950 / 0.940 | 1.047 / 1.060 | 1.090 / 1.097 | 1.031 / 1.044 | 1.005 / 1.003 |
| Vulkan 10k explicit | 0.975 / 0.972 | 1.030 / 1.029 | 1.064 / 1.062 | 0.995 / 0.996 | 0.999 / 0.999 |
| Vulkan 10k fresh | 0.978 / 0.978 | 1.006 / 1.005 | 1.097 / 1.096 | 1.000 / 0.993 | 0.998 / 0.997 |
| Vulkan 50k explicit | 1.001 / 1.001 | 1.036 / 1.034 | 1.055 / 1.053 | 0.961 / 0.968 | 0.999 / 1.001 |

Fresh compile returned to within 1% in both modes. Direct validation
still costs 5–10% more. The 10k explicit Vulkan case lost FPS in all
eight pairs. The 50k SDL case lost in seven of eight, with process CPU
per frame up 5–6%. Vulkan replay moved the other way at 50k. The
historical Vulkan throughput loss did not repeat there. Drained P99
ratios ranged from 0.916 to 1.102 across the cells. Keep the 9.6
follow-up on direct validation and latency. Isolate packet decoding,
strategy checks and code layout while preserving the proof for every
draw. These ratios cannot assign cost to a particular branch.

### CPU baselines and packet traversal

The [unchanged control](../data/vrx-9/indirect/control.log) and
[first shared run](../data/vrx-9/indirect/checks.log.gz) matched all
32 standard cases on inputs, emitted draws, T1, T2, transfer and peak
bytes. Median elapsed ratio was 1.019. A second run reached 1.013.
Reference mixed 16 MiB uploads slowed 8–14% in those comparisons.
Over 99% of that case was recording with no draws.

For the [six paired rounds](../data/vrx-9/indirect/cpu/), build the
standard [CPU workload](../../benchmarks/vrx/cpu/vrx_baseline.c) once
per tree with the flags, sources and SDL linkage in
[benchmarks/run.sh](../../benchmarks/run.sh) at `-O2`. Run each executable
without arguments, previous first on odd rounds and final first on even
rounds. One warm-up precedes five trials, or 101 for two inputs. The
saved sample is the median by elapsed time from begin through compile.
Stage values belong to that sample. Worker creation participates in the
standard series. Match by scene, worker count and compile mode.

Physical counts matched throughout. The median of per-case median
elapsed ratios was 1.007. Reference mixed uploads measured 0.999.
Against [M1](../data/vrx-baseline.csv) the median ratio across 22 common
cases was 0.787 using the final six-run medians. Setup, validation and
transfer policies changed since M1.

At 100k identical inputs with four workers, optimized CPU time rose in
all six rounds (median +6.6%). Median gather increased from 138 to
226 µs, compile from 1,015 to 1,121 µs, and elapsed from 1,557 to
1,664 µs. This case emits one draw. The packet walk now has to account
for an optional 40-byte extension. A [separate experiment](../data/vrx-9/indirect/stride/)
folded the stride into each payload branch and moved the boundary mask
outside the loop. Apply [its patch](../data/vrx-9/indirect/stride/gather.patch)
with `git apply --unidiff-zero` in a fresh tree. Repeat the six rounds
with the accepted build first on odd rounds. Elapsed ratios for this
case ranged from 0.972 to 1.146 with median 0.989. Across all cases the
median was 0.999. Reject this change. Preserve the controls for isolating
gather cost during integrated verification.

### Verification of 9.3

The [recovery record](../data/vrx-9/indirect/verification.log) includes
saved statuses and binary hashes. The [selected build](../data/vrx-9/indirect/final/checks.log.gz)
passed the warnings-as-errors GPU suite, both pass policies on SDL GPU
and Vulkan, window and lifetime checks, shader hashes and the independent
runs. The [remaining shared checks](../data/vrx-9/indirect/final/closure.log.gz)
passed the recursive and Flecs rebuilds, 75 Flecs cases, eight placement
policies in both modes on RTX and Radeon, examples, a 480,000-pixel
comparison and 12 timestamp samples. Radeon coverage here is placement
only. Installed headers, Clang, module boundaries, shell syntax,
formatting, Doxygen, strict Python types and 19 external tests passed.
All 11 architecture diagrams rendered.

To reproduce the comparisons, use the [indexed controls](../../benchmarks/external/README.md#indexed-indirect-controls).
Repeat the `time` command with a fresh destination for the confirmation.
Use the [integrated controls](../../benchmarks/external/README.md#integrated-controls)
with `core`, `threads`, `scale` and `graphs`. For example, from the repository root
with the same `out` and `build` as the indexed commands, run

```sh
for group in core threads scale graphs; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$build"
done
saved=docs/data/vrx-9/indirect
python3 -B benchmarks/external/integrated.py graphs "$saved/graphs" > "$out/recalc-graphs.csv"
gzip -dc "$saved/graphs/summary.csv.gz" | cmp - "$out/recalc-graphs.csv"
```

These permanent controls were collected with the recovered build before
the implied group correction. The selected build repeats the affected
graph comparisons in the paired series. Recheck historical summaries
by omitting the build argument. Reproduce the unchanged table comparison
below on `56a0bcb` and the selected tree in separate output directories.

### Independent review of 9.3

The [review of `76a9887`](../data/vrx-9/indirect/final/review.log) found
one evidence issue. Removing replay times from a copy of the counted log
produced a plausible zero. The [reader](../../benchmarks/external/indirect.py)
used one default for unavailable counters and missing measurements.
After review, require the VRX stages and byte counts, enforce timer
nesting, and check the independent path's explicit zeros. Six mutated
samples passed the old reader and fail the corrected one. All three
audits and six timing summaries survived unchanged. Strict typing and
all 20 external tests passed. No renderer or timing binary changed.

The fresh offscreen run passed on SDL GPU and Vulkan with merged and
separate passes. The [join](../../vendor/vrx/src/rendering/recording/declarations.c) proves
that a whole CPU record reaches the selected range. [Frozen inputs](../../vendor/vrx/src/rendering/compiler/instances.c)
keep its source and ordinal separate from the emitted fetch. The
[validator](../../vendor/vrx/src/rendering/backend/validate.c) checks those words,
the bindings, index records and group ends before [unmap](../../vendor/vrx/src/rendering/backend/submit.c).
The [image and buffer tests](../../vendor/vrx/tests/support/table_images.h)
exercise replacement, direct substitution and release during retry.
Window recovery and placement use the shared results above.

A separate calculation from raw records matched both image digests
within each scene across 30 processes and paired CPU and GPU ordinals
for 33,534 timing frames.
It recomputed 101-frame host rates, continuous medians and drained ranks
51, 96 and 100. The host clock starts immediately after warm-up with
possible work outstanding and stops after the continuous drain. The
three series each lost all six mixed and all six unique comparisons
against instancing. Light FPS ratios were 0.791–0.847 and 0.711–0.814.
The slow counted window remained visible in contiguous 20-frame blocks.
The direct pairs confirmed the losses above. Each paired row at the end
of the log gives the trial count, number of FPS losses and median ratios
in the [direct cost table](#direct-costs-after-93) column order. Each
variant compares every pixel against its reference inside the process.

The 9.3 criteria pass. Keep instancing as the performance control in
9.4 and compare CPU and GPU generation with fixed command counts.
The current CPU path requires positive counts and readable source bytes.
GPU output needs a distinct empty case, bounds before replay and an
oracle after completion. Direct validation and packet traversal remain
open performance questions for 9.6.

## Reproduction

Use the [shared check commands](windows.md#reproduction) and pinned
external sources. All commands start at the repository root. The
[builder](../../benchmarks/vrx/gpu/driven/build.sh) uses GCC with
`-O3 -Wall -Wextra -Werror`, glslc and the existing Vulkan timestamp layer.

```sh
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
out=$(mktemp -d)
src=benchmarks/vrx/gpu/driven
bash "$src/build.sh" "$out/build"
python3 -B "$src/run.py" "$out/build" "$out/tables"
saved=docs/data/vrx-9/tables
python3 -B "$src/run.py" "$saved/samples.log.gz" "$out/recalc.csv"
cmp "$out/recalc.csv" "$saved/summary.csv"
```
