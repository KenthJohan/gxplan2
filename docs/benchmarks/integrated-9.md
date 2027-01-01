# 9.6 Integrated verification and strategy selection

**Keep selection explicit.** For the same two views, knowing a visible
range removes about 29 µs of CPU preparation. Reusing the plan alone
saves about 1 µs of compilation. Two scenes with 87.52% empty commands
give different returns on device counts. An automatic policy would need
workload information that the compiler lacks, sometimes until after
execution. No measured decision rule merits a per-frame search or
readback. The compiler now proves a fixed stride for uniform direct packet arenas. The public API and worker allocation path are unchanged.

The [independent review](integrated-9-review.md) checks the committed
revision against both checklists and repeats the image and CPU plan controls.

## Selection by workload

| Application knowledge | SDL GPU on Vulkan | Owned native Vulkan on RTX | Permanent comparison |
|---|---|---|---|
| Stable addresses and occupancy | Resident payload when retention fits | Same | Repack, full copy, static |
| Clustered edits with slot history | Explicit rounded copies at low rates | Same | Exact, 8 and 64 records, scatter and repack |
| Scattered edits or a full rewrite | Repack | Repack | Charge source packing and every copy |
| Known ordered instances | Direct instanced per legal group | Same | Direct individual and CPU single indirect |
| Populated, changing frusta, repeated geometry | One generated instanced command per view | Same | CPU list on fresh graph and plan |
| Sparse or known ranges | Keep CPU alternative | Same | Repeat with full uploads and varying contention |
| Many compatible mixed draws | Fixed run if enabled | Fixed run | Individual calls with identical words |
| Large sparse unique run like scene 7 | Fixed within enabled limits | Compact and fetch device count | Compact padded and uncompressed fixed |
| Useful current-frame coverage proof | Application experiment | Same | Frustum and no-culling oracle |

These choices describe measured conditions. Preserve direct individual
draws for distinct effects and incompatible state. Use [the compiler](../architecture.md#visibility-producers-in-the-application)
to order, schedule dependencies, batch legal direct inputs and validate
the declared stream. The application owns grouping, capacity, stable
object order, material compatibility, update history, culling policy
and the value of lower latency versus higher throughput. No producer
may cross an observable boundary to obtain these gains.

## What was measured

[Raw archive](../data/vrx-9/integrated/) for 2026-12-30. Linux x86-64,
Ryzen 7 7800X3D, RTX 5080, driver 620.85.02, Vulkan headers 1.4.357,
SDL 3.5.0, GCC 15.3, shaderc 2026.3. GPU device ID 11266, vendor
4318. Historical RTX driver 620.73.04 differs. Repeat the original
9.1–9.5 controls from `678ff78` on the current system before using
historical comparisons. The initial comparisons use the existing renderer with new application controls, tests and instrumentation. A separate confirmation series uses the corrected gather loop. No temporal policy participates. Runs are
serial except for intended rendering workers and the named simulation.
No claim of an isolated OS, locked clocks or independent GPU queues.

Visibility API 0 / 1 / 2 means VRX SDL, VRX Vulkan and direct Vulkan.
The [external API numbers](../../benchmarks/external/native.py) differ.
Use two orders and fresh processes unless specified. The visibility
windows warm six frames, run 101 continuously through final drain, then
101 individually drained for nearest-rank P50/P95/P99. Each starts at
step zero. FPS uses elapsed wall time. CPU is aggregate process time per
continuous frame. Cold is the first frame through submission. Base
includes device and common setup. Setup includes plan build and pipeline
creation. Stage medians use the continuous window. Raw times are ns and
storage is bytes. Ratios are medians of like-for-like per-order ratios,
including both APIs where applicable. A pair is one matched case, API
and repeat. Do not divide pooled medians or add stage medians. Two
orders cannot establish small effects or stable extreme tails.

Full device timestamps cover the command buffer. The pre-render span
includes copies, dispatches and transitions. Detailed dispatch intervals
use bottom-of-pipe markers. Gaps include barriers, pipeline work and
instrumentation. They cannot isolate pure barrier latency. Light runs
omit per-draw and internal stage probes while retaining window and device
clocks. [9.5 attribution](runs.md#measurement-boundaries) also applies.
Retained Vulkan allocations and their peak exclude driver internals.
Process RSS, occupied compiler bytes, reserved stream and frozen storage
are distinct counters. Readback, validation layers and image comparisons
run outside performance measurements.

## Tables and fixed visibility

The [unchanged 100k transforms](../data/vrx-9/integrated/tables/)
give the following medians across both APIs and both orders.
[9.1](driven.md#full-uploads-and-unchanged-records) used the same
geometry, strict order and one lit pixel per object.

| Transfer per frame | One draw FPS | 1,000 draws FPS | One draw GPU µs | One draw P99 µs |
|---|---:|---:|---:|---:|
| Repack 8 MB | 1642 | 1246 | 342 | 813 |
| Full table copy 14.4 MB | 1541 | 1152 | 362 | 923 |
| Static 1.6 MB | 3392 | 2114 | 118 | 581 |

Static retains 19.2 MB for three payloads and 1.2 MB of CPU stamps.
A full copy pays both staging and device copy. For [incremental
updates](../data/vrx-9/integrated/updates/), 216 audits and 432 timed
cases include slot catch-up. Use [the 9.2 definitions](driven.md#matched-workloads)
and 31 frames per window. At 10% the useful edit payload is 657,536 B.
All policies also transfer 1.6 MB of records. Clustered 64-record pages
use 2,923,008 B total, three copies and 2,267,056 B peak working storage.
Relative to repacking they deliver 1.369× FPS, 0.733× CPU, 0.451× GPU
and 0.785× drained P99. FPS wins all four pairs at each clustered
rate through 50% (1.057× there) and loses all four at 100% (0.872×).
Use the strong low-rate region as a control. The step between 50 and
100% gives no exact crossover.

At 10% scattered, exact traffic takes 7,920 copies including records
and delivers 0.058× FPS. Rounding to 64 records covers the entire table.
Scatter uses 2,298,632 B and two copies but delivers 0.876× FPS at
1.149× CPU and 0.468× GPU. No nonzero scattered rate tested gave
scatter a win over repacking in either order. This conclusion includes
CPU packing and the cost of finding changed records. Revisit with a
pre-existing dirty list or measured transfer bottleneck.

For [10k fixed inputs](../data/vrx-9/integrated/indirect-light/),
direct instancing versus one draw per object yields 11.596× repeated,
3.247× mixed and 0.992× unique FPS. One, 2,001 and 10k draws remain.
Holding those draws fixed and switching only to CPU-filled single
indirect commands yields 0.968×, 0.828× and 0.793× across both VRX
paths and direct Vulkan. Mixed and unique lose all six pairs each,
with P99 1.337× and 1.307×. The [detailed run](../data/vrx-9/integrated/indirect-time/)
counts actual calls. Extra arguments, validation and driver work are
included. Retain the single indirect interface for generated work.
The fixed input test does not measure a visibility algorithm.

## Full-upload visibility

[Original detailed](../data/vrx-9/integrated/v-counted/) and
[light](../data/vrx-9/integrated/v-light/) repeats use the
[9.4 traces](visibility.md#matched-workloads). GPU single versus fresh
CPU instancing gives about 1.37×, 1.02× and 1.12× light FPS for populated,
sparse and sorted respectively. A [new matched series](../data/vrx-9/integrated/plans-light/)
retains both controls and adds CPU instancing on a reused plan. A
full payload and camera for each view cost 1,280,224 B together.
The CPU list reorders the payload during packing and adds 16 B per
selected record. Sorted input uses a known contiguous range. GPU
generation always gets the frustum and original order.

| Populated, light | Fresh CPU | Plan CPU | Plan GPU |
|---|---:|---:|---:|
| FPS | 7558 | 7812 | 10099 |
| CPU µs | 130.8 | 127.2 | 82.7 |
| One-time plan µs | — | 11.56 | 22.38 |
| Frustum and list / pack µs | 30.25 / 56.13 | 29.14 / 57.59 | 0.10 / 53.88 |
| Record including slot wait µs | 2.00 | 1.70 | 20.61 |
| Compile including instance table µs | 7.14 | 6.07 | 2.43 |
| Within compile, instantiate / table µs | — / 4.65 | 0.41 / 4.55 | 0.94 / 0.02 |
| Validate / replay µs | 21.94 / 5.28 | 21.90 / 5.17 | 0.63 / 12.38 |
| GPU total / generation / render µs | 72.26 / 0 / 11.36 | 71.14 / 0 / 11.46 | 87.78 / 20.21 / 12.34 |
| Mean transferred B | 1,459,205 | 1,459,205 | 1,280,224 |
| T1 / T2 B | 160 / 416 | 160 / 416 | 240 / 776 |
| Peak occupied B | 1,513,188 | 1,512,388 | 1,290,572 |
| Drained P50 / P95 / P99 µs | 202 / 234 / 302 | 199 / 225 / 312 | 163 / 188 / 282 |

Plan reuse alone gave 1.023× light and 0.998× [detailed](../data/vrx-9/integrated/plans-detail/)
populated FPS. GPU over CPU plan gave 1.281× and 1.353×, winning all
eight comparisons, at 1.236× and 1.214× GPU time. The extra three-slot
output storage is about 1.03 MB. This is a CPU saving with spare GPU
capacity. Sparse light FPS was 1.012×, detailed 0.993×. Light drained
P50 got 6.9% worse. With known contiguous ranges host preparation falls
to 0.08 µs. GPU won only two of four sorted pairs in each setting and
raised light P50 by 2.2%. Retain CPU visibility for sparse inputs and
the explicit range for ordered producers.

### Simulation beside visibility

The [independent Flecs process](../data/vrx-9/integrated/compete/)
uses 100k transforms and eight simulation threads on CPUs 4–7 shared
with the renderer. Repeat the full-upload light matrix twice, reversing
strategy order and whether the simulation runs first. Absolute monotonic
clocks enclose each window. Verify continuous ordered ticks and count
only ticks fully contained in the throughput window. Minimum 24 for
CPU plan and 27 for GPU single. Median per-trial tick P50 was 207
and 202 µs respectively. Renderer process CPU excludes Flecs.

| GPU single / instanced plan | Idle FPS | Busy FPS and wins | Busy CPU / GPU | Busy P50 / P95 / P99 |
|---|---:|---:|---:|---:|
| Populated | 1.286 | 1.378, 4/4 | 0.562 / 1.215 | 0.787 / 0.838 / 0.701 |
| Sparse | 1.009 | 0.945, 0/4 | 0.888 / 1.318 | 1.023 / 1.002 / 1.071 |
| Sorted | 1.079 | 1.039, 3/4 | 0.726 / 1.226 | 0.983 / 0.880 / 0.876 |

The marginal cases change across campaigns. The consistent populated
advantage survives sharing cores. A known range needs no host frustum
walk. Keep it as a control even where a particular GPU run wins.

## Prefix scaling

Both [original scatter shaders](../../vendor/vrx/tests/runs.comp)
reduce all preceding 128-candidate block totals. That is B(B−1)/2
total reads for B blocks, split over 128 lanes per group. It saves a
dispatch and can hit in cache. Unordered atomic allocation changes
observable order. Subgroup width assumptions constrain portability.
A recursive tree can distribute a large top level but introduces
more dispatch boundaries and lifetime tracking. Instead test an
[in-place hierarchy](../../vendor/vrx/tests/scan.comp). One extra
workgroup per view scans contiguous spans, combines 128 span totals
by a synchronized shared scan, then writes inclusive block prefixes.
Scatter reads the previous prefix for the carry and the last inclusive
value for requested counts. Empty, clamped and partial blocks use
the same rules. Pair command and record counts without coupling
their overflow.

The new global work is linear, with two reads and one write per
block plus one preceding prefix per later group. The longest span
is 16 at 2,048 blocks. One workgroup limits concurrency beyond the
tested range. Shared storage is 512 B for single counts or 1,024 B
for pairs. This reuses the exact block-total slice with an explicit
successor version. Two views move from four dispatches to six,
adding one compute dependency per view, 176 B of T2 and 1,368 B of
peak compiler storage. No additional device output buffer is needed.
At 262,141 candidates, per-slot scratch including records and guards
is 10,502,152 B (single) or 18,120,640 B (paired, 32,768 slots per
view). With three slots, paired retained Vulkan allocations rose
from 277,058,544 to 277,058,928 B on native and remained 352,519,728 B
on SDL. Full payload uploads alone reach 33,554,272 B per frame.

[Light](../data/vrx-9/integrated/scan-light/) hierarchical / original
with 1,024 visible per view and identical mesh, ranks, record order
and pixels on the 1024² sweep target. The pair column includes
padded on both paths and counted on native.

| Candidates / blocks per view | Single FPS | Paired FPS | Single / paired GPU time | Single / paired generation |
|---|---:|---:|---:|---:|
| 1,024 / 8 | 0.884 | 0.894 | 1.146 / 1.239 | 1.265 / 1.431 |
| 10,000 / 79 | 0.956 | 0.923 | 1.041 / 1.052 | 1.249 / 1.453 |
| 65,535 / 512 | 0.995 | 0.991 | 1.002 / 1.013 | 1.229 / 1.215 |
| 131,075 / 1,025 | 0.997 | 0.995 | 1.000 / 1.014 | 1.125 / 1.229 |
| 262,141 / 2,048 | 0.997 | 0.991 | 1.005 / 1.025 | 1.066 / 1.156 |

At 65,535 candidates, varying visibility alone from empty to 8,192,
32,768 and full gave 0.993×, 0.995×, 0.998× and 0.995× FPS across
both output formats. [Detailed](../data/vrx-9/integrated/scan-detail/)
largest-case pooled scatter fell from 7.28 to 5.01 µs, while generation
rose from 79.17 to 86.98 µs. Paired FPS there was 1.002× with probes,
0.991× without. Keep the original on RTX through this measured range.
The asymptotic savings do not establish a delivery crossover. Keep
the hierarchy as a control for other devices and larger, resident inputs.

### Second device

[Native Radeon light](../data/vrx-9/integrated/native-scan-light/)
and [detailed](../data/vrx-9/integrated/native-scan-detail/)
run the same single, padded and counted scans on the 7800X3D iGPU
(RADV RAPHAEL_MENDOCINO, Mesa 26.2.4, vendor 4098, device 5710).
The enabled three features and limit 4,294,967,295 were checked
independently of RTX. All [54 audit cases](../data/vrx-9/integrated/native-scan-audit/)
match the same CPU predictions.

| Candidates per view | Single FPS light / detailed | Paired FPS light / detailed | Light generation single / paired |
|---|---:|---:|---:|
| 1024 | 0.959 / 0.960 | 0.959 / 0.961 | 1.257 / 1.216 |
| 10000 | 1.002 / 1.020 | 1.008 / 1.004 | 1.048 / 1.029 |
| 65535 | 1.021 / 1.036 | 1.012 / 1.011 | 0.946 / 0.964 |
| 131075 | 1.046 / 1.043 | 1.027 / 1.028 | 0.902 / 0.925 |
| 262141 | 0.997 / 0.988 | 1.012 / 1.024 | 0.843 / 0.883 |

Keep the original for small inputs. Use the hierarchy as the explicit
large-scene comparison here, especially at 1,025 blocks where all
twelve FPS pairs won, GPU time fell 4.3% single and 2.9% paired with
light counters and P99 fell 5.5% and 2.1%. At 512 blocks the four
additional densities from empty through full won 23/24 light pairs,
with 1.1–1.8% median gains. The largest single case saved 6.6% device
time with no reliable throughput gain. That rules out even a simple
monotone size cutoff on this system. This second-device result covers
native scans only.

## Grouping and device counts

First repeat [all 121 cases](runs.md#workloads-and-attribution)
with [detailed](../data/vrx-9/integrated/runs/) and
[light](../data/vrx-9/integrated/runs-light/) probes. On both VRX
paths the following light FPS medians show the integrated effect.
Counted uses native only. CPU direct, instanced and CPU indirect
are frame-local. Generated work reuses plans. These columns include
differences in recording, table construction, transfers, number
of commands and physical rendering.

| Scene | Direct individual | Instanced | CPU indirect | GPU single | GPU individual | Fixed | Compact fixed | Counted |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 6 repeated | 1744 | 9724 | 9637 | 10556 | 5231 | 9358 | 9314 | 9616 |
| 8 mixed changing | 397 | 2088 | 1661 | — | 5314 | 9945 | 10009 | 10288 |
| 9 unique changing | 361 | 363 | 280 | — | 934 | 5690 | 5356 | 6046 |

Isolate each change within the same API. Include direct Vulkan
for all run modes it supports. Individual and fixed fetch identical
slots. Fixed issues two native calls instead of 2,500 or 20,000
on these drivers. All fixed slots, including empty ones, execute.
Compact fixed changes the placement and fills the tail with zero
commands. Counted consumes only the generated prefix from the very
same bytes. All retain explicit count, arguments, records and
flags. A physical counted command count comes from the post-fence
audit of the prefix and enabled API semantics. The light counter
comes from detailed traces and checked work predictions. It does not measure hardware execution directly.

| Change | Light wins | FPS light / detailed | Light CPU / GPU | Light drained P50 / P95 / P99 |
|---|---:|---:|---:|---:|
| Fixed over individual, scenes 3–9 | 42/42 | 1.890 / 1.900 | 0.428 / 0.716 | 0.573 / 0.585 / 0.586 |
| Fixed over single, repeated | 0/4 | 0.879 / 0.855 | 0.974 / 1.167 | 1.116 / 1.064 / 0.997 |
| Counted over fixed, mixed scene 5 | 4/4 | 1.042 / 1.049 | 1.018 / 0.942 | 0.958 / 0.979 / 1.089 |
| Compact padded over fixed, unique scene 7 | 0/6 | 0.932 / 0.925 | 0.978 / 1.064 | 1.037 / 1.023 / 1.036 |
| Counted over compact padded, scene 7 | 4/4 | 1.400 / 1.393 | 0.972 / 0.699 | 0.785 / 0.779 / 0.795 |
| Counted over fixed, scene 7 | 4/4 | 1.292 / 1.278 | 0.964 / 0.740 | 0.822 / 0.827 / 0.854 |
| Counted over fixed, scene 9 | 4/4 | 1.060 / 1.045 | 1.011 / 0.913 | 0.950 / 0.973 / 0.964 |

At 87.52% empty, 312 of 2,500 mixed and 2,496 of 20,000 unique slots
are occupied. The first result is sensitive to tails and disagrees
with earlier [9.5 repeatability](runs.md#repeatability-and-selection)
at small widths. The second repeats the earlier 25.3% FPS benefit.
Across mixed scenes 3–5 the light count gain was 0.7% with 7/12 wins.
Keep fixed as the mixed control and counted for sparse large unique.

### Separating occupancy from capacity

[Detailed](../data/vrx-9/integrated/density-detail/) and
[light](../data/vrx-9/integrated/density-light/) sweeps hold 125
meshes, 10k candidates, 1,248 visible instances and 156 occupied
commands per view fixed. Only allocation width changes. The extra
slots are zeroed by the final group. Comparing counted against **itself**
across widths holds executed work fixed. Comparing counted against
padded within each row holds generation fixed.

| Total slots | Empty | Fixed / individual FPS | Padded / fixed FPS | Counted / padded FPS | Counted / fixed FPS | Counted / fixed P99 |
|---|---:|---:|---:|---:|---:|---:|
| 2500 | 87.52% | 1.919 | 1.004 | 1.048 | 1.039 | 1.325 |
| 5000 | 93.76% | 2.655 | 0.967 | 1.148 | 1.116 | 1.041 |
| 10000 | 96.88% | 4.328 | 1.009 | 1.254 | 1.293 | 0.853 |
| 20000 | 98.44% | 6.430 | 1.002 | 1.556 | 1.546 | 0.736 |

In the first native detailed repeat, adding 17,500 zero commands cost
350,000 B per slot. Counted generation increased 19.49 → 32.19 µs,
including gaps of 15.78 → 28.77 µs. Counted rendering moved from 10.59
to 11.55 µs. Padded rendering rose 14.62 → 65.79 µs. Charge the whole
generation interval for tail writes. Timestamp placement can put
dispatch work in the gap before the reader.

At 2,500 slots and 2,496 instances, distributing one, two, four or
eight instances per occupied command gave counted / fixed light FPS
0.986, 1.065, 1.007 and 1.039. Fixing 312 occupied instead gave 1.017,
1.047, 1.029 and 1.039. Neither gives a monotonic criterion. With
eight per command and one view, the ratio was 1.135 light but 1.060
detailed. Changing material, pipeline or both across the two views
gave 1.027, 1.046 and 1.031 light. Each already requires a separate
call. The material changes sampled output, while distinct pipeline
handles implement identical shading. Compare strategies within each
state case. This does not measure incoherent changes inside a run.
At 20,000 slots with width one, switching only from 125 meshes to
10,000 gave 1.281 and 1.291. Density and capacity explain much of
the return without attributing it to a mesh name.

Across all 242 matched 9.5 windows detailed / light FPS was 0.995×,
CPU 1.009×, GPU 1.001× and P99 1.020×. For the new plan, scan and
density matrices FPS ratios were 0.991×, 0.998× and 0.990×.
Density CPU reached 1.025× and P99 1.036×. Small wins are sensitive
to instrumentation and independent process variation.

## Current-frame coverage

Keep [the moving opaque triangle](runs.md#current-frame-occlusion)
separate. A conservative test rejects only fully covered projections.
No previous-frame input, depth prepass or pyramid is used. Camera
movement and cuts change which geometry is exposed. Verify against
all 20,000 instances with culling disabled and against frustum alone.
The proof and foreground motion are charged in preparation, packing
and generation. The same 1,280,224 B transfer, four dispatches,
two draws and 400,760 B per-slot scratch apply to both GPU paths.
There is no incremental depth storage. In the first native light
high-coverage pair generation took 17.86 / 17.82 µs and total device
time fell from 89.89 to 81.66 µs.

| Frustum → coverage mean instances | FPS light / detailed | GPU light / detailed | Light P50 / P95 / P99 | Detailed P50 / P95 / P99 |
|---|---:|---:|---:|---:|
| Low 19901 → 19637 | 1.008 / 0.996 | 0.998 / 0.996 | 0.986 / 0.971 / 0.981 | 0.999 / 0.927 / 0.973 |
| Medium 19901 → 10820 | 1.064 / 1.047 | 0.931 / 0.942 | 0.959 / 0.926 / 0.859 | 0.955 / 0.974 / 1.003 |
| High 19901 → 836 | 1.089 / 1.096 | 0.886 / 0.897 | 0.939 / 0.965 / 0.972 | 0.946 / 0.953 / 0.978 |
| Cut 18271 → 5518 | 1.054 / 1.069 | 0.928 / 0.923 | 0.954 / 0.970 / 0.912 | 0.993 / 0.988 / 0.991 |

Compared to the CPU instanced no-culling oracle, light FPS improved
1.317×, 1.363×, 1.413× and 1.339× respectively. Device time **rose**
1.161×, 1.102×, 1.043× and 1.071×. Only the frustum comparison
isolates the additional coverage test. Low opportunity gives no
stable return. This scene does not justify reusable renderer policy.
An alternative must pay for its own depth, storage, transitions and
refresh after disocclusion. No extrapolation to a GPU-bound scene.

## Separate Vulkan experiments

[Independent executable](../../benchmarks/vrx/gpu/driven/isolated/grid.c)
and [raw trials](../data/vrx-9/integrated/grid/) use a separate Vulkan
1.3 device with dynamic rendering. No optional feature is enabled
in the primary controls by these tests. Each experiment has its own
packed baseline and four alternating orders. Every one of 12 debug
images per variant checks the material, tile column and both local
coordinates at every pixel. Timing uses six warm frames, 101 continuous
and 101 drained, three fences, one ordered target, no timed download.
Timestamps bracket recording on the device including the target
transition. CPU time covers process work in the continuous window.

| Variant / control | FPS wins | FPS | CPU | GPU | Drained P50 / P95 / P99 |
|---|---:|---:|---:|---:|---:|
| Packed / 64 descriptor groups | 1/4 | 0.898 | 0.828 | 1.013 | 0.994 / 0.897 / 0.668 |
| Nonuniform array / packed | 3/4 | 1.069 | 1.008 | 0.986 | 0.987 / 0.962 / 0.995 |
| Meshlets / fresh packed | 4/4 | 1.694 | 0.849 | 0.520 | 0.690 / 0.648 / 0.554 |

The bounded bindless case indexes 64 storage buffer descriptors,
checking and enabling nonuniform storage indexing. Packed uses
one buffer. Both record one draw in about 1.8 µs versus 3.5 µs for
64 binds and draws, with 1,851,392 B retained. The packed control
itself varied from 25.4k to 28.1k FPS between series. Defer descriptor
policy. No unbounded arrays, texture indexing or streaming claim.

The mesh case enables `VK_EXT_mesh_shader` and checks output, group
and dispatch limits. Each of 4,096 tiles computes the same 25 procedural
vertices and 32 triangles. One mesh dispatch with three local indices
packed into each 32-bit word replaces one indexed draw with three
absolute 32-bit indices per triangle. GPU median fell from 30.54 to
15.87 µs, FPS rose from 28,120 to 47,556 and retained bytes fell to
802,816. This combines execution and topology compression. Keep it
as a positive isolated control. Real mesh construction, vertex data,
state changes, culling and a matched compressed indexed alternative
are outside this experiment. It does not justify a VRX mesh API.


## Disabled direct paths

The historical build names below are the last controls before 9.1
(`537d503`), 9.3 (`56a0bcb`), 9.4 (`a3c5b97`) and 9.5 (`d729bb7`).
Compare to `678ff78` with the same compiler, device, affinity, assets
and instrumentation. The [resident pairs](../data/vrx-9/integrated/repeated/)
and [additional direct pairs](../data/vrx-9/integrated/indirect-pairs/)
alternate build order four times with both settings. A repeated 10k
resident draw supplies one 80 B packet and one 208 B T2 stream for 10k
instances. Unique supplies 800,000 B of T1 and 680,140 B of T2.
Both transfer 800,000 B. Ratios use the host window through final drain
as described below. Keep this distinct from the 100k-packet case.

| Earlier reference and workload | FPS wins | FPS | Compile | Validate | Replay | CPU | GPU | Drained P50 / P95 / P99 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Pre-9.1 unique Vulkan 10k | 1/8 | 0.978 | 1.074 | 1.094 | 0.987 | 1.023 | 0.998 | 1.029 / 1.029 / 1.016 |
| Pre-9.1 unique SDL 10k | 1/8 | 0.979 | 1.075 | 1.039 | 1.011 | 1.022 | 0.996 | 1.023 / 1.020 / 1.048 |
| Pre-9.3 explicit Vulkan 10k | 0/8 | 0.984 | 1.042 | 1.078 | 0.991 | 1.016 | 0.997 | 1.027 / 1.037 / 1.043 |
| Pre-9.3 fresh Vulkan 10k | 1/8 | 0.987 | 1.017 | 1.043 | 0.987 | 1.011 | 0.996 | 1.017 / 1.009 / 1.028 |
| Pre-9.3 explicit SDL 10k | 1/8 | 0.989 | 1.047 | 1.029 | 0.998 | 1.011 | 0.996 | 1.014 / 1.020 / 1.082 |
| Pre-9.3 fresh SDL 10k | 3/8 | 0.995 | 1.007 | 1.012 | 0.997 | 1.005 | 0.995 | 1.014 / 1.016 / 1.015 |
| Pre-9.3 SDL 50k dynamic busy | 2/8 | 0.972 | 1.038 | 1.107 | 1.006 | 1.029 | 0.999 | 1.015 / 1.011 / 1.001 |
| Pre-9.3 Vulkan 50k dynamic busy | 0/8 | 0.973 | 1.049 | 1.081 | 1.010 | 1.029 | 1.002 | 1.025 / 1.035 / 1.029 |
| Pre-9.5 repeated SDL 10k | 3/8 | 0.982 | 0.999 | 1.030 | 0.989 | 1.022 | 1.000 | 1.005 / 0.999 / 0.872 |
| Pre-9.5 repeated Vulkan 10k | 6/8 | 1.021 | 0.998 | 1.031 | 0.994 | 0.994 | 0.998 | 0.998 / 1.033 / 1.126 |

On unique Vulkan against pre-9.1, validation moved from 249.7 to
273.7 µs, compilation from 293.8 to 315.6 and replay from 625.1 to
616.3. Validation ratios were 1.094 detailed and 1.093 light, FPS
0.980 and 0.973 and P99 1.039 and 0.949. Increased **median** latency
reproduced. The direction of the extreme tail changed. Comparing the
same control to pre-9.5 instead gave 1.005× validation and 1.011× FPS.
For 50k dynamic busy Vulkan and SDL the ratios against pre-9.5
were 1.025× and 1.011× FPS. A revision comparison includes all
intervening changes, compiler placement and driver variation.

[One extra worker](../data/vrx-9/integrated/disabled/) and two orders
per counter setting isolate the pre-9.4 comparison. Keep the same
geometry policy across the first two rows. Switch only residency
in the last. The final two columns give ratios under simulation.

| Unique workload | SDL FPS idle / busy | Vulkan FPS idle / busy | SDL validate / replay / CPU / P99 | Vulkan validate / replay / CPU / P99 |
|---|---:|---:|---:|---:|
| 10k resident | 0.979 / 0.978 | 0.989 / 0.996 | 0.988 / 1.007 / 1.014 / 0.994 | 1.011 / 0.999 / 1.007 / 1.003 |
| 50k resident | 1.011 / 1.003 | 0.994 / 0.995 | 0.969 / 1.010 / 1.003 / 0.992 | 1.007 / 1.000 / 1.007 / 1.017 |
| 50k dynamic | 1.013 / 0.992 | 1.004 / 1.017 | 0.994 / 0.998 / 1.006 / 1.046 | 0.997 / 0.985 / 0.986 / 0.932 |

The previous 50k drop is sensitive to revision, simulation and
residency. SDL dynamic busy FPS gave 0.992× detailed and 0.996× light,
Vulkan 1.010× and 1.047×. Keep this separate from the pre-9.3 loss.
A replay clock includes driver calls. These data cannot attribute
driver internals or explain all of the host changes.

### Host validation and placement

[Alternating d729bb7 and 678ff78](../data/vrx-9/integrated/paired94/)
with both probe settings reproduced the populated two-view instanced
validation change in all eight pairs. Window medians span 20.198–20.298
versus 21.881–21.971 µs. Light FPS ratios were 0.967 SDL and 0.999
Vulkan, detailed 0.983 and 0.997. Light replay was within 1% on both,
while P99 increased 7.0% and 8.6%. Detailed P99 ratios were 0.801
and 1.140. Treat the host change as real and the tail as unsettled.

[Sealed-host trials](../data/vrx-9/integrated/host/) use the same
two allocations, input counts and owner checks per pair. Pin one
thread to CPU 4. No driver, recording or replay participates.
Mutate every field of the final record and check rejection, then
restore it and repeat validation 31 times after two warm passes.
Each estimate below uses the median of those samples per process,
then the median across six pairs and four code offsets, ordinary
allocation. The [probe](../../benchmarks/vrx/gpu/driven/host.c)
changes one variable at a time.

| 10k records on 678ff78 | µs | ns per record including fixed cost |
|---|---:|---:|
| One input, no logical IDs | 17.19 | 1.72 |
| One input, logical IDs | 18.32 | 1.83 |
| 10k logical inputs, one owner, one draw | 18.62 | 1.86 |
| Alternating owners, one draw | 76.83 | 7.68 |
| One owner, 10k physical draws | 120.59 | 12.06 |
| Alternating owners, 10k draws | 154.79 | 15.48 |

A one-record logical input took 140 ns. Owner switches and extra
physical draws have distinct costs. At one logical input of 10k,
the new / old median ratio was 0.998 with ordinary allocations,
1.012 with page-aligned staging. Across code offsets 0, 16, 32, 48
modulo 256 it ranged from 0.899 to 1.092 with page alignment. These
are deliberate alignment perturbations. Padding can move later
functions too. Do not equate any single layout with the shipping
binary.

The [diagnostic pair](../../benchmarks/vrx/gpu/driven/operand.py)
uses matching flag loads in both variants, on entry and after the
owner lookup call. The [build](../../benchmarks/vrx/gpu/driven/host.sh)
checks the reviewed GCC assembly digest and verifies byte-identical
text except for the three-byte register versus stack compare.
On the same 10k logical input register / stack medians by position
were 1.000, 0.990, 1.011 and 0.932. With owner switches and 10k
physical draws the register variant lost in 21/24 pairs. The
instruction can matter but does not independently account for
an 8% penalty across layouts. Keep the validation contract intact.

### Packet traversal and interleaved writes

[Standard CPU controls](../data/vrx-9/integrated/host/controls.csv.gz)
use the [9.5 definition](runs.md#standard-cpu-controls), including
worker startup. Six alternating pairs pinned to CPUs 4–7. The
reader overlapped the start of the first round, so use `host-first`
for that complete round. Both originals and replacements are saved.
All 32 cases matched physical work, transfers, T1, T2 and peak bytes.
The median per-case CPU ratio was 1.000 versus pre-9.5, 1.006 versus
[9.5 recorded rounds](../data/vrx-9/runs/rounds/) and 0.810 across
22 common [Milestone 1 cases](../data/vrx-baseline.csv). M1 changed
setup, validation and transfer policy. Only the contemporary pair
isolates the revision.

For 8,192 interleaved writes, reference CPU was 0.982× and recording
0.988×. Optimized gave 1.008× for both. The earlier reference loss
did not repeat consistently. Holding allocator entry at each of four
offsets gave reference recording ratios 1.027, 1.024, 1.046 and
0.991. With page-aligned staging they were 1.071, 1.032, 1.002
and 1.180, the last slower in all six pairs. Placement changes more
than the original effect. Keep the small-write investigation open.

Optimized 100k identical across four workers gave 0.996× elapsed
against pre-9.5 but 1.150× against pre-9.3. Gather moved from 148
to 252 µs. [Isolated traversal](../data/vrx-9/integrated/host/probe.csv.gz)
of already sealed arenas rose from 116.51 to 195.39 µs in six of
six comparisons. That excludes worker creation and packet writing.
The optional extension adds a second data-dependent cursor update
even when every packet uses the shortest format.

### Correcting traversal

A direct indexed packet is the **unique minimum** in the [arena
contract](../../vendor/vrx/src/rendering/recording/packet.h). Headers and
payloads are tightly concatenated. Any inline array or indirect
argument extension makes total bytes strictly greater than 80 times
count on this build. Prove a fixed stride for that worker at gather
time. This eliminates the cursor dependency on the optional extension
in a direct arena. Variable arenas still decode both fields. The
[compiler](../../vendor/vrx/src/rendering/compiler/schedule.c) performs the same
state, flag and ownership work, without new metadata, worker branches
or allocation. [Mixed-worker regression tests](../../vendor/vrx/tests/arrays.c)
reverse the direct and variable arenas and reuse the schedule.
This is a proof of layout with no rendering choice.

In six additional standard CPU pairs the gather median fell from 265
to 138 µs. Median paired elapsed ratio was 0.916. Warm rewalks fell
from about 195 to 120 µs. Follow through to delivery. The
[first complete comparison](../data/vrx-9/integrated/stride-pairs/)
and [reverse start](../data/vrx-9/integrated/stride-second/) use
100k repeated inputs, four extra workers, automatic batching, both
counter settings and four alternating orders per campaign. Both
executables also handle the smaller direct controls.

| Workload | SDL FPS first / second | Vulkan FPS first / second | Combined FPS wins |
|---|---:|---:|---:|
| 100k repeated, four workers | 1.019 / 1.021 | 1.024 / 1.019 | 27/32 |
| 10k repeated, pregrouped | 0.977 / 1.016 | 0.980 / 1.016 | 16/32 |
| 10k unique | 0.996 / 0.996 | 1.008 / 1.004 | 17/32 |

At 100k compile ratios were 0.933 / 0.924 on SDL and 0.929 / 0.923
on Vulkan. Process CPU ratios were 0.985–0.990, GPU 0.993–1.003,
drained P50 0.979–0.985 and P99 0.973–1.006. Adopt the stride proof.
The small repeated throughput loss reversed. Tail risk remains,
including a 1.124× Vulkan P99 on the second 10k repeated test.
Do not infer that this solves direct validation or small writes.
The final external binary is [byte-identical to the experiment](../data/vrx-9/integrated/checks/final-inventory.log.gz).

## Permanent external comparisons

Use the final compiler for the [five-path core](../data/vrx-9/integrated/core/),
[graphs](../data/vrx-9/integrated/graphs/), [threading](../data/vrx-9/integrated/threads/)
and [scaling](../data/vrx-9/integrated/scale/). Temporal policy stays
off. Use [the integrated protocol](../../benchmarks/external/README.md#integrated-controls)
and compare to [9.5](runs.md#permanent-comparisons) by the full trial
key and order. The baseline uses a different driver and some concurrent
host work, so it only provides historical context.

A cold frame drains, four warm frames precede 101 continuous and 101
separately drained frames. Use `n * 1e9 / (window_end - window_start)`
for **host FPS through final drain**, with warm frames potentially still
in flight at entry. The external CSV field `fps` uses GPU completion
intervals. Aggregate process CPU per frame is `window_cpu / n`.
Separate image and binding probes validate the same physical workload
and upload regions. Direct SDL, direct Vulkan and sequential bgfx keep
their native recording models. Automatic and producer-binned cases
change recording work and are distinct from matched API comparisons.

| Matched group | Rows | VRX SDL | VRX Vulkan | SDL | Vulkan | bgfx |
|---|---:|---:|---:|---:|---:|---:|
| Core | 142 | 1.003 | 1.005 | 0.994 | 0.996 | 1.001 |
| Graphs | 226 | 1.005 | 1.010 | — | — | 0.999 |
| Threads | 88 | 1.013 | 1.026 | — | — | 1.005 |
| Scale | 114 | 1.011 | 1.015 | 0.998 | 1.003 | 1.028 |

For resident inputs, median host FPS across orders uses the core
matrix for native APIs and the graph matrix for VRX explicit / fresh /
plan and bgfx. Graph controls have no direct SDL or Vulkan entries.

| Scene | Direct SDL | Direct Vulkan | VRX SDL | VRX Vulkan | bgfx sequential |
|---|---:|---:|---:|---:|---:|
| Repeated | 9731 | 10015 | 7640 / 7456 / 7229 | 7105 / 7194 / 7567 | 7555 |
| Unique | 973 | 1267 | 536 / 386 / 393 | 674 / 457 / 476 | 690 |
| Materials | 5125 | 7022 | 2196 / 816 / 893 | 2305 / 844 / 937 | 4112 |
| Asteroids | 583 | 602 | 539 / 499 / 490 | 556 / 510 / 521 | 528 |
| UI | 873 | 994 | 532 / 373 / 396 | 651 / 434 / 446 | 481 |
| Producer-binned materials | — | — | 4155 / 3717 / 3751 | 5174 / 4398 / 4553 | — |

The 10k unique graph cases retain 10k draws and 800,000 uploaded bytes.
On native Vulkan the median one-time plan build was 35.5 µs. Cold
latency for explicit / fresh / plan was 2.95 / 5.74 / 4.94 ms, continuous
compile 304 / 965 / 879 µs, validation 264 / 269 / 268 µs, device
201 / 202 / 201 µs and drained P99 1.95 / 2.83 / 2.56 ms. SDL
fresh / plan P99 was 2.85 / 3.83 ms. Plan reuse does not remove
per-frame list work. Binning materials brings 10k logical objects
down to 256 producer entries for the same 256 emitted draws.
This is application knowledge about order and state.

At 50k matched submissions, record times include worker synchronization.
Throughput below uses coordinator only / one extra worker / four extra
workers with no render thread. bgfx also runs one render thread in
place of a worker at the same two larger budgets.

| Scene | VRX SDL | VRX Vulkan | bgfx | bgfx with render thread |
|---|---:|---:|---:|---:|
| Unique | 96.7 / 95.5 / 107.6 | 136.5 / 133.4 / 158.1 | 146.1 / 138.8 / 122.0 | 80.5 / 80.3 |
| Unique with simulation | 91.5 / 86.3 / 92.5 | 125.8 / 118.6 / 138.1 | 135.8 / 124.6 / 111.3 | 75.9 / 72.2 |
| Asteroids | 138.3 / 138.7 / 152.0 | 172.9 / 164.1 / 198.4 | 140.1 / 137.1 / 103.5 | 86.7 / 79.6 |
| Asteroids with simulation | 125.3 / 121.3 / 134.7 | 157.0 / 155.0 / 168.5 | 125.4 / 118.5 / 97.6 | 79.4 / 72.0 |

On busy unique, one to four worker recording fell from 805 to 273 µs
on SDL and 926 to 277 µs on Vulkan (2.95× and 3.34×). Even the
coordinator alone took only 717 / 747 µs. A worker-stage speedup
cannot by itself justify a frame policy.

Scale 1k / 10k / 100k / 1M host FPS, resident inputs, unchanged
state policy, two orders. The 1M scene tiles the same grid ten times.
bgfx reports unsupported unique 100k and 1M and mixed 1M at its
draw limit. These cases have no timing value.

| Geometry | VRX SDL | VRX Vulkan | SDL | Vulkan | bgfx |
|---|---:|---:|---:|---:|---:|
| Repeated | 49057 / 7428 / 801 / 66.5 | 51506 / 7737 / 776 / 64.8 | 59499 / 9425 / 964 / 84.5 | 66260 / 9589 / 1000 / 84.9 | 38189 / 7868 / 905 / 22.2 |
| Mixed | 18281 / 2156 / 209 / 14.1 | 22313 / 2586 / 262 / 23.1 | 29003 / 3719 / 346 / 18.4 | 34971 / 4345 / 429 / 37.8 | 21235 / 2747 / 278 / — |
| Unique | 5813 / 544 / 45.0 / 1.46 | 6765 / 697 / 72.5 / 6.36 | 10031 / 976 / 70.6 / 1.64 | 12235 / 1273 / 125.5 / 8.54 | 6364 / 730 / — / — |

At 1M unique, VRX SDL / Vulkan median replay took 596 / 69 ms,
validation 25.4 / 25.7 ms, GPU 39.3 / 19.3 ms and drained P99
820 / 228 ms. This includes driver calls. Direct SDL recording
itself took 593 ms. These are CPU-limited controls. Do not extrapolate
to a million generated commands. The separate mesh test shows
a device-side opportunity, but these visibility scenes do not prove
that a temporal policy improves GPU-bound deadlines.

## Capability and correctness audit

The [timing layer](../../benchmarks/support/gpu/vrx_gpu_time.c)
records feature enablement at Vulkan device creation. Detailed counts
confirm actual replay. The maximum below is an API limit. A buffer
must also fit its checked byte ranges and the host allocation budget.

| Device path | Verified on this system | Unsupported or bounded |
|---|---|---|
| SDL GPU Vulkan on RTX | Multi-draw and indirect first instance enabled, one fixed call per view | VRX ceiling 65,535, counted rejected with status 77 |
| Owned native and direct Vulkan on RTX | First instance, multi-draw and indirect count enabled, driver limit 4,294,967,295 | Exercised up to 65,535 per call only |
| Borrowed native without enabled feature information | Original zero-base single path | No optional run contract inferred |
| Other devices | Direct and instanced remain available | Check first instance, width and count separately, retain individual where supported |

The SDL borrower explicitly attests to first instance. Another SDL
driver may expand a call. VRX fails unsupported requests before replay.
The [full boundary sequence](../data/vrx-9/integrated/checks/limits.log.gz)
includes overwriting the first view's allocations after its read on
both VRX paths. The original single command remains independent of
optional features. Bindless and mesh features were enabled only on
their isolated devices. Device-generated commands and work graphs
were not enabled or measured.

[Plan and submission tests](../../vendor/vrx/tests/support/visibility_images.h)
exercise both scans, 197 candidates, partial final workgroups,
131 record capacity and three command slots, independent overflows,
empty and full transitions, separate and reused views. Inspect live
groups, compute write-to-read dependencies, both vertex and indirect
destinations, write-after-read and write-after-write on reuse.
Reject changed dispatches, bindings, offsets, command counts, strides,
range and mode before replay. [Original coverage](runs.md#correctness-and-lifetime)
also protects CPU indirect and direct selection. Rejected frames
remain sealed and independently validated. Preserve old plan revisions
and pin backing through pending readers, writers and failed waits,
including release before submit. Tests check actual images and buffer
words after fences, without relying on elapsed time to prove retirement.

[Plan](../data/vrx-9/integrated/plans-audit/),
[scan](../data/vrx-9/integrated/scan-audit/) and
[density](../data/vrx-9/integrated/density-audit/) debug runs cover
30, 90 and 187 cases respectively. Each checks 12 complete frames
across three slots. The original visibility hashes match plan results.
For the sweep, an independent inverse of the candidate striping and
the mesh and rank formula predict every RGBA byte. Audit lines count
occupied input batches even for a single instanced output. Summary
columns count physical nonempty commands. The [121 original cases](../data/vrx-9/integrated/audit/)
match [independent rasterization](../../benchmarks/vrx/gpu/driven/test_runs.py).
Using the previous mask in the cut control would lose 14,470 pixels
across four steps and two views. The [reader tests](../../benchmarks/vrx/gpu/driven/test_strategy.py)
reconstruct the summaries and reject missing, duplicate and changed
device, feature, counter, work and sample information.

## Final compiler confirmation

A [second independent campaign](../data/vrx-9/integrated/confirm/)
uses the committed traversal with the same case definitions. Changes
here can include run variation. Only the two alternating stride series
isolate the compiler change. Compare light against light and detailed
against detailed within each campaign.

| FPS comparison on final source | Light ratio and wins | Detailed ratio and wins | Light GPU | Light P99 |
|---|---:|---:|---:|---:|
| GPU single / instanced plan, populated | 1.319, 4/4 | 1.294, 4/4 | 1.214 | 0.690 |
| Sparse | 0.974, 1/4 | 0.979, 1/4 | 1.331 | 1.282 |
| Sorted | 1.026, 2/4 | 1.073, 3/4 | 1.224 | 0.881 |
| Fixed / individual, scenes 3–9 | 1.933, 42/42 | 1.911, 42/42 | 0.723 | 0.562 |
| Fixed / single, repeated | 0.882, 0/4 | 0.882, 0/4 | 1.154 | 0.964 |
| Counted / fixed, 2,500 mixed slots | 1.014, 2/4 | 1.026, 4/4 | 0.957 | 0.979 |
| Counted / fixed, 20,000 unique slots | 1.303, 4/4 | 1.294, 4/4 | 0.743 | 1.048 |
| Counted / fixed, changing unique | 1.063, 4/4 | 1.059, 4/4 | 0.919 | 1.021 |
| Coverage / frustum, low | 0.979, 1/4 | 0.992, 2/4 | 1.007 | 0.856 |
| Medium | 1.050, 4/4 | 1.056, 3/4 | 0.941 | 1.154 |
| High | 1.103, 4/4 | 1.079, 4/4 | 0.880 | 0.731 |
| Cut | 0.983, 2/4 | 1.045, 4/4 | 0.927 | 0.955 |

For sparse unique, compaction alone gave 0.935× and consuming the
count then gave 1.400×. Drained P50 and P95 ended at 0.838× and
0.876× fixed. The P99 direction flipped relative to the first light
campaign and to the final detailed 0.793×. Use counted for throughput
on this workload and explicitly test latency objectives. The mixed
case and cut both illustrate why device savings alone are insufficient.
CPU single indirect versus direct instanced gave 1.002×, 0.808×
and 0.776× FPS for repeated, mixed and unique with light probes.

With [competing simulation](../data/vrx-9/integrated/confirm/compete/)
the corresponding visibility ratios were 1.329×, 1.043× and 0.996×.
The sparse direction reversed, even as its drained P50 stayed worse
at 1.037× and GPU time at 1.337×. Sweeping width at 312 occupied
gave counted / fixed light FPS 1.008×, 1.103×, 1.296× and 1.491×.
The smallest case won two of four, the larger three won all four each.

With 2,048 blocks RTX light FPS ratios were 0.995 single and 1.000
paired at 1.068× and 1.179× generation time. At 1,025 blocks native
Radeon repeated the gain in all twelve pairs, 1.041× and 1.032×
light, 1.044× and 1.032× detailed. Its largest single result was
0.991× light despite 0.933× GPU time. Small inputs still favored
the original. These are explicit reference choices for these cases.

[Static tables](../data/vrx-9/integrated/confirm/tables/) won all
eight comparisons at 2.074× one-draw and 1.668× thousand-draw FPS.
Full copies lost all eight at 0.920× and 0.916× respectively.

At 10% clustered edits, 64-record pages yielded 1.355× FPS, 0.738×
CPU and 0.450× GPU. At 50% the result narrowed to 1.033× with three
of four wins, then 0.879× at 100%. For scattered 10%, compute scatter
gave 0.876× FPS, 1.152× CPU and 0.471× GPU. Neither campaign gave it
a win at any nonzero scattered rate. The [traffic audit](../data/vrx-9/integrated/checks/confirm-traffic.log.gz)
verified all 26,784 timed frames on final source.

## Acceptance audit

The [9.6 checklist at 678ff78](https://github.com/KenthJohan/gxplan2/blob/678ff78/TODO.md#96-integrated-verification-and-strategy-selection)
is the criterion source. The [parent objectives](https://github.com/KenthJohan/gxplan2/blob/537d503/TODO.md#9-add-gpu-driven-rendering-incrementally)
pre-date the implementation. Criteria below follow the final checklist order.

| Criterion | Verified evidence and decision |
|---|---|
| 1. Integrated and disabled controls | [570 permanent windows](#permanent-external-comparisons), [fixed work](#tables-and-fixed-visibility), [paired revisions](#disabled-direct-paths) and [stride experiment](#correcting-traversal). All four permanent groups matched the preceding sample counts, median T1, T2, emitted draws and bytes by trial. |
| 2. CPU plan and scan scaling | [Full uploads](#full-upload-visibility), [Flecs](#simulation-beside-visibility), [two devices](#prefix-scaling). Keep the small scan, compare the hierarchical producer explicitly on large RADV inputs. |
| 3. Grouping and device counts | [Three execution paths](#grouping-and-device-counts), [independent capacity and density](#separating-occupancy-from-capacity) and [limits](#capability-and-correctness-audit). Keep the single, individual, fixed, padded and counted controls. |
| 4. Occlusion and optional features | [Frustum and full-image oracles](#current-frame-coverage), [two isolated Vulkan comparisons](#separate-vulkan-experiments). Preserve the controls and defer renderer policy. |
| 5. One extra worker, unique geometry | [Idle and loaded](#disabled-direct-paths) at fixed residency and fixed input count. Keep the contention follow-up separate. |
| 6. Host validation | [Owner, layout and operand trials](#host-validation-and-placement). Preserve all checks. The measured change remains unresolved. |
| 7. Equivalence, lifetime and costs | [Rejection, retirement and output checks](#capability-and-correctness-audit), [final confirmation](#final-compiler-confirmation) and raw per-process setup, memory, steady stages and tails. |

**Shared verification passed.** The [status list](../data/vrx-9/integrated/checks/status.txt)
keeps each command result separate from the samples. Final checks
include Bake library and recursive rebuilds, explicit Flecs rebuild
and 75 cases, warnings-as-errors [GPU tests](../data/vrx-9/integrated/checks/final-gpu.log.gz),
both compiler and pass policies, Vulkan recovery, placements on RTX and
RADV, example rebuilds and runs, and [CPU, image and timestamp smoke](../data/vrx-9/integrated/checks/final-bench.log.gz).
The additional [window sequences](../data/vrx-9/integrated/checks/final-windows.log.gz)
used Xvfb, JWM and lavapipe, with a missing optional JWM menu include.
They do not resolve the historical desktop minimization issue.
All [public headers](../data/vrx-9/integrated/checks/final-preflight.log.gz)
compiled independently with GCC and Clang 19 and matched installed
copies. Public consumers gained no private dependencies. The isolated
diagnostic uses internal test interfaces. Check [format, Doxygen,
shell, Python types and mutations](../data/vrx-9/integrated/checks/all-static.log.gz),
[trace replay](../data/vrx-9/integrated/checks/full-replay.log.gz)
and [12 rendered diagrams](../data/vrx-9/integrated/checks/diagram-final-host.log.gz).

Superseded attempts in that list include fixture arity, missing timer
declaration and duplicate compilation errors, Python annotations,
imports and module roots, the missing Doxygen anchor and a sandboxed
Chrome startup failure. Corrected builds, explicit package roots,
anchored link and host rendering passed. No unique sweep was discarded.

**Parent 9 passed.** The [verified subsections](../../TODO-DONE.md#91-persistent-gpu-tables-and-resident-instance-addressing)
cover resident addressing, revision updates, CPU arguments, compute
generation and compatible runs. This audit completes 9.6 and the shared
checks. Retain the [explicit choices](#selection-by-workload) for 9A,
10 and 11. Unsupported operations and [remaining direct costs](../../TODO.md#direct-costs-after-9)
are distinct from missing verification. There is no automatic heuristic
to validate. No claim is made for GPU-bound scheduling, device-generated
command execution or GPU work expansion.

## Reproducing the experiments

Use a fresh scratch directory with room for builds. Start in the repository
root with [pinned external dependencies](../../benchmarks/external/README.md)
and an absolute `BGFX_DIR`. `FLECS_DIR` supplies `distr/flecs.c` from
`fa655471` (SHA-256 `98cec3e472e3e262a3391cd7297cbfbc1b45629e3f49186cc2b7ffcbd95f9335`).
The working revision supplies the new drivers. Export historical source
so that old binaries never see newer headers. On the measurement host
the ambient CPU set was 0–15. Use the same CPU set for all repetitions
of a comparison. Pin the direct pairs and the new sweeps to 4–7.
Never run other benchmarks or builds during a timing window.

```bash
set -euo pipefail
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
o=$(mktemp -d)
d=$o/data
mkdir "$d"
src=benchmarks/vrx/gpu/driven
for rev in 537d503 56a0bcb a3c5b97 d729bb7 678ff78; do
    mkdir "$o/src-$rev"
    git archive "$rev" benchmarks vendor/vrx support/rendering | tar -xf - -C "$o/src-$rev"
    target=$rev
    if [[ $rev == 678ff78 ]]; then target=selected; fi
    (cd "$o/src-$rev" && bash benchmarks/external/build.sh "$o/$target" --vulkan --controls)
done
(
    cd "$o/src-678ff78"
    bash benchmarks/run.sh > "$d/control.csv"
    bash "$src/build.sh" "$o/table"
    bash "$src/visibility.sh" "$o/selected-counted"
    bash "$src/visibility.sh" "$o/selected-light" --light
    for v in runs runs-light; do bash "$src/visibility.sh" "$o/selected-$v" "--$v"; done
    python3 -B "$src/visibility.py" "$o/selected-counted" "$d/v-counted"
    python3 -B "$src/visibility.py" "$o/selected-light" "$d/v-light" --light
    python3 -B "$src/runs.py" audit "$o/selected-runs" "$d/audit"
    for v in runs runs-light; do
        python3 -B "$src/runs.py" "$v" "$o/selected-$v" "$d/$v"
    done
    for v in audit time light; do
        python3 -B benchmarks/external/indirect.py "$v" "$o/selected" "$d/indirect-$v"
    done
    python3 -B "$src/run.py" "$o/table" "$d/tables"
    python3 -B "$src/run.py" --updates "$o/table" "$d/updates"
    python3 -B "$src/audit_updates.py" "$d/updates/samples.log.gz"
)
```

The timing markers around the Flecs window were added after the initial
sweeps and are outside the measured interval. Older logs lack those
two absolute clock lines. Use the [trace reader](../../benchmarks/vrx/gpu/driven/strategy.py)
on the originals or on fresh logs. Use `python3 -B "$src/test_strategy.py"`
to replay the archives and exercise deliberately altered metadata.

```bash
for v in runs runs-light sweep sweep-light limit; do
    bash "$src/visibility.sh" "$o/new-$v" "--$v"
done
for group in plans scan density native-scan; do
    (
        if [[ $group == native-scan ]]; then
            export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json
            unset SDL_VIDEO_DRIVER
        fi
        for phase in audit detail light; do
            v=sweep
            if [[ $group == plans ]]; then v=runs; fi
            if [[ $phase == light ]]; then v=$v-light; fi
            taskset -c 4-7 python3 -B "$src/strategy.py" "$group" "$phase" "$o/new-$v" "$d/$group-$phase"
        done
    )
done
bash "$src/isolated/build.sh" "$o/grid"
taskset -c 4-7 python3 -B "$src/isolated/compare.py" "$o/grid/grid" "$d/grid"
taskset -c 4-7 python3 -B "$src/compete.py" "$o/new-runs-light" "$o/selected/simulation" "$d/compete"
```

For the limit sequence use [scenes 14 and 15](runs.md#reproduction).
The host probe reads internal test fixtures and compiler interfaces.
No application consumer needs those includes. The operand experiment
is specific to the reviewed GCC assembly signature. Omit `--operand`
and the final loop in `host-series.sh` on a different compiler.
Use the 9.5 source and the pinned flags for that probe.

```bash
for name in d729bb7 56a0bcb base; do
    rev=$name
    opts=()
    if [[ $name == base ]]; then rev=678ff78; opts=(--operand); fi
    (
        cd "$o/src-$rev"
        source <(sed -n '17,24p' benchmarks/run.sh)
        compile_workload benchmarks/vrx/cpu/vrx_baseline.c vendor/vrx/tests/support/test_gpu.c -o "$o/cpu-$name"
    )
    bash "$src/host.sh" "$o/host-$name" "$o/src-$rev" "${opts[@]}"
done
bash "$src/host-series.sh" "$o" "$d/host"
taskset -c 4-7 python3 -B benchmarks/external/paired_tables.py "$o" "$d/repeated" 537d503 d729bb7 selected
taskset -c 4-7 python3 -B benchmarks/external/paired_tables.py --indirect "$o" "$d/indirect-pairs" 56a0bcb d729bb7 selected
taskset -c 4-7 python3 -B benchmarks/external/disabled.py "$o" "$d/disabled" a3c5b97 selected
(
    cd "$o/src-d729bb7"
    bash "$src/visibility.sh" "$o/previous-counted"
    bash "$src/visibility.sh" "$o/previous-light" --light
)
taskset -c 4-7 python3 -B "$src/paired_visibility.py" "$o"
for group in core graphs threads scale; do
    python3 -B benchmarks/external/integrated.py "$group" "$d/$group" "$o/selected"
done
```

Use a separate directory for the final build and confirmation series.
From the committed 9.6 tree the renderer delta against `678ff78` is
just the two files below. The temporary experiment was formatted in
an export without the repository style file. Reformatting with the
repository style gave identical GCC scheduler objects at `-O2` and
`-O3`. Rebuild the 100k trial host probes with the same `host.sh`
and CPU flags as above. Run six pairs, base first on odd rounds,
`stride` first on even rounds. Execute both standard CPUs on 4–7
and `3-0` on 4. In the archived host CSVs the first field recovers
the source file for each row.

```bash
git diff 678ff78 -- vendor/vrx/src/recording/packet.h vendor/vrx/src/compiler/schedule.c
bash benchmarks/external/build.sh "$o/stride" --vulkan --controls
taskset -c 4-7 python3 -B benchmarks/external/disabled.py --stride "$o" "$d/stride-pairs" selected stride
taskset -c 4-7 python3 -B benchmarks/external/disabled.py --stride "$o" "$d/stride-second" stride selected
for group in core graphs threads scale; do
    python3 -B benchmarks/external/integrated.py "$group" "$d/final-$group" "$o/stride"
done
bash "$src/replay.sh"
```

Repeat the tables, updates, indirect, runs, plans, both scan devices,
density and simulation commands on the final source in fresh directories
using `$o/stride` for external indirect and simulation. The plans sweep
includes the original four CPU/GPU alternatives. Keep the two isolated
Vulkan experiments separate from this renderer repeat. For the paired
compiler experiment, [host.sh](../../benchmarks/vrx/gpu/driven/host.sh)
pins assembly and checks the only changed operand. The
[trace replay](../../benchmarks/vrx/gpu/driven/replay.sh) recomputes
both full series from the archived logs, independent of the installed
GPU. A command exit list and per-stage logs are in
[checks](../data/vrx-9/integrated/checks/). The original control driver
was stopped between stages after updates to use the accepted compiler
for the permanent matrix. Completed stages have their own status files.
