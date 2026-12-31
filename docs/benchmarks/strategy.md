# 9A.2 Fix the rendering strategy

[Benchmark index](../benchmarks.md) · [Raw evidence](../data/vrx-9a/strategy/) ·
[Protocol and reproduction](../../benchmarks/vrx/gpu/strategy/README.md) ·
[Parent milestone](../../TODO.md#gpu-bound-frame-scheduling)

## Selected controls

Keep the six-view rendering strategy from 9A.1. Both scans qualified
on the [same workloads](#dynamic-frames). Changing the scan bought no
repeatable delivery gain. Keep scheduling off. Only these dynamic
frames and their CPU control qualify for subsequent scheduling work.

The other rows fix independent application controls for the indicated
workloads. All GPU visibility producers classify the current frustum,
sum preceding blocks and scatter in source order. CPU producers have
no GPU scan. A single command means one indexed instanced indirect draw
per view. The six-view plan generates the command once per frustum and
reuses it across two or six draws. A fixed run consumes every slot in
one call per view.

| Workload | Producer | Table policy | SDL GPU consumer | Native Vulkan consumer |
|---|---|---|---|---|
| Dynamic 1440p, 4K and 360p control | GPU once per frustum | Resident materials, regenerate candidates in retired slot | Single per reader | Single per reader |
| Stable 100k transforms | CPU | Resident if 20.4 MB fits | Direct instanced | Direct instanced |
| 10% clustered edits | CPU | Patch resident in pages of 64 | Direct instanced | Direct instanced |
| 50% clustered, 10% scattered or 100% edited | CPU | Full repack | Direct instanced | Direct instanced |
| Populated, moving frusta | GPU per view | Full uploads | Single | Single |
| Sparse, including empty views | CPU frustum on plan | Full repack per view | Direct instanced | Direct instanced |
| Known prefix | CPU range on plan | Full uploads in source order | Direct instanced | Direct instanced |
| Sparse striped repeats | CPU frustum on plan | Full repack per view | Direct instanced | Direct instanced |
| Mixed, changing or sparse | GPU per view | Full uploads | Fixed | Fixed |
| Sparse unique, 20k slots | GPU per view | Full uploads | Fixed | Compact and consume device count for throughput |

Use repacking when retention is unaffordable. The 50% and sparse
repeated choices retain the lower-storage controls after inconclusive
tests. Keep fixed as the native [latency comparison](#counted-against-fixed).
The application knows which IDs, edits and compatibility boundaries
matter. The compiler preserves dependencies, versions and ordered
effects in each formulation. No automatic density threshold follows.

## What is interchangeable

A reader must observe the right version, ordered instances, geometry,
IDs, color and effects. Each implementation must protect the inputs
and outputs of its own producer until the final reader completes.
Which implementation is faster depends on information the application
has before recording. No scheduling or admission logic participates.

The [six-view workload](bottleneck.md#scene-and-observations) has stable
occupants, a resident albedo table and a **fully regenerated** candidate
table. Shadows, lighting, optional filtering and expansion run once per
frame. A frustum produces one guarded stream for its readers. The
rectangle spans non-contiguous rows. Issuing a direct instanced slice
per row would restart the draw's local ID. Repacking or changing shader
addressing to repair that would change the comparison. The measured
alternative here replaces only the preceding-block reduction with a
hierarchical scan on the actual 128 blocks.

The [plan](../../benchmarks/vrx/gpu/bottleneck/plan.h) gives the block
totals a successor version. The header and ranks are inherited. Check
the producer edges and all six strict render groups. Include the
additional dispatch and dependency once per frustum. Two and six
readers submit 27,648 and 42,240 instances respectively. Never use
their difference to estimate the cost of sharing. Both layouts charge
the full shadow work. Visibility uses the current frustum only.

Keep the following controls separate from the six-view bottleneck.

- The [table probe](../../benchmarks/vrx/gpu/driven/main.c) uses
  100k transforms and one direct instanced draw. Its dynamic graph
  supports revision-aware copies. Each rotation patches the retired
  destination from its own history. Every path uploads the ordered
  1.6 MB record stream. A full table copy adds both staging and
  device copies. Repacking uses the frame allocation directly.
- The [two-view probe](../../benchmarks/vrx/gpu/driven/visibility.c)
  uses a reusable plan on **both** CPU and GPU, including the packed
  CPU draws. Each view supplies its own full payload and camera,
  1,280,224 B together before CPU-generated records. This is the
  [9.6 full-upload condition](integrated-9.md#full-upload-visibility).
  The camera moves over a synthetic fixed array. It measures applications
  committed to supplying full inputs. It cannot settle how a persistent
  culler with shared resident inputs would compare.
- On the CPU, a known prefix needs no frustum walk. Otherwise pack
  selections first in stable order, then the remaining candidates.
  For packed geometry a CPU draw's sequence contains its prefix base
  and local IDs restart. The GPU uses first instance and a global rank.
  Expanding either must recover the same shader-visible sequence plus
  local ID, source object and mesh. Preserve the first render effect,
  then the second load, even at zero visibility. Check the original
  selectors, record words and guard in each representation.
- Fixed and individual consume the same slots. Compact padded runs
  include command compaction with a zero tail. Native counted consumes
  just the occupied prefix of that same allocation. Both counts, every
  command slot and both overflow flags are defined. The single-command
  producer has one overflow flag. Only the guarded records have defined
  contents. Counts are read after completion in audits only.

## Method

2026-12-31, branch `work-model` starting at `e0cf7b1`. Both builds
export the renderer and Vulkan layer sources from `cc82332`. Ryzen 7
7800X3D, CPUs 4–7, RTX 5080, NVIDIA 620.85.02, Linux 7.3.0-27-generic,
Vulkan 1.4.357, SDL 3.5.0 on X11, GCC 15.3 GNU C11 `-O3` with assertions,
shaderc 2026.3. One encoder, inline compilation, one queue, three fenced
slots, offscreen. Timing processes run serially without validation or
readback. No isolated desktop or locked clocks.

The [collection protocol](../../benchmarks/vrx/gpu/strategy/README.md#protocol)
distinguishes preparation, slot wait, packing and recording, compilation,
submission including validation and replay, process CPU, command-buffer
duration and completed work. CPU and GPU overlap. The continuous window
includes final drain. Consecutive GPU bottom timestamps include idle
gaps. Six-view latency is a conservative host bound through observed
slot retirement. The other controls separately time individual drains.
Neither is presentation latency.

Use four fresh windows per arm with each order twice, within backend
and case. The [decision rule](../../benchmarks/vrx/gpu/strategy/README.md#decision-rule)
requires the smallest paired time saving to beat the larger full
unchanged range for **both** mean completion interval and wall per
frame. Report median paired ratios separately from this test. Test
tails independently. A tie or failed gate is inconclusive. The frames
in a window share queue state. There is no matched Milestone 1 or 8C
window at these boundaries.

## Dynamic frames

All 72 audit processes agreed on 2,376 frames and 14,256 full images.
The CPU oracle checked every defined word after submitting three slots.
For the hierarchy it recalculated the inclusive totals before checking
the changed region. The [preceding scan](../data/vrx-9a/strategy/dynamic/preceding/)
also matched all [9A.1](../data/vrx-9a/bottleneck/) input and T2 digests,
T1, T2 and working bytes, including all timed generations. The
[hierarchy](../data/vrx-9a/strategy/dynamic/hierarchy/) kept the same
inputs, ordered output records, argument words, overflow and images.
Timing used 288 windows of 132 frames, 38,016 measured frames in all.

**Keep preceding-block sums on both backends.** None of the
[36 within-cost comparisons](../data/vrx-9a/strategy/dynamic/comparisons.csv)
cleared both delivery tests in either direction. Neither tail cleared
the unchanged range on either clock. Median paired hierarchy / preceding
completed FPS varied from 0.982 to 1.007 by 1440p case and 0.988 to
1.010 at 4K. The additional dispatch per frustum costs 88 B of T2
and 780 B of peak working memory, with no new scan buffer.
Six-view 4K color retention alone is 223,948,800 B. Peak tracked
Vulkan allocation across the 4K windows ranged from 239 to 303 MB.

The [cost gate](../data/vrx-9a/strategy/dynamic/bottleneck.csv) passed for
all 32 high-resolution combinations and all four CPU controls across
both scans. Over 128 → 1,408 shader rounds, the smallest device P50
increases were 7.909 and 17.737 ms at 1440p and 4K. Mean completion
spacing increased by at least 7.966 and 17.836 ms against maximum
unchanged ranges of 0.403 and 0.489 ms. CPU controls increased GPU
P50 by at least 0.844 ms. No completion metric showed a repeated
response above variation there. Median preparation took at least
93.5% of wall per frame in every CPU control window.

Selected scan, median [window statistics](../data/vrx-9a/strategy/dynamic/windows.csv)
across filter and sharing settings per backend, light → heavy. Times
are ms. The two tail columns are for heavy shading only.

| Target and backend | Completed FPS | GPU P50 | Interval P95 / P99 | Host latency bound P95 / P99 |
|---|---:|---:|---:|---:|
| 1440p SDL | 1,146 → 111 | 0.85 → 8.90 | 9.17 / 9.25 | 36.29 / 36.47 |
| 1440p Vulkan | 1,139 → 111 | 0.86 → 8.85 | 9.19 / 9.53 | 36.31 / 36.48 |
| 4K SDL | 529 → 50 | 1.86 → 19.74 | 20.17 / 20.22 | 79.97 / 80.05 |
| 4K Vulkan | 528 → 50 | 1.86 → 20.00 | 20.77 / 20.89 | 80.92 / 81.10 |
| CPU SDL | 470 → 467 | 0.15 → 1.03 | 2.24 / 2.33 | 8.61 / 8.69 |
| CPU Vulkan | 471 → 468 | 0.15 → 1.00 | 2.26 / 2.44 | 8.62 / 8.65 |

At heavy 4K, preparation / compilation / submit medians were
45 / 60 / 65 µs on SDL and 45 / 60 / 54 µs on native Vulkan. Slot waits
were 19.67 and 19.83 ms. The host bound starts before waiting for a
free slot and ends when its next reuse succeeds. It includes later CPU
work, especially on the CPU control. Pre-render GPU time here was
34 / 36 µs including all transfers, dependencies and generation.
These results verify device sensitivity. They cannot price a specific
shared producer in isolation.

The audit log reports a common digest of the local ranks and
**unscanned** block counts. The [byte check](../../benchmarks/vrx/gpu/bottleneck/audit.h)
includes the actual inclusive sums in the hierarchical case.

## Table equivalence

The old six-frame audit missed a case in its longer timing trace.
At step 63 the per-instance signature is 0.5. Both backends produced
green 127 at object zero against a half-up reference of 128. Passing
the value flat still produced 127. The previous shader left the exact
half-byte tie to conversion. The [table vertex shader](../../benchmarks/vrx/gpu/driven/scene.vert)
now emits the reference code divided by 255 for **every** signature.
It retains the original transforms, logical IDs and exact byte check.
See the [failed attempts and diagnostics](../data/vrx-9a/strategy/checks/pilots/).
Only the table fixture changes shader work. Use fresh pairs for its
costs. The original snapshots remain intact.

The final [85 audit processes](../data/vrx-9a/strategy/matched/audit.log.gz)
covered 5,316 table frames and 708 two-view frames. The [independent
reader](../../benchmarks/vrx/gpu/strategy/verify.py) reconstructs the
edit window by inverting the destination permutation. It calculates
byte colors with integer arithmetic and hashes the entire RGBA sequence.
All table policies matched the predicted full trace, including all 264
steps per edit case, and the original first six frames. For the two
views it reconstructs the ordered, clamped IDs, mesh contribution and
every RGBA byte on all four steps in all slots. All seven sequences
also match the [9.6 confirmation](../data/vrx-9/integrated/confirm/).

The [counter check](../data/vrx-9a/strategy/matched/detail.log.gz)
verified 45 four-dispatch or CPU controls separately. The detailed
and light executables were byte-identical with different layer builds.
Each baseline run used nine frames per window for call counts only.
Both backends ran on the same RTX adapter. SDL enabled multi-draw
and indirect first instance but [rejected counts](../data/vrx-9a/strategy/checks/sdl-count.log)
with exit 77. Owned Vulkan enabled all three. No unsupported arm
contributes a timing sample.

## Table and visibility results

The [timing log](../data/vrx-9a/strategy/matched/time.log.gz) contains
340 processes, 145,108 continuous frames and as many individually
drained frames. Each cell below gives median paired **completed FPS B/A**
and which arm cleared the two delivery tests. A dash means neither.
The [71 comparisons](../data/vrx-9a/strategy/matched/comparisons.csv)
include both time ranges, extreme paired differences, direction counts,
wall ratios, both tail tests and the rejected alternatives.

| Workload | A → B | SDL | Native Vulkan |
|---|---|---:|---:|
| Stable | Repack → resident | 1.952 B | 2.042 B |
| Stable | Repack → full table copy | 0.918 – | 0.941 A |
| Clustered 10% | Repack → exact patches | 0.949 A | 0.949 – |
| Clustered 10% | Repack → pages | 1.359 B | 1.372 B |
| Clustered 10% | Exact → pages | 1.433 B | 1.434 B |
| Clustered 50% | Repack → pages | 0.993 – | 0.995 – |
| Scattered 10% | Repack → pages | 0.878 A | 0.890 A |
| Full rewrite | Repack → pages | 0.878 A | 0.856 A |
| Populated | CPU plan → single | 1.311 B | 1.328 B |
| Sparse | CPU plan → single | 1.001 – | 0.982 – |
| Known | CPU plan → single | 0.959 – | 1.104 – |
| Striped repeats | CPU plan → single | 1.058 – | 1.086 – |
| Striped repeats | Single → fixed | 0.901 – | 0.872 A |
| Mixed | CPU plan → fixed | 4.691 B | 4.227 B |
| Sparse mixed | CPU plan → fixed | 1.668 B | 1.642 B |
| Sparse unique | CPU plan → fixed | 3.905 B | 3.587 B |

**Reuse depends on edit locality.** At 10% clustered, a slot is
10,274 records behind on reuse. Exact and rounded copies moved 2.915
and 2.923 MB per frame including the instance stream. Both took about
154 µs on device. Rounding cut recording from 280 to 83 µs, including
the update search and staging. Versus repacking, the smallest interval
savings were 151 / 146 µs on SDL / native against unchanged ranges of
31 / 27 µs. Drained P99 ratios were 1.120 / 0.744, both inconclusive.
At 50%, pages moved 8.043 MB and saved about 29% device time. Completion
differences changed sign on both backends. The small [earlier gain](integrated-9.md#final-compiler-confirmation)
did not repeat here. Even 10% dispersed edits dirtied every page,
moving 14.4 MB against 8 MB repacked.

**Information before recording matters.** For populated views, GPU
single cut process CPU by 36% on both backends. It increased GPU time
by 20 / 25%. Minimum interval savings were 30 / 30 µs against ranges
of 4 / 12 µs. For the known prefix, native single won four times, but
its smallest saving was 8.7 µs against 12.5 µs unchanged. Sparse
frusta included entirely empty frames. Striped repeats kept 1,248
instances per view yet occupied 2,496 of 2,500 slots if split. Single
beat splitting on native. Neither backend established a benefit over
the CPU plan there. Retain the CPU controls to save GPU work.

**Keep command compatibility explicit.** For the mixed meshes, one
command covers up to eight consecutive candidates of the same mesh.
Fixed replaced 2,500 individual indirect calls with two and improved
delivery by 1.74–1.99× across changing and sparse scenes. For unique
meshes it replaced 20,000 calls with two and gained 6.14–7.12×.
The CPU plan already omitted empty commands. It still submitted 312
or 2,496 direct draws on the sparse packed scenes. Changing command
capacity or splitting one repeated mesh changes this tradeoff.
In 14 paired two-view scan comparisons the hierarchy won none and
lost four on native. Keep preceding sums for these sizes.

## Counted against fixed

Native Vulkan only. Medians of four window percentiles in µs, fixed →
counted. FPS ratios use paired windows. See the [per-window observations](../data/vrx-9a/strategy/matched/windows.csv).

| Scene | Occupied / capacity across views | FPS ratio | Interval P95 / P99 | Drained P95 / P99 |
|---|---:|---:|---:|---:|
| Mixed | 1,557 mean / 2,500 | 1.050 | 111 / 314 → 110 / 194 | 183 / 283 → 180 / 306 |
| Sparse mixed | 312 / 2,500 | 1.027 | 105 / 247 → 102 / 234 | 180 / 292 → 176 / 333 |
| Sparse unique | 2,496 / 20,000 | 1.288 | 163 / 318 → 126 / 205 | 250 / 438 → 204 / 393 |

For mixed and sparse mixed, minimum interval savings of 2.4 and 2.0 µs
fell inside unchanged ranges of 3.7 and 4.7 µs. Neither tail cleared
variation. Equal empty fractions alone would have predicted the same
choice for the last two rows. Only the larger run passed. Compaction
with a zero tail lost 6.8% delivery there. Consuming the count beat
that padded path by 39%. Versus fixed, it saved 34.5–37.0 µs per
completion and 34.4–37.0 µs per wall frame against 3.3 µs unchanged
on each clock. GPU time fell from 145 to 107 µs. Capacity stayed fixed.

Both P95 checks passed for sparse unique. **P99 remains unresolved.**
In pair 1 completion P99 increased by 10 µs. In pair 3 drained P99
increased from 307 to 443 µs. The fixed drained P99 range alone was
942 µs. Retain both arms for any latency-sensitive decision. Require
repeatable tail separation in a longer matched series to change that
conclusion.

## Host costs and memory

Examples from the same four windows per arm. Each entry is SDL / native
in µs. Process CPU uses mean time per frame within a window. Other
columns use medians. Table preparation includes the edit walk. Table
recording includes packing. Visibility preparation includes host
selection when needed and has a separate packing clock.

| Workload and arm | Prepare | Pack | Record | Compile | Submit | Slot wait | Process CPU | GPU |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Static repack | <1 / <1 | included | 359 / 360 | 42 / 43 | 190 / 190 | 0.4 / 0.2 | 594 / 595 | 342 / 344 |
| Static resident | <1 / <1 | included | 0.3 / 0.3 | 92 / 91 | 196 / 195 | 0.4 / 0.2 | 301 / 294 | 119 / 115 |
| Clustered 10% pages | 89 / 89 | included | 83 / 83 | 84 / 84 | 195 / 195 | 0.6 / 0.3 | 466 / 463 | 154 / 154 |
| Populated CPU plan | 30 / 30 | 58 / 56 | 1.1 / 1.0 | 6.2 / 6.1 | 31 / 30 | 1.1 / 0.4 | 133 / 127 | 75 / 69 |
| Populated single | 0.1 / 0.1 | 53 / 55 | 1.2 / 0.6 | 2.5 / 2.4 | 19 / 14 | 22 / 21 | 85 / 82 | 90 / 86 |
| Sparse unique CPU plan | 17 / 18 | 63 / 65 | 60 / 60 | 234 / 234 | 253 / 168 | 1.4 / 0.6 | 638 / 563 | 95 / 86 |
| Sparse unique fixed | 0.1 / 0.1 | 53 / 54 | 1.3 / 0.6 | 2.6 / 2.6 | 20 / 15 | 78 / 80 | 87 / 81 | 147 / 145 |
| Sparse unique counted | – / 0.1 | – / 54 | – / 0.6 | – / 2.5 | – / 14 | – / 45 | – / 79 | – / 107 |

Static residency saved 6.4 MB of transfers per frame. Building the
three tables took 4.59 / 6.20 ms after scene setup. Payloads and CPU
generations cost 19.2 + 1.2 MB. Working bytes fell from 8.0 to 1.6 MB,
while tracked Vulkan peaks rose from 138.5 to 157.7 MB on SDL and
70.4 to 96.0 MB on native. Native live storage settled at 89.6 MB
with the resident tables. Tables have stable occupants throughout.
Replacement would need a new generation and retirement proof.

Three slots of additional visibility storage cost 1.03 MB for populated
single, 2.07 MB for mixed runs and 3.12 MB for unique, even when counted.
The CPU plan instead uploads 16 B per visible record. For sparse unique,
native live Vulkan storage rose from 14.3 to 16.9 MB for either run.
SDL stayed at 107.9 MB at this allocation granularity. Allocation
totals overlap payload and scratch. They exclude driver-private memory.

## Implications for scheduling

The [earlier temporal trace](temporal.md#decision) selected identical
work under both estimates. The measured pre-render time is tiny beside
heavy shading here and includes much more than the shared visibility
step. Retain the roadmap requirement to check for a distinct feasible
choice before policy timing. Charging the full frustum cost to every
reader or comparing the two frusta would confound that test.

Keep completion spacing separate from request latency. For heavy SDL
4K the median window P99 was 20.22 ms between completions and 80.05 ms
to observe retirement from preparation start. Even the CPU control
gave 2.33 and 8.69 ms. A later successful slot begin can occur well
after the frame finished. A latency claim needs a request timestamp
paired with completion of that same frame, with observation overhead
measured. Use slot reuse alone only if its slack independently proves
negligible at the decision boundary. A per-frame idle would alter the
queue. No admission, policy timing or production change is part of
this experiment.

## Verification

The [build and source checks](../data/vrx-9a/strategy/checks/pre-final.log)
cover the pinned renderer, original shader binaries, C formatting,
shell syntax, type checks, scan SPIR-V and five original reader tests.
The [9.6 checks](../data/vrx-9a/strategy/checks/archived-9-6.log) cover
compiler parity, plans and runs. Five [strategy tests](../data/vrx-9a/strategy/checks/tests.log)
exercise order, ties, clocks, transfers and draw counts. Replaying
[six-view](../data/vrx-9a/strategy/checks/archived-scan.log) and
[matched](../data/vrx-9a/strategy/checks/archived-side.log) archives
reproduced the saved tables. A [separate calculation](../data/vrx-9a/strategy/checks/independent.log)
from timestamps and elapsed times agreed on all 628 windows and 107
delivery decisions. See [check statuses](../data/vrx-9a/strategy/checks/status.txt)
and [archive checks](../data/vrx-9a/strategy/checks/verification.log).
Follow the [reproduction steps](../../benchmarks/vrx/gpu/strategy/README.md#reproduction)
in a fresh directory.
The two superseded audit failures have separate logs and exit codes.
No historical series was replaced. The parent renderer checks remain
due at milestone closure.
