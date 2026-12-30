# Persistent render descriptions and incremental ECS updates

**8B, 2026-12-25 to 2026-12-26**, working tree following `5a119db`. [Contracts](../../vendor/vrx/README.md#persistent-render-descriptions) · [Raw evidence](../data/vrx-8b/) · [Reproduction](#reproduction)

Keep published CPU descriptions **optional**. They let earlier views
finish safely across changes, but simple deterministic keys and dense
Flecs queries were cheaper to rebuild for most tested updates. Retain
the offset scan and indexed read checks. Prefer producer bins for known
opaque materials. Preserve exact dirty destinations and measure the
cost of updating GPU storage separately.

## Correctness and lifetime

An element is an application slot and an occupant generation. Its description
holds geometry, material and pipeline revision keys and an instance layout.
Moving a Flecs entity preserves its slot. Deleting and reinserting at the same
destination allocates a different generation. Readers retain immutable
revisions. The writer copies the directory and detaches only written 64-slot
pages. One bit per slot exposes ordered, contiguous writes and removals to a
scheduler. This mask describes one edit and has no GPU completion semantics.

The [revision tests](../../vendor/vrx/tests/elements.c) exercise changes to
each field, rejected stale writes, cancellation, old views and cross-page
runs. The [GPU fixture](../../vendor/vrx/tests/support/element_images.h)
compares all pixels with independently rebuilt lists for two views and their
replacement. It releases CPU revisions after recording, changes visibility,
camera, depth, geometry and material, and rotates three exported outputs.
Cancelling the next frame invalidates only its recycled slot. Physical
resources still follow recording pins and fences. A compatible change keeps
the plan. New access envelopes, layouts and scheduling constraints follow
[plan compatibility](../../vendor/vrx/README.md#reusable-execution-plans).

### Observable draw

The first target in the [combined plan](integration-8.md#combined-plan)
can be reused before inspection. Its final image cannot establish execution
of the effect. The [dedicated audit layer](../../benchmarks/support/gpu/vrx_gpu_time.c)
brackets the first native indexed draw with an occlusion query. It checks
three indices, one instance and zero offsets. The dedicated probe lets the runner
suppress just that draw while keeping the query,
pass, copies, pooling and unexported lifetime intact. Timed binaries omit
the probe.

On both [RTX](../data/vrx-8b/effects/nvidia/) and
[Radeon](../data/vrx-8b/effects/radeon/), both backends and compilation
modes covered five controls and nine frames per case. Per device all 360
full or effect-only frames issued exactly one indexed draw in the first
pass and returned 32 samples. Every one of the 360 omissions failed that
predicate with zero draws and zero samples, despite unchanged output
hashes and copy counts. All 180 fully culled frames produced zero draws
and passes and no rendered command buffer.

## Binding

[8.1.3](reuse.md#what-changes-each-frame) and [8.5](integration-8.md#paired-results)
observed two independent costs. Every version was compared with every
earlier one, even across unrelated backings. Every packet searched the
group again and repeated whole-buffer containment after the join.
In the unchanged [pre-change run](../data/vrx-8b/base/), 128 producers
cost 453 / 422 µs of process CPU per frame with a plan against 225 / 203
fresh on SDL GPU / native Vulkan. The 10k resident case cost 938 / 914
against 792 / 782 µs. The former's Vulkan GPU time hid most of the CPU loss.

Use one representative per slot and per nonzero length parameter at setup.
At binding, sort indices by type, backing and start in joined scratch,
before resolving group operands. The longest still-active buffer catches
nested overlaps. Active overlapping ranges must all share one slot.
Touching half-open intervals are legal. Images on one backing still need
pairwise mip, layer and aspect checks. Index group reads by version and
role, check the exact key on collisions, and only reuse the join's proof
for whole-buffer declarations. Every restricted range and every sampled
material still requires containment in one declaration, even in dead groups.
[Dynamic tests](../../vendor/vrx/tests/dynamic.c) exercise rejection before
unmap, including reads crossing an overwrite.

[Variants](../../benchmarks/vrx/gpu/graph/variants.py) change the two
compiler translation units at build time. Old restores both scans with
the current struct and scratch layout. Pairs checks representatives then
every pair per backing. Slots replaces those buffer pairs with the offset
scan. Reads changes only the permission lookup. Plan combines slots and
reads. The clean baseline preserves the exact original layout. Sharing
includes version binding, sorting and alias checks. Permission time covers
the packet walk. These clocks and counters run only in diagnostics.
[Memory](../data/vrx-8b/binding/memory.csv) uses separate allocation
wrappers. [Throughput](../data/vrx-8b/binding/) keeps only normal stage
clocks and a thread fault count at the window boundaries.

[Diagnostic medians](../data/vrx-8b/binding/profiles.csv) in µs,
SDL / Vulkan. Candidates include chain collisions. Exact range checks
exclude the join itself. Sorting is included in sharing.

| 128 producers | Alias pairs | Sort comparisons | Read candidates / ranges | Sharing | Permissions |
|---|---:|---:|---:|---:|---:|
| Old | 32,896 | 0 | 8256 / 128 | 229 / 234 | 4.74 / 4.44 |
| Pairs | 16,256 | 504 | 8256 / 128 | 79 / 79 | 4.52 / 4.53 |
| Slots | 254 | 504 | 8256 / 128 | 3.50 / 3.27 | 4.85 / 4.42 |
| Reads | 32,896 | 0 | 128 / 0 | 234 / 243 | 0.94 / 0.93 |
| Plan | 254 | 504 | 128 / 0 | 3.31 / 3.30 | 0.92 / 0.89 |

All representative variants checked 127 nontrivial slot memberships.
These fixed reservations have no variable length comparisons. Within
two sets of 128 ranges, pairwise checks still visit 2 × 8128 pairs.
Retain the ordered scan. For 10k resident inputs, permission time fell
from 307 / 303 to 194 / 196 µs. Each input now visits four candidates
for three roles including one collision, down from six, and repeats zero
of the three whole-range checks. Sharing stayed below 0.2 µs. The
indexed check retains exact access control and avoids per-frame allocation.

### Paired results

The paired runner checks images, builds, schedules, draws, dispatches,
T1, T2, instances, regions and bytes. Four windows per case alternate
the complete order. Each uses 32 warm frames then 101 continuous frames
or 3,001 for compact scenes. CPU is process time per frame and completed
FPS includes the final drain. Setup is outside the window. The 7I build
is `11be242`. Fresh uses the current library and a frame-local graph.
Explicit submits without a graph. No pass policy or allocator changes.

Each row gives **process µs/frame and completed FPS**. Forward
uses 7I, fresh, old, pairs (128 producers only), slots, reads, plan.
Reverse inverts the entire order. Values are medians of the two windows
per direction. The final columns give the paired percentage change in
FPS. The explicit test uses the same resident inputs without a graph.
Its fresh entry denotes the current explicit implementation.

| Backend and scene | Order | 7I | Fresh | Old | Pairs | Slots | Reads | Plan | Fresh vs 7I | Plan vs 7I | Plan vs fresh |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| SDL 128 | F | 225 / 4334 | 236 / 4117 | 453 / 2187 | 293 / 3362 | 209 / 4618 | 446 / 2230 | 206 / 4676 | -5.0% | +7.9% | +13.6% |
| SDL 128 | R | 223 / 4321 | 243 / 4020 | 517 / 1962 | 307 / 3207 | 201 / 4741 | 448 / 2219 | 205 / 4571 | -7.0% | +5.9% | +14.2% |
| Vulkan 128 | F | 209 / 1729 | 208 / 1749 | 473 / 1735 | 263 / 1741 | 194 / 1740 | 421 / 1732 | 182 / 1733 | +1.1% | +0.3% | -0.9% |
| Vulkan 128 | R | 221 / 1739 | 206 / 1727 | 532 / 1698 | 259 / 1728 | 181 / 1718 | 438 / 1713 | 201 / 1733 | -0.6% | -0.3% | +0.3% |
| SDL 10k | F | 793 / 1256 | 809 / 1235 | 940 / 1064 | — | 950 / 1050 | 818 / 1223 | 832 / 1198 | -1.7% | -4.6% | -3.0% |
| SDL 10k | R | 839 / 1199 | 798 / 1254 | 938 / 1067 | — | 938 / 1067 | 843 / 1187 | 823 / 1216 | +5.1% | +2.0% | -3.0% |
| Vulkan 10k | F | 799 / 1245 | 808 / 1236 | 933 / 1061 | — | 948 / 1051 | 824 / 1213 | 841 / 1185 | -0.7% | -4.8% | -4.2% |
| Vulkan 10k | R | 775 / 1291 | 795 / 1259 | 925 / 1080 | — | 939 / 1065 | 820 / 1219 | 825 / 1211 | -2.5% | -6.2% | -3.8% |
| SDL 100k | F | 11022 / 90.8 | 12360 / 81.0 | 9815 / 101.8 | — | 9834 / 101.8 | 9451 / 105.8 | 9502 / 104.9 | -10.8% | +15.6% | +29.6% |
| SDL 100k | R | 11039 / 90.7 | 12210 / 82.0 | 9776 / 102.4 | — | 9807 / 102.0 | 9392 / 106.5 | 9397 / 106.5 | -9.6% | +17.5% | +29.9% |
| Vulkan 100k | F | 10757 / 92.8 | 11683 / 85.7 | 9210 / 108.6 | — | 9463 / 105.6 | 9061 / 110.4 | 8914 / 112.0 | -7.7% | +20.7% | +30.7% |
| Vulkan 100k | R | 10619 / 94.2 | 11840 / 84.5 | 9289 / 107.7 | — | 9379 / 106.4 | 8979 / 111.4 | 8920 / 112.2 | -10.3% | +19.1% | +32.8% |
| SDL explicit | F | 289 / 3413 | 284 / 3450 | — | — | — | — | — | +1.1% | — | — |
| SDL explicit | R | 281 / 3476 | 285 / 3460 | — | — | — | — | — | -0.5% | — | — |
| Vulkan explicit | F | 288 / 3415 | 282 / 3454 | — | — | — | — | — | +1.2% | — | — |
| Vulkan explicit | R | 281 / 3465 | 276 / 3544 | — | — | — | — | — | +2.3% | — | — |

Across all four rounds, use the median of paired ratios. At 128 producers
the combined plan reduced process CPU versus fresh by 12.6% / 6.4%
and changed FPS by +13.6% / +0.3%. Vulkan GPU P50 was 536 µs against
190 µs of plan process CPU. The old scan cost 92% / 138% more CPU
than fresh. Even grouping by backing with pairwise checks cost 26%
more on both. Retain the ordered scan. Untimed counters and timed
medians differ. Without diagnostic counters, binding fell from 265 / 279
to 13 / 15 µs. At 10k resident inputs binding fell from 300 / 306 to
195 / 197 µs. The old 14–15% throughput loss narrowed to 3.0% / 4.2%.
Plan process CPU still exceeded fresh by 2.7% / 4.1%. Retain indexed
checks for their measured reduction over the old implementation.
Keep reuse optional and [investigate the remaining cost](../../TODO.md#follow-up-from-8b).
The 100k case gained 30% / 32% FPS against fresh.

Median first definition build in µs across both backends and all rounds,
then requested bytes retained by that definition. The clean baseline is
the original build, while the isolated old variant includes 16 B of new
pointer fields. The frame peak and retained frame capacities are separate
from the definition. The [window records](../data/vrx-8b/binding/windows.csv)
include setup stages and build counts. The allocation audit recorded no
frame heap requests for any plan variant. All compatible plan windows
retained their setup schedule without a graph rebuild.

| Input | Clean | Old | Slots | Reads | Plan |
|---|---:|---:|---:|---:|---:|
| 128 producers | 141.1 / 150,148 | 149.3 / 150,164 | 152.6 / 152,220 | 148.5 / 154,796 | 158.3 / 156,852 |
| 10k resident | 6.4 / 2540 | 9.1 / 2556 | 9.0 / 2588 | 7.7 / 2624 | 8.6 / 2656 |
| 100k reads | 7.5 / 2544 | 7.8 / 2560 | 8.0 / 2584 | 7.9 / 2620 | 8.9 / 2644 |
| 96 scene | 14.6 / 5090 | 13.9 / 5106 | 14.9 / 5162 | 14.0 / 5234 | 16.9 / 5290 |

### Compact tails

The [eight-window repeat](../data/vrx-8b/compact/) uses 3,001 frames per
window. Entries give the median of each window's frame P50 / P95 / P99
in µs through submission. The first three ratios are paired completed
FPS from the four-window comparison with 7I. F / R separates order.
The last column uses the independent repeat.

| Backend | Scene | Fresh tails | Plan tails | Fresh / 7I | Plan / 7I | Plan / fresh | Repeat plan / fresh |
|---|---|---:|---:|---:|---:|---:|---:|
| SDL | 96-scene | 9.1 / 23.7 / 39.0 | 8.4 / 30.8 / 40.2 | 1.141 / 1.047 | 1.091 / 0.983 | 0.955 / 0.940 | 0.940 / 0.929 |
| SDL | 96-overlay | 12.8 / 43.2 / 51.8 | 11.8 / 39.2 / 48.6 | 0.993 / 1.009 | 0.996 / 1.038 | 1.004 / 1.028 | 1.026 / 1.031 |
| SDL | 512-scene | 11.9 / 35.0 / 43.6 | 11.3 / 37.0 / 45.0 | 1.057 / 1.032 | 1.002 / 1.036 | 0.948 / 1.005 | 0.966 / 0.986 |
| SDL | 512-overlay | 15.9 / 48.3 / 55.9 | 14.9 / 47.4 / 53.1 | 0.965 / 1.008 | 1.013 / 1.010 | 1.051 / 1.002 | 1.009 / 1.047 |
| Vulkan | 96-scene | 8.1 / 31.5 / 41.3 | 7.4 / 36.6 / 40.4 | 0.978 / 1.015 | 0.938 / 0.958 | 0.959 / 0.944 | 0.959 / 0.932 |
| Vulkan | 96-overlay | 13.2 / 40.6 / 48.5 | 14.3 / 41.3 / 49.7 | 1.005 / 0.992 | 0.969 / 1.002 | 0.965 / 1.010 | 0.997 / 1.005 |
| Vulkan | 512-scene | 11.0 / 35.9 / 45.7 | 10.5 / 34.9 / 43.5 | 0.992 / 0.972 | 1.000 / 1.019 | 1.009 / 1.048 | 1.051 / 0.994 |
| Vulkan | 512-overlay | 17.0 / 49.0 / 55.8 | 21.2 / 47.5 / 54.9 | 1.000 / 0.993 | 0.983 / 1.026 | 0.983 / 1.034 | 0.995 / 1.005 |

The 96 scene lost completed FPS against fresh in all eight pairs on
both APIs. Median process CPU fell from 11.38 to 10.88 µs on SDL and
10.80 to 10.30 µs on Vulkan. Median frame P50 also fell, with device
P50 close to 5.8 / 6.3 µs for both paths. This extends the [earlier
compact repeat](reuse.md#compact-repeat). It does not isolate a cause
for the wall time. Keep fresh recording available for short frames.
The [compact follow-up](../../TODO.md#follow-up-from-8b) separates
submission and waits.

### Repeated reads and allocation

[Allocator trials](../data/vrx-8b/binding/profiles.csv) use 100k reads
of one producer, both orders with 32 warm and 101 measured frames.
Each cell lists partition P50 in ms, process ms/frame, completed FPS
and compiling-thread minor faults over the entire window. F runs
7I, fresh, plan. R reverses the order. The two fixed mmap thresholds
share a 64 MiB trim threshold. The default runs clear these overrides.

| Backend | mmap | Order | 7I | Fresh | Plan |
|---|---|---|---:|---:|---:|
| SDL | Default | F | 3.56, 11.19, 89.4, 5 | 3.63, 12.44, 80.4, 8 | 0.87, 9.50, 105.4, 8 |
| SDL | Default | R | 3.55, 11.25, 89.0, 5 | 3.50, 12.14, 82.5, 8 | 0.86, 9.38, 106.6, 8 |
| SDL | 128 KiB | F | 8.04, 15.60, 64.2, 315,732 | 8.18, 17.00, 58.9, 315,736 | 0.86, 9.52, 105.1, 8 |
| SDL | 128 KiB | R | 8.13, 15.88, 63.0, 315,732 | 8.41, 17.25, 58.0, 315,736 | 0.87, 9.49, 105.4, 8 |
| SDL | 32 MiB | F | 3.63, 11.38, 88.0, 5 | 3.62, 12.29, 81.4, 8 | 0.87, 9.51, 105.2, 8 |
| SDL | 32 MiB | R | 3.57, 11.12, 90.0, 5 | 3.62, 12.38, 80.8, 8 | 0.86, 9.41, 106.3, 8 |
| Vulkan | Default | F | 3.44, 10.73, 93.3, 5 | 3.56, 11.70, 85.5, 8 | 0.87, 8.84, 113.2, 8 |
| Vulkan | Default | R | 3.42, 10.64, 94.1, 5 | 3.46, 11.58, 86.4, 8 | 0.87, 8.87, 112.7, 8 |
| Vulkan | 128 KiB | F | 8.12, 15.23, 65.7, 315,731 | 8.31, 16.48, 60.8, 315,752 | 0.87, 8.98, 111.4, 9 |
| Vulkan | 128 KiB | R | 8.03, 15.11, 66.2, 315,731 | 8.31, 16.45, 60.9, 315,752 | 0.87, 8.88, 112.8, 9 |
| Vulkan | 32 MiB | F | 3.43, 10.58, 94.6, 5 | 3.45, 11.55, 86.6, 8 | 0.87, 8.97, 111.5, 8 |
| Vulkan | 32 MiB | R | 3.43, 10.53, 95.1, 5 | 3.46, 11.53, 86.8, 9 | 0.88, 9.15, 109.4, 8 |

The [8.5 order reversal](integration-8.md#paired-results) did not recur
in these windows. Fresh trailed 7I in every pair. At 128 KiB both fresh
implementations faulted about 315,700 times and spent another 4–5 ms
in partition. At defaults and 32 MiB both had single-digit counts, yet
the FPS gap persisted. Faults track the forced allocation penalty.
They do not explain this repeat's gap against 7I or establish a cause
for the historical reversal. Reuse won every comparison here, with 8–9
faults. Keep production allocator settings unchanged.

## Sampled materials

[Material trials](../data/vrx-8b/materials/) use one compatible plan
per process and the same final allocator and shader. At fixed 256 strict
nonbatchable packets only texture zero is selected. Vary declared samples
from 1 through 256. Then hold all 256 imports fixed for 10k objects and
compare ordinary and binned production. Each emits 256 indexed draws
and 10k instances with one 800,000 B transfer. The ordinary producer
gives the compiler 10k packets. The binned producer counts materials,
computes offsets, scatters matrices and records 256 packets.

Untimed runs check each logical ID via its selected matrix, byte address,
indirection record, material and sampler, then compare full images across
backends, binding variants and strategies. The 10k image must match
the strict external CRC `d36e4a91`. Each audit covers nine frames. Timed
runs use five warm frames and 101 measured frames, both orders for every
variant and two more reversed windows for the final ordinary and binned
comparisons. The controls measure setup and binding before testing
persistence. Full regeneration computes the deterministic source key
directly. Persistence includes handle resolution and validation for each
visible slot. Both regenerate transforms, bindings and commands.

### Isolating declarations from packet count

At fixed selection, more declarations mostly increased sharing time.
Median µs across both backends and orders. Diagnostic and throughput
clocks are separate.

| Imports | Old pairs | Old sharing | Plan sharing | Old compile | Plan compile |
|---:|---:|---:|---:|---:|---:|
| 1 | 10 | 0.34 | 0.31 | 23.05 | 19.68 |
| 4 | 28 | 0.58 | 0.45 | 23.29 | 19.70 |
| 16 | 190 | 1.96 | 0.88 | 24.86 | 20.20 |
| 64 | 2278 | 29.33 | 2.06 | 42.67 | 21.89 |
| 128 | 8646 | 69.50 | 3.53 | 95.04 | 24.59 |
| 256 | 33670 | 268.95 | 6.47 | 294.93 | 29.41 |

With 256 imports the offset scan used 764 sort comparisons. Each texture
had a distinct backing. There were no remaining same-backing pairs.
The ordinary producer's candidate count fell from 1,374,790 to 40,039,
and the binned producer's from 35,200 to 1,025. Permissions took
890 → 277 µs and 22.7 → 7.1 µs respectively. One exact material range
check remains per packet. Setup retained 104,532 B with both old scans
and 111,768 B with both changes.

At 256 imports, first two orders only. Each cell gives median compilation
in µs across backends followed by SDL / Vulkan completed FPS.

| Policy | Strict single texture | Ordinary | Binned |
|---|---:|---:|---:|
| Old | 294.9, 2931 / 3094 | 1490.4, 511 / 538 | 315.8, 1858 / 2019 |
| Pairs | 32.8, 14032 / 15852 | 1081.2, 667 / 686 | 47.5, 3845 / 4558 |
| Slots | 33.4, 13589 / 15957 | 1074.7, 668 / 694 | 48.2, 3851 / 4588 |
| Reads | 295.3, 2950 / 3089 | 934.4, 740 / 764 | 300.6, 1968 / 2100 |
| Plan | 29.4, 14731 / 17248 | 668.4, 907 / 966 | 36.7, 4063 / 4835 |

### Holding the plan fixed

Final implementation, four windows. Medians of window P50s in µs.
View includes computing or looking up keys and preparing matrices.
Group covers histogram and offsets. Pack includes binding imports,
reserving storage and writing matrices, including scatter. Compiler
grouping of ordinary packets is inside compile. CPU is process µs per
completed frame.

| Backend and producer | Source | View | Group | Pack | Record | Compile | Replay | Total | CPU | FPS |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| SDL ordinary | Rebuild | 78.1 | 0.0 | 16.0 | 203.5 | 664.5 | 69.1 | 1064.2 | 1083.5 | 923 |
| SDL ordinary | Retain | 89.1 | 0.0 | 15.7 | 207.4 | 661.0 | 68.1 | 1072.5 | 1076.2 | 929 |
| SDL bins | Rebuild | 75.4 | 7.0 | 21.6 | 4.8 | 36.5 | 66.4 | 243.9 | 247.9 | 4023 |
| SDL bins | Retain | 87.8 | 7.5 | 21.7 | 4.8 | 36.6 | 67.2 | 256.6 | 259.4 | 3820 |
| Vulkan ordinary | Rebuild | 76.1 | 0.0 | 16.3 | 206.5 | 664.8 | 26.3 | 1020.7 | 1034.5 | 967 |
| Vulkan ordinary | Retain | 89.5 | 0.0 | 15.9 | 208.6 | 664.3 | 26.0 | 1033.9 | 1044.8 | 957 |
| Vulkan bins | Rebuild | 75.1 | 7.0 | 21.9 | 4.8 | 36.8 | 25.3 | 201.7 | 205.8 | 4759 |
| Vulkan bins | Retain | 86.0 | 7.6 | 21.8 | 4.9 | 36.5 | 25.4 | 212.6 | 214.7 | 4578 |

The table and handles added 646,088 B and median setup of 340–399 µs.
T1 stayed at 80 B per packet, 800,000 B ordinary or 20,480 B binned.
T2 stayed at 11,432 B, 44.66 B per emitted draw. Frame peak was 3,421,496
or 1,004,984 B respectively. Ordinary retention moved paired FPS by +1.5%
on SDL and −1.6% on Vulkan. Binned retention lost 5.4% on both and added
4.3% process CPU. Regenerating this cheap key is faster than following a
handle. Use bins when the producer knows the opaque grouping. The
[external controls](#matched-recording-paths) include explicit VRX,
frame-local recording, plan reuse and sequential bgfx under their
original preparation clock.

## Flecs updates

[CHURN](../data/vrx-8b/churn/) replays the [6H patterns](flecs.md#incremental-extraction-and-replay)
over 100k stable slots, one worker and ten materials. Each hundred changes
includes one migration and one replacement. Selection scans the same
destinations for all policies. Mutation includes both structural operations
and source writes. Full extraction gathers the entire query. Incremental
extraction looks up exact destinations or the union of touched 8- or
64-record pages. Only changed slots publish new descriptions. The actual
copy-on-write storage page stays at 64 entries for all incremental cases.
Publication includes generation checks, page detachment, retirement and
checking every published run against the independently selected schedule.

All strategies project and pack the whole visible set every frame. Each
transfers 8 MB in one region. Audit frames check every record including
untouched gaps against scalar expectations, instance order, all addresses
and a digest of all six images. Physical work matches step by step for
each pattern. Four warm frames precede 21 steady frames in each order.
Percentiles in the summaries are nearest rank. At this length P99 is a
maximum. Stage medians do not sum to a median frame. Total spans the CPU
frame through submission. Wall and process CPU include the final drain.
The same timing boundaries apply to the sampled trials.

All 144 audits and 288 timed windows passed. Median full rebuild FPS
and paired change in completed FPS against that rebuild, SDL / Vulkan.
Both zero-change rows are repeats with identical empty destinations.

| Pattern | Changed | Full FPS | Exact | Page 8 | Page 64 |
|---|---:|---:|---:|---:|---:|
| Clustered | 0% | 753 / 769 | +3.4% / +1.2% | +3.1% / +0.1% | +3.8% / +0.0% |
| Clustered | 1% | 751 / 722 | +3.2% / +0.1% | +1.9% / +1.2% | -0.3% / +0.8% |
| Clustered | 5% | 747 / 716 | -6.6% / -7.4% | -6.4% / -7.9% | -7.1% / -6.9% |
| Clustered | 10% | 658 / 645 | -10.5% / -11.0% | -10.9% / -10.8% | -8.6% / -11.4% |
| Clustered | 15% | 594 / 570 | -13.3% / -14.3% | -12.8% / -13.3% | -13.9% / -14.8% |
| Clustered | 20% | 557 / 543 | -17.9% / -16.9% | -17.3% / -17.2% | -17.2% / -16.9% |
| Clustered | 25% | 511 / 501 | -21.7% / -21.0% | -19.1% / -19.7% | -19.9% / -18.8% |
| Clustered | 50% | 370 / 360 | -25.8% / -26.4% | -25.7% / -26.7% | -25.2% / -25.1% |
| Clustered | 100% | 235 / 235 | -30.0% / -30.1% | -30.2% / -30.3% | -30.3% / -30.2% |
| Scattered | 0% | 768 / 762 | +2.5% / -0.1% | +1.6% / +1.7% | -0.2% / +1.7% |
| Scattered | 1% | 697 / 669 | -9.5% / -9.5% | -17.2% / -14.7% | -30.1% / -31.2% |
| Scattered | 5% | 623 / 607 | -16.0% / -18.0% | -26.7% / -31.4% | -38.9% / -39.2% |
| Scattered | 10% | 587 / 570 | -21.4% / -22.6% | -34.2% / -36.6% | -39.2% / -39.8% |
| Scattered | 15% | 545 / 517 | -22.8% / -21.0% | -34.1% / -32.3% | -37.9% / -37.2% |
| Scattered | 20% | 511 / 493 | -26.0% / -23.4% | -34.6% / -35.3% | -38.2% / -37.0% |
| Scattered | 25% | 465 / 457 | -25.0% / -25.0% | -33.6% / -33.8% | -36.8% / -35.7% |
| Scattered | 50% | 359 / 341 | -29.4% / -27.7% | -35.4% / -33.4% | -35.3% / -35.2% |
| Scattered | 100% | 236 / 237 | -30.1% / -31.6% | -30.0% / -30.3% | -31.2% / -30.3% |

At 10% there were 100 migrations and 100 replacements per step. Median
stage P50s in µs over both orders and backends. Mutation includes those
operations. Extraction alone excludes the cost of publishing the new
revision and resolving each handle for the view.

| Destinations | Policy | Track | Mutate | Extract | Publish | View | Group | Pack | Total | Process CPU | GPU |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Clustered | Full | 119 | 118 | 219 | 0 | 302 | 77 | 178 | 1458 | 1520 | 339 |
| Clustered | Exact | 119 | 113 | 73 | 132 | 521 | 76 | 176 | 1667 | 1701 | 339 |
| Clustered | Page 8 | 119 | 115 | 72 | 129 | 516 | 77 | 176 | 1654 | 1708 | 338 |
| Clustered | Page 64 | 119 | 114 | 73 | 127 | 520 | 77 | 178 | 1659 | 1686 | 338 |
| Scattered | Full | 120 | 268 | 219 | 0 | 301 | 108 | 201 | 1671 | 1708 | 339 |
| Scattered | Exact | 120 | 274 | 151 | 328 | 500 | 108 | 206 | 2162 | 2191 | 338 |
| Scattered | Page 8 | 121 | 274 | 562 | 331 | 506 | 108 | 215 | 2602 | 2649 | 338 |
| Scattered | Page 64 | 120 | 275 | 764 | 329 | 512 | 108 | 215 | 2820 | 2827 | 338 |

One published revision, handles and the slot-to-entity map added
7,239,064 B beyond the common Flecs world, record cache and frame.
Creating them took about 4 ms. This counts reachable requested bytes
once. A concurrent old revision adds a directory and the pages that
diverged. All pages can diverge under scattered updates. Frame peak was
8,006,696–8,010,152 B across densities. One to ten draws used 80–800 B
T1 and 212–608 B T2. No case reduced transfers.

The earlier [6H crossover](flecs.md#incremental-extraction-and-replay)
measured CPU extraction with different publication and rendering costs.
Here extracting just 10% still beat the full query. With scattered updates
at 15%, exact lookup took 190 µs vs 219 µs full. At 20% it took 239 vs
222 µs. Clustered exact lookup still won at 25% (189 vs 219 µs). Once
publication and the per-view traversal are included, exact updates already
lost at 5% clustered and 1% scattered on both APIs. The 1% clustered
difference changed sign between Vulkan runs. Even an empty edit publishes
a fresh directory in this test. It measures the cost of providing a new
change set each step.

For 1% scattered edits, page 8 read 8,000 records and page 64 read
61,952 for 1,000 useful changes. At 5%, page 64 fetched all 100k.
At 10% clustered it fetched only 10,080. Carry exact destinations and a
full rebuild control into [GPU table evaluation](../../TODO-DONE.md#9-add-gpu-driven-rendering-incrementally).
Keep stable geometry and material identities separate from per-view
matrices. Compare rounded updates against their actual byte amplification
and copy count. A CPU record fetch does not measure a GPU table update.
Defer selecting GPU page sizes, scatter and upload thresholds.

## External comparisons

[Integrated controls](../../benchmarks/external/README.md#integrated-controls)
use one cold frame, four warm, 101 continuous and 101 individually drained
frames in each order. Preparation includes the grid or Flecs update.
Renderer wall includes packing through submission. Process CPU includes
preparation and drain. Completed FPS uses completion intervals. Separate
audits compare full images against strict VRX and check work and memory
placement. Temporal scheduling stays disabled. Historical ratios are medians
of matched explicit VRX window FPS ratios, SDL GPU / native Vulkan.

| Group | Windows | vs [8.5](integration-8.md#permanent-controls) | vs [6K.4](backends.md) |
|---|---:|---:|---:|
| [Core](../data/vrx-8b/core/) | 142 | 1.002 / 1.007 | 0.988 / 0.985 |
| [Threads](../data/vrx-8b/threads/) | 88 | 0.992 / 0.988 | 0.980 / 0.987 |
| [Scale](../data/vrx-8b/scale/) | 114 | 0.991 / 1.002 | 0.998 / 1.006 |

Core vs [6L](placement.md#native-vrx-and-bgfx) was 0.981 / 0.978.
All 344 windows matched 8.5 for median draws, T1, T2, bytes, regions and
placement breakdown. Four additional workers raised 50k unique throughput
from 101 / 140 to 113 / 167 FPS while increasing process CPU from
9.94 / 7.15 to 10.88 / 7.95 ms. Competing simulation reduced those rates
to 93 / 131 FPS with median tick P99 of 147 / 284 µs. Sequential bgfx
ran at 149 FPS inline and 123 with four encoders without competition.

| 1M inputs, mean FPS | Draws | VRX SDL / Vulkan | Direct SDL / Vulkan | Sequential bgfx |
|---|---:|---:|---:|---:|
| Repeated | 1 | 65.1 / 64.9 | 85.6 / 85.2 | 21.8, changed placement |
| Mixed | 200,001 | 13.99 / 23.28 | 19.98 / 38.12 | Over limit |
| Unique | 1,000,000 | 1.46 / 6.47 | 1.66 / 8.60 | Over limit |

The 1M grid repeats ten layers with 80 MB uploaded per frame. Preparation
and packing took about 6.6 and 4.6 ms on repeated geometry. On unique
geometry replay reached 598 / 70 ms vs 35 / 36 ms compilation and 21 / 20 ms
GPU P50. bgfx also exceeded 65,535 draws at 100k unique. The 1M repeated
bgfx placement differs from the selected baseline in both orders. Exclude
those two windows from placement-matched comparisons.

### Matched recording paths

All [226 graph windows](../data/vrx-8b/graphs/) and [30 repeats](../data/vrx-8b/graph-repeat/)
matched placement. Mean completed FPS in the first two orders, SDL / Vulkan.
Strict uploads geometry. Resident combines consecutive runs. Bins also
scatter matrices. Sequential bgfx groups resident opaque instances and
uses material order for the last asteroid row. The cases use 10k objects
except the 50k asteroids. See [producer controls](integration-8.md#same-producers-across-recording-paths)
for the image, command and wraparound checks.

| Workload | Explicit | Fresh | Plan | Sequential bgfx |
|---|---:|---:|---:|---:|
| Repeated strict | 851 / 1083 | 517 / 596 | 541 / 636 | 817 |
| Unique strict | 536 / 677 | 387 / 452 | 395 / 466 | 701 |
| Materials strict | 479 / 764 | 346 / 473 | 367 / 501 | 512 |
| Asteroids strict | 144 / 179 | 94 / 108 | 97 / 112 | 142 |
| UI strict | 530 / 652 | 380 / 433 | 394 / 456 | 473 |
| Repeated resident | 7478 / 7509 | 7395 / 7768 | 7377 / 7469 | 7589 |
| Unique resident | 571 / 729 | 404 / 446 | 413 / 487 | 736 |
| UI resident | 538 / 664 | 380 / 443 | 394 / 460 | 468 |
| Materials resident | 2223 / 2442 | 832 / 866 | 943 / 971 | 4246 |
| Materials binned | 4541 / 5464 | 3897 / 4695 | 3972 / 4861 | 4246 |
| Asteroids resident | 555 / 543 | 503 / 514 | 499 / 519 | 552 |
| Asteroids binned | 528 / 542 | 501 / 528 | 500 / 536 | 565 |

Against 8.5 the median plan FPS ratios were 1.054 / 1.057 while fresh
ran at 0.986 / 0.988. Across strict cases fresh reached 71% / 62% of
explicit FPS and plans reached 104% / 105% of fresh. Binned material
plan compilation fell from 313–314 µs in 8.5 to 37 µs against 43 µs
fresh and 12–13 µs explicit. Plan setup cost 111 / 126 µs once. Process CPU
per frame was 252 / 206 µs against 257 / 212 fresh, 219 / 182 explicit
and 236 for bgfx. GPU P50 was 42–46 µs across these VRX paths against
27 µs on bgfx. A separate repeat gave 3964 / 4783 plan FPS and
3871 / 4571 fresh with the same 37 µs plan compilation. Fixed asteroid
bins did not show a consistent plan advantage. Retain the explicit
and frame-local controls.

## Shared checks

[Verification record](../data/vrx-8b/checks.log) · [GPU suite](../data/vrx-8b/gpu.log) · [Graph audit](../data/vrx-8b/graph/) · [RTX placement](../data/vrx-8b/nvidia.log) · [Radeon placement](../data/vrx-8b/radeon.log) · [Offscreen Radeon](../data/vrx-8b/radeon-images.log)

All 52 fresh, 52 plan and 48 chain rows matched 8.5, as did shader,
command, output and chain hashes. The 144 RTX transient rows matched
8.5. Both devices passed eight placements in both modes. The full
warnings-as-errors suite passed on RTX including presentation and
Vulkan recovery. All 20 host suites passed GCC and Clang address,
undefined behavior and leak checks. An additional Clang warnings-as-errors
build stopped on the existing missing `create_color` initializer in
`tests/portable.c`. The Clang sanitizer run retained that warning.
The GCC sanitizer run passed with warnings as errors. All three examples
rebuilt and ran for 12 frames on both backends. All 75 Flecs cases passed.

The [standard runs](../data/vrx-8b/standard/) matched the clean control
and [8.5 repeat](../data/vrx-85/repeat.csv) in all 32 work, storage,
command and transfer rows. Median per-case CPU ratios against 8.5 were
0.981 and 0.973. Against the clean control they were 0.986 and 0.985.
Against 22 common [M1 rows](early.md#1-establish-correctness-and-performance-baselines)
they were 0.727 and 0.730. M1 excluded begin, replicated uploads and had
no graph. See [timing boundaries](../benchmarks.md#sources-and-measurement-boundaries).
These small samples cannot establish tail improvements.

On repeat, recording and compilation took 14.12 and 30.33 ns per
optimized unique input at 100k. Each used 80 B T1 and about 68 B T2.
Peak working storage was 31,200,268 B. All 8 MB were useful and 100,001
requests became one transfer. Four workers recorded identical inputs
3.03× faster than one. The demos matched all 480,000 pixels and moved
148 B in three regions. GPU medians were 7.584 and 7.504 µs over 12
frames each vs 8.432 µs clean, 9.248 and 7.280 µs in 8.5, and 10.048 µs
in M1. Host time includes presentation waits.

## Reproduction

Linux 7.3.0-23-generic x86-64, Ryzen 7 7800X3D, glibc 2.44, GCC 15.3,
SDL 3.5.0, Vulkan 1.4.357. Timing uses the RTX 5080, driver 620.73.04
and X11. Radeon integrated graphics with RADV 26.2.4 covers additional
offscreen checks. No pinned cores or locked GPU clocks. The desktop
was active and some builds and Radeon checks overlapped scaling. Treat
small wall and CPU differences cautiously. These are synthetic scenes.

Use [pinned dependencies](../../benchmarks/external/README.md#reproduction)
including Flecs `fa6554710` and bgfx `480b30456`. [Shader hashes](../data/vrx-8b/shaders.sha256)
match 8.5. Graph binaries use GNU C11, `-O2 -Wall -Wextra -Werror -pthread`.
External timing uses `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread`. Diagnostic
builds retain assertions. Use fresh output directories from the repository
root with full history. Run one throughput suite at a time.

1. For the [baseline](../data/vrx-8b/base/) use the unchanged `5a119db`
   tree and the [paired reuse commands](reuse.md#reproduction) without
   repeat flags. Run `bash benchmarks/run.sh --gpu` there and in the new tree.
2. Run [integrated controls](../../benchmarks/external/README.md#integrated-controls)
   for `core threads scale graphs graph-repeat`. Run the [binding controls](../../benchmarks/vrx/gpu/graph/README.md#binding-controls)
   and the [element comparison](../../benchmarks/external/README.md#persistent-elements).
   Repeat just the effect audit and placement with `SDL_VIDEO_DRIVER` unset
   and `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json`.
3. Run the shared checks below with the same fresh output root and
   the NVIDIA environment used for timing. The [Radeon checks](../data/vrx-8b/radeon.log)
   use the offscreen environment above.

```bash
set -euo pipefail
out=$(mktemp -d)
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
bash examples/smoke.sh
bash format.sh --check
git diff --check
for name in short short-repeat; do
    bash benchmarks/run.sh --gpu > "$out/$name.out"
    awk -F, 'NF==43' "$out/$name.out" > "$out/$name.csv"
    grep -E '^(frame|images|timestamp_device|gpu_frame)=' "$out/$name.out" > "$out/$name.log"
done
```

Replay archived samples on CPU with Bash and Python 3.

```bash
set -euo pipefail
data=docs/data/vrx-8b
graph=benchmarks/vrx/gpu/graph
for group in core threads scale graphs graph-repeat; do
    python3 -B benchmarks/external/integrated.py "$group" "$data/$group" | cmp - <(gzip -cdf "$data/$group"/summary.csv*)
done
for group in base binding compact; do
    opts=()
    if [[ $group == binding ]]; then opts=(--binding); fi
    if [[ $group == compact ]]; then opts=(--compact-repeat); fi
    python3 -B "$graph/paired.py" "$data/$group" --reuse "${opts[@]}" | cmp - <(gzip -cdf "$data/$group"/summary.csv*)
done
for api in radeon nvidia; do
    python3 -B "$graph/integration.py" "$data/effects/$api" --effects | cmp - "$data/effects/$api/effects.csv"
done
python3 -B "$graph/binding.py" "$data/binding" | cmp - "$data/binding/profiles.csv"
for group in materials churn; do
    python3 -B benchmarks/external/elements.py "$group" "$data/$group" | cmp - <(gzip -cdf "$data/$group"/summary.csv*)
done
```
