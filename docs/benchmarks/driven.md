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

The [correction](../../vendor/vrx/src/resources/upload.h) caches identity and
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
