# 8C. Evaluate temporal scheduling and frame budgets

[Benchmark index](../benchmarks.md) · [Raw samples](../data/vrx-8c/) · [Experiment contract](../../vendor/vrx/README.md#temporal-selection-experiment)

**Keep temporal scheduling outside the renderer.** Both required views,
their shared minimap and the observable copy passed the freshness and
retirement checks. The [repeat](#decision) reversed the apparent SDL burst
gain. Under sustained load every priority variant had slightly more image
error than both application controls.

## Retained views

The earlier [8B fixture](elements.md#correctness-and-lifetime) could pass
with a stale camera or reversed order. The triangles did not overlap and
the changing coefficient had no effect on clip position. The updated
[three-slot test](../../vendor/vrx/tests/support/element_images.h) overlaps
part of two triangles on replacement, changes the material and registers
a tinted pipeline with the same layout. The [array shader](../../vendor/vrx/tests/ids.vert)
uses the camera translation. The two older views keep their own geometry,
visibility, instance counts and original references.

Each comparison reads all 4,096 pixels after submitting three frames.
Reverse the persistent recording order while preserving draw identity.
Two separate trials corrupt only the replacement. Both devices, SDL GPU
and native Vulkan, reference and optimized compilation, and merged and
separate passes gave the same result.

| Persistent recording | Different pixels from the rebuild |
|---|---:|
| Unchanged | 0 |
| Reverse depths | 40 |
| Previous camera | 176 |

The [layout check](../../vendor/vrx/tests/support/element_images.h) keeps
96 B fixed while changing the registered instance layout from a 16 B
stride to 48 B. A compatible pipeline replacement uses the first plan.
The incompatible binding fails while mapped with a layout diagnostic.
Cancel and record against the second plan. The vertex shader checks
every word of the selected records. Both earlier images still match after
their handles and CPU revisions have been released.

## Required work and retirement

[Selection](../../vendor/vrx/tests/support/temporal.h) runs on one
coordinator before recording. [Two definitions](../../vendor/vrx/tests/support/temporal_scene.h)
distinguish a scheduled copy into a resident vertex buffer from an
initialized import. Each compiles two terminal sets with the main view
and a second view, with or without a load and overlay on the main view.
Both views always draw the minimap after clearing. A separate observable
copy writes a 24 B marker even without a root for that buffer. It records
the current frame's geometry. The map has 512 triangles and just one
producer. Worker packets, bindings and commands are rebuilt every frame.
A linker counter checks exactly two dependency builds for each replay
process, including the image audits.

The map update is replaceable. Keep one pending input and the earliest
unserved deadline. Require a refresh when either reader rejects the age,
the deadline arrives, the epoch changes or the job is required. The
overlay expires on omission. After required work, rank by earliest
deadline, higher priority, then stable ID. A candidate must fit both
budgets. The priority decision never modifies graph or phase order.

A successful, completed refresh may advance the published source only
within its epoch. Age starts at that source. An older valid version can
serve while newer writers are in flight. Reserve four map buffers for
one published version and up to three outstanding slots. Exclude all
readers and writers from reuse until completion. The CPU table changes
one of two layers per frame. A refresh rebuilds both layers from the
current revision, including changes skipped since the previous refresh.

- The [portable test](../../vendor/vrx/tests/temporal.c) checks 10,000 frames
  per policy in both request orders, ties, independent CPU and GPU pressure,
  starvation, quiet frames, retries and mandatory overruns. A failed writer
  used to drop its deadline if a newer request was already waiting. Returning
  the failure through the same merge as a new arrival keeps frame 3's input
  and frame 2's deadline. Frame 4 must run the refresh even at zero budget.
- The [GPU trace](../../vendor/vrx/tests/support/temporal_images.h) uses an
  independent list of 19 expected sources and compares 38 full images with
  direct entry uploads in forward draw order. It reads all markers and
  checks T2 copy destinations, producer count, group order and the actual
  map binding in each view. It submits three writers, then two frames
  reading version 3 followed by a replacement before readback.
- The trace tightens the second reader, cuts the camera, resizes both
  targets from 64 to 48 pixels square and replaces map content. It cancels
  a recording, rejects a truncated stream while mapped, delays a successful
  notification past invalidation, discards a completed result and checks
  slot reuse. A final injection reports partial failure after real native
  submission. The marker reaches memory, the fence stays pending and neither
  output publishes. Completion leaves version 19 current.

## Method

The [runner](../../benchmarks/vrx/gpu/temporal/README.md) supplies the same
two requests per frame in alternating order. Reader age limits are four
and two frames. A map request is due within two frames. Both new requests
start with the same ranking deadline. The overlay has priority two and the
map has priority one, raised to three every 63rd frame. The interval control
alternates map and overlay. Round-robin alternates the first candidate
within budget. All policies apply the same forced work and publication rules.

Each view draws 8, 48 or 128 main triangles plus the shared map. The overlay
adds 48 draws. Burst periods contain four high, six middle and six low
frames. Sustained demand stays at the middle level. Nominal base costs are
1, 2 and 3 units per axis, each optional job costs one, and each limit is
three. The full control always admits both. The interval control follows
its cadence even when a peak exceeds budget.

[Calibration and verification](../../benchmarks/vrx/gpu/temporal/replay.py)
cycle the four possible selections at each level, with 48 warm frames and
64 observations per cell per backend. Freeze independent CPU, GPU and
completed wall limits at the larger of the two single-job medians at the
middle level. For each measured axis use the base median and the positive
part of each single-job median's difference from base at that level.
Replace CPU only, GPU only, then both. Keep nominal prices and limits on
any remaining axis. Actual misses always use the same measured limits.

Each timed process warms 32 frames then measures 512. Run the seven
policies forward and backward twice per backend and workload. Use one
monotonic clock from revision publication through selection, recording,
compilation, submission, device idle and retirement. Process CPU covers
the same work. Scheduler wall sums selection, issue bookkeeping and
retirement with clock overhead. GPU timestamps span the command buffer.
Exclude setup, printing and readback. This is serialized completion latency
on small targets. It cannot establish continuous throughput or presentation
behavior. The separate image runs verify selected versions against repacking
and count mismatching pixels against both jobs updated every frame.
They include validation and full readback. Recompute admissible subsets,
source ages, deadline progress, native passes, transfer regions and bytes
from the saved observations before summarizing.

Require repeatable improvement in completed misses or tails against the
best application control in both orders. Compare each contribution's rate
within two percentage points, at the same age bounds and no higher mean
pixel error. These comparison limits were set before the timing runs.

## Request outcomes

The [corrected run](../data/vrx-8c/temporal-final/summary.csv) covers
57,344 timed frames. Every window completed 1,024 required views and
512 markers. All 28 image replays matched their selected-frame reference.
Each row below represents one 512-frame window on either backend. The
four priority variants made the same decisions. Age counts apply to
each reader. Error is the mean and worst number of pixels differing
from full updates across both 64 × 64 images, out of 8,192 per frame.

| Load and policy | Refresh / forced | Deferred / superseded | Pending at start / end | Overlay / skipped | Age 0 / 1 / 2 | Error mean / max |
|---|---:|---:|---:|---:|---:|---:|
| Either, full | 512 / 0 | 0 / 0 | 0 / 0 | 512 / 0 | 512 / 0 / 0 | 0 / 0 |
| Either, interval | 256 / 0 | 256 / 256 | 1 / 1 | 256 / 256 | 256 / 256 / 0 | 148.89 / 190 |
| Burst, round-robin | 320 / 64 | 192 / 192 | 0 / 0 | 288 / 224 | 320 / 128 / 64 | 133.61 / 470 |
| Burst, priority | 322 / 32 | 190 / 190 | 0 / 0 | 286 / 226 | 322 / 158 / 32 | 129.54 / 470 |
| Sustained, round-robin | 256 / 0 | 256 / 256 | 0 / 0 | 256 / 256 | 256 / 256 / 0 | 147.91 / 190 |
| Sustained, priority | 260 / 0 | 252 / 253 | 1 / 0 | 252 / 260 | 260 / 252 / 0 | 149.03 / 190 |

Forced refreshes are included in completed refreshes. Each new request
either refreshed or was deferred. Each pending request was superseded
at the next arrival, including requests carried over from warm-up.
The queue never exceeded one entry. No refresh missed its deadline.
The oldest retained source was two frames old. During bursts, round-robin
and priority each exceeded the nominal budget 32 times for mandatory
work. The interval control exceeded it 128 times and full updates 320.
Only full updates exceeded it under sustained load, on all 512 frames.

The timeline occupied 320 B. Four resident versions used 49,152 B,
three marker buffers 72 B, the current CPU revision 3,112 B and retained
transient payload 98,304 B. Their sum peaked at 150,960 B. This excludes
plan storage, allocator overhead and driver memory. The separate compiler
working peak was 175,892 B. Reuse transferred 48 useful bytes in two
regions. Refresh transferred 24,624 useful bytes in three regions from
four requests, counting both staging and the scheduled copy.

## Completed latency

The first corrected calibration set wall, process CPU and GPU limits of
69.019 / 39.804 / 8.096 µs on SDL and 55.634 / 33.011 / 8.672 µs on Vulkan.
At middle load the SDL base used 31.810 / 6.016 µs CPU / GPU. Map and
overlay increments were 1.903 / 2.080 and 7.994 / 0.160 µs. Vulkan base
used 26.590 / 7.168 µs and increments were 1.463 / 1.504 and 6.421 / 0.032 µs.
Both budgets still admitted either job alone. The measured CPU estimate
predicted 128 mandatory overruns per burst window because the base alone
exceeded the budget on high frames. Neither measured axis changed which
work ran. Timing differences between these variants cannot establish
a benefit from better predictions.

Each cell is the median of four windows. Percentiles use nearest ranks
within a window. Miss counts are frames over each measured limit out of
512. Scheduler time includes bookkeeping even for full and interval.
The [samples](../data/vrx-8c/temporal-final/) also separate recording,
compilation and device waits. Rotation means application round-robin.
CPU, GPU and both replace the respective priority estimates.

| Workload | Policy | Completed P50 / P95 / P99 µs | CPU / GPU P50 µs | Scheduler P50 ns | Wall / CPU / GPU misses |
|---|---|---:|---:|---:|---:|
| SDL burst | full | 73.13 / 107.89 / 126.84 | 43.11 / 8.11 | 90 | 324.5 / 326 / 257.5 |
| SDL burst | interval | 65.77 / 104.74 / 142.21 | 35.44 / 7.84 | 90.5 | 226 / 226 / 123.5 |
| SDL burst | rotation | 66.19 / 96.87 / 126.94 | 35.61 / 7.90 | 95 | 234.5 / 235.5 / 94 |
| SDL burst | priority | 64.34 / 91.97 / 110.56 | 33.16 / 7.90 | 100 | 174 / 156 / 89.5 |
| SDL burst | cpu | 65.88 / 96.07 / 121.95 | 35.82 / 7.90 | 90.5 | 226.5 / 222.5 / 97 |
| SDL burst | gpu | 65.85 / 95.42 / 114.60 | 34.95 / 7.90 | 90.5 | 213.5 / 217.5 / 84 |
| SDL burst | both | 67.07 / 98.37 / 122.75 | 36.04 / 7.90 | 90.5 | 232 / 232.5 / 90 |
| SDL sustained | full | 74.02 / 83.07 / 118.77 | 43.64 / 8.13 | 80 | 499 / 509.5 / 298 |
| SDL sustained | interval | 68.26 / 77.92 / 105.37 | 38.95 / 8.00 | 90.5 | 223 / 227 / 170.5 |
| SDL sustained | rotation | 68.35 / 78.38 / 104.50 | 39.23 / 7.97 | 100 | 199.5 / 216.5 / 159 |
| SDL sustained | priority | 69.16 / 81.36 / 119.77 | 39.76 / 7.98 | 95 | 259.5 / 255 / 142.5 |
| SDL sustained | cpu | 68.43 / 83.46 / 138.82 | 39.23 / 8.02 | 95.5 | 223.5 / 230.5 / 152 |
| SDL sustained | gpu | 68.07 / 75.95 / 109.41 | 38.55 / 8.00 | 90 | 180.5 / 197 / 133.5 |
| SDL sustained | both | 68.93 / 78.70 / 105.85 | 39.65 / 8.03 | 90.5 | 256.5 / 249.5 / 147.5 |
| Vulkan burst | full | 60.77 / 87.79 / 145.16 | 34.04 / 9.50 | 90 | 337 / 323.5 / 344 |
| Vulkan burst | interval | 54.74 / 81.65 / 111.31 | 28.99 / 8.45 | 90.5 | 199.5 / 178.5 / 131 |
| Vulkan burst | rotation | 55.22 / 80.56 / 120.39 | 30.38 / 8.48 | 95 | 233.5 / 203 / 100 |
| Vulkan burst | priority | 55.77 / 80.95 / 118.88 | 30.90 / 8.48 | 91 | 264.5 / 215.5 / 103 |
| Vulkan burst | cpu | 55.23 / 80.14 / 110.89 | 30.54 / 8.48 | 95 | 226.5 / 196.5 / 113 |
| Vulkan burst | gpu | 55.33 / 81.91 / 122.08 | 31.19 / 8.45 | 100 | 239 / 202.5 / 100 |
| Vulkan burst | both | 55.17 / 78.41 / 125.56 | 30.07 / 8.48 | 91 | 218 / 187 / 96 |
| Vulkan sustained | full | 61.67 / 76.04 / 122.63 | 34.36 / 9.50 | 80.5 | 512 / 512 / 500.5 |
| Vulkan sustained | interval | 55.24 / 70.06 / 115.44 | 32.30 / 8.48 | 90 | 204.5 / 154.5 / 63.5 |
| Vulkan sustained | rotation | 55.32 / 67.08 / 101.65 | 32.52 / 8.46 | 90.5 | 218 / 167.5 / 74 |
| Vulkan sustained | priority | 56.06 / 76.63 / 111.14 | 33.06 / 8.48 | 100 | 287 / 268 / 65 |
| Vulkan sustained | cpu | 55.21 / 68.46 / 102.03 | 32.37 / 8.53 | 90.5 | 192.5 / 151.5 / 85.5 |
| Vulkan sustained | gpu | 55.73 / 68.99 / 109.32 | 32.50 / 8.46 | 95 | 259.5 / 214.5 / 68.5 |
| Vulkan sustained | both | 55.09 / 67.47 / 102.28 | 32.27 / 8.48 | 90 | 203.5 / 146.5 / 68.5 |

## Decision

The [initial run](../data/vrx-8c/temporal/) preceded the failed-writer
merge fix. It had no failed submissions. We repeated the complete
experiment twice with the corrected code, including calibration and
separate image audits. Each run used 112 timing windows. All three
selected identical input versions and effects for each policy.
The [first corrected run](../data/vrx-8c/temporal-final/) supplies the
table above. The [independent repeat](../data/vrx-8c/temporal-repeat/)
set wall limits of 71.064 / 55.704 µs. To isolate run variation, the
following comparison counts misses in both corrected runs at the first
corrected wall limits.

| Bursts, median misses per 512 frames | Round-robin | Priority | Priority wins in four pairs | P95 µs, round-robin / priority |
|---|---:|---:|---:|---:|
| SDL | 234.5 | 174 | 4 | 96.87 / 91.97 |
| SDL repeat | 221 | 238.5 | 2 | 97.46 / 98.57 |
| Vulkan | 233.5 | 264.5 | 1 | 80.56 / 80.95 |
| Vulkan repeat | 262 | 268.5 | 2 | 83.93 / 97.57 |

During bursts only round-robin was close enough on both rates. Priority
ran two more map updates and two fewer overlays per 512 frames.
It halved the number of frames at age two, with four fewer incorrect
pixels on average relative to full updates. Its SDL latency gain reversed
on repeat. At the repeat's own limit the median SDL miss count was
205 vs 195 for round-robin. The GPU estimate beat round-robin on misses
in three of four Vulkan windows in each corrected run, but the medians
changed direction and the estimate selected exactly the same work as
nominal priority. No estimate produced a repeatable reduction in tails.

Under sustained demand the priority variants exceeded the interval and
round-robin controls by 72 and 576 differing pixels respectively over
512 frames. Even a timing win here would fail the quality criterion.
The largest measured savings came from doing less work than full updates.
Keep the fixed interval and round-robin application controls. Leave
the selection experiment opt-in for tests and benchmarks. Reconsider
when the workload offers more independent choices with measured costs
that change the admitted jobs. Check continuous frames with overlapping
GPU work before generalizing these serialized results.

## Disabled controls

[Integrated controls](../../benchmarks/external/README.md#integrated-controls)
use unmodified production code with no temporal policy linked. Each window
uses a cold frame, four warm, 101 continuous and 101 individually drained
frames. Compare completed FPS on matched paths in both orders. Process
CPU includes preparation and drain. Separate audits verify full images,
native work and upload placement. The 101-sample tails are sensitive to
individual delays.

The historical first-index and fused encoding patches no longer apply
to this tree. Both apply at the [6K.4](backends.md) revision `d4e8d1c`.
This comparison uses the permanent slice controls and archived history.

All 344 [core](../data/vrx-8c/core/), [threading](../data/vrx-8c/threads/)
and [scaling](../data/vrx-8c/scale/) windows match [8B](elements.md#external-comparisons)
for median draws, T1, T2, regions, bytes and memory flag breakdown. The table gives
median explicit VRX FPS ratios per matched trial, SDL / Vulkan.
The [6L](placement.md#native-vrx-and-bgfx) core ratios were 0.977 / 0.976.

| Suite | Windows across paths | vs 8B | vs [6K.4](backends.md) |
|---|---:|---:|---:|
| Core | 142 | 0.994 / 0.987 | 0.984 / 0.970 |
| Threads | 88 | 0.998 / 0.995 | 0.974 / 0.974 |
| Scale | 114 | 1.011 / 1.012 | 1.009 / 1.034 |

Core elapsed latency P99 rose 13.6% / 12.3% against 8B. The direct SDL
and Vulkan controls also rose 10–15% in both orders. Threading ratios
were near one and scaling P99 fell. The production library and comparisons
are unchanged. These runs show variation in the disabled controls and
cannot attribute it to selection.

At 50k unique draws, four workers plus coordinator raised throughput
from 97.9 / 133.9 to 110.6 / 162.5 FPS. Process CPU rose from 10.22 / 7.49
to 11.05 / 8.21 ms per frame. With competing simulation those rates fell
to 96.4 / 139.4 FPS and simulation tick P99 averaged 126 / 129 µs.
Sequential bgfx ran at 147.7 FPS inline and 123.4 with four encoders
without competition.

| One million inputs, mean FPS | Draws | VRX SDL / Vulkan | Direct SDL / Vulkan | bgfx |
|---|---:|---:|---:|---:|
| Repeated | 1 | 64.77 / 66.44 | 84.99 / 86.85 | 22.04, changed placement |
| Mixed | 200,001 | 14.28 / 23.35 | 19.93 / 38.27 | Over limit |
| Unique | 1,000,000 | 1.48 / 6.43 | 1.67 / 8.62 | Over limit |

The million-input controls upload 80 MB. On unique geometry median
VRX replay took about 592 / 69 ms and compilation 35 / 35 ms. The
SDL GPU command-buffer median moved from 21 to 57 ms in reverse order
at almost unchanged FPS. [6K.4](../data/vrx-6k4/scale/summary.csv)
had a similar 21 to 59 ms shift. Do not infer a GPU regression from
one order. bgfx also exceeded capacity at 100k unique. Exclude both
changed-placement windows on repeated geometry from placement comparisons.

### Recording paths

The [226 graph windows](../data/vrx-8c/graphs/) and [30 additional windows](../data/vrx-8c/graph-repeat/)
matched placement, work and command sizes. In the first two orders, the
median FPS ratios against 8B were 1.004 / 0.999 explicit, 1.003 / 1.001
fresh and 1.004 / 1.008 with a plan. The higher core latency did not recur.
Explicit P99 ratios were 0.968 / 0.969. Below are mean completed FPS over
these two orders, SDL GPU / native Vulkan. Strict uploads geometry. Resident
combines adjacent runs. Binned also groups opaque inputs at the producer.
The [sequential bgfx control](integration-8.md#same-producers-across-recording-paths)
uses resident material groups for both material rows and ordered slices
for binned asteroids. Asteroids uses 50k objects, the other cases 10k.

| Workload | Explicit | Fresh graph | Reused plan | Sequential bgfx |
|---|---:|---:|---:|---:|
| Repeated strict | 849 / 1052 | 511 / 598 | 538 / 631 | 816 |
| Unique strict | 528 / 678 | 381 / 456 | 400 / 469 | 707 |
| Materials strict | 498 / 750 | 353 / 482 | 361 / 503 | 511 |
| Asteroids strict | 143 / 177 | 92 / 109 | 97 / 113 | 146 |
| UI strict | 546 / 670 | 393 / 443 | 380 / 463 | 480 |
| Repeated resident | 7514 / 7475 | 7549 / 7469 | 7300 / 7632 | 7782 |
| Unique resident | 567 / 733 | 402 / 475 | 395 / 492 | 734 |
| UI resident | 542 / 666 | 392 / 440 | 396 / 470 | 481 |
| Materials resident | 2263 / 2516 | 825 / 870 | 933 / 962 | 4220 |
| Materials binned | 4076 / 5675 | 3755 / 4540 | 3970 / 4816 | 4220 |
| Asteroids resident | 537 / 557 | 416 / 516 | 528 / 505 | 570 |
| Asteroids binned | 537 / 544 | 527 / 508 | 516 / 516 | 569 |

Binned material plans cost 112 / 123 µs once. Cold latency was 826 / 801 µs.
Steady compile P50 was 36.5 / 36.6 µs against 44.3 / 42.6 fresh and
12.3 / 12.1 explicit. Process CPU per frame was 252 / 208 µs with a plan,
266 / 221 fresh and 249 / 177 explicit. GPU P50 stayed within 42–44 µs.
The additional orders gave 3767 / 4646 FPS with a plan against 3803 / 4699
fresh. Keep both controls.

One fresh SDL resident asteroid window fell to 346 FPS from 517 in 8B.
Preparation P50 rose from 1.33 to 2.35 ms. The renderer interval fell
from 562 to 554 µs and GPU P50 stayed at 180 µs. The other order gave
486 vs 489 FPS. This was an isolated change in preparation.

## Shared checks

[Verification record](../data/vrx-8c/checks.log) · [GPU suite](../data/vrx-8c/gpu.log) · [Radeon offscreen](../data/vrx-8c/offscreen-radv.log) · [RTX placement](../data/vrx-8c/placement-nvidia.log) · [Radeon placement](../data/vrx-8c/placement-radv.log)

The [graph audit](../data/vrx-8c/graph/) matched all 52 fresh, 52 plan
and 48 chain rows and every output, shader and chain hash in 8B. Raw
command, table and reference files were identical to [7H.4](../data/vrx-7h4/graph/).
The copy and compute traces match [7I](../data/vrx-7i/graph/) and integration
matches [8.1.1](../data/vrx-811/graph/). All 144 transient rows match
8B on RTX and agree with Radeon. The full RTX suite includes window
and recovery tests. Both adapters passed all eight placements in both modes.
The three examples ran 12 frames on both backends and all 75 Flecs cases passed.

The [standard runs](../data/vrx-8c/standard/) matched the clean control
and [8B repeat](../data/vrx-8b/standard/short-repeat.csv) on all 32 rows
of work, storage, commands and transfers. Median per-case CPU ratios were
1.009 and 1.027 against clean and 0.998 and 1.013 against 8B. The 22 common
[Milestone 1 cases](early.md#1-establish-correctness-and-performance-baselines)
gave 0.725 and 0.884. M1 excluded begin, replicated uploads and had no
graph or temporal policy. See [timing boundaries](../benchmarks.md#sources-and-measurement-boundaries).

For 100k optimized unique draws the two runs used 13.81 and 20.38 ns
recording, 30.65 and 28.99 ns compiling per input. Each input emitted
one draw, 80 B T1 and 68 B T2. Peak storage was 31,200,268 B. All 8 MB
were useful and 100,001 requests became one copy. Four workers recorded
identical inputs 3.18× and 4.50× faster than one. The second single-worker
sample was slower across scenes. Each demo matched 480,000 pixels and
moved 148 B in three regions. Twelve-frame GPU medians were 8.192 and
8.768 µs against 7.872 clean, 7.584 and 7.504 in 8B and 10.048 in M1.
These short samples cannot resolve small differences or tail behavior.

## Reproduction

Working tree after `8d86719`, Linux 7.3.0-23-generic on Ryzen 7 7800X3D,
GCC 15.3.0, SDL 3.5.0 and Vulkan 1.4.357. Timing uses RTX 5080 driver
620.73.04 on X11. Radeon integrated graphics uses RADV 26.2.4 for additional
offscreen checks. No pinned cores or locked clocks. Some first-order
scaling windows overlapped builds, Radeon checks and the Flecs check.
Run suites serially into fresh directories. The temporal runner uses GNU
C11 `-O2 -Wall -Wextra -Werror -pthread` with assertions. External timing
uses `-O3 -DNDEBUG -DFLECS_NDEBUG`. Use the [pinned dependencies](../../benchmarks/external/README.md#reproduction)
and [shader hashes](../data/vrx-8b/shaders.sha256), verified unchanged.
Capture the baseline with `bash benchmarks/run.sh --gpu` before editing.

```bash
set -euo pipefail
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
bash benchmarks/external/build.sh "$out/build" --vulkan --controls
for group in core threads scale graphs graph-repeat; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/build"
done
for run in temporal-final temporal-repeat; do
    bash benchmarks/vrx/gpu/temporal/run.sh "$out/$run"
done
for run in standard repeat; do
    bash benchmarks/run.sh --gpu > "$out/$run.log"
done
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
bash examples/smoke.sh
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
unset SDL_VIDEO_DRIVER
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json
bash vendor/vrx/tests/run.sh --placement
bash vendor/vrx/tests/run.sh --offscreen
bash format.sh --check
git diff --check
```

Recheck the archived samples without a GPU.

```bash
set -euo pipefail
data=docs/data/vrx-8c
for run in temporal temporal-final temporal-repeat; do
    python3 -B benchmarks/vrx/gpu/temporal/replay.py "$data/$run"
done
for group in core threads scale graphs graph-repeat; do
    python3 -B benchmarks/external/integrated.py "$group" "$data/$group" | cmp - <(gzip -cdf "$data/$group"/summary.csv*)
done
```

Recount the burst misses in the decision table with the same wall limits.

```sh
python3 - <<'PY'
import gzip
from pathlib import Path
from statistics import median
for backend, limit in [('sdl', 69019), ('vulkan', 55634)]:
    for run in ['temporal-final', 'temporal-repeat']:
        for policy in ['rotation', 'priority']:
            counts = []
            for i in range(1, 5):
                path = Path('docs/data/vrx-8c') / run / f'{backend}-burst-{policy}-{i}.log.gz'
                with gzip.open(path, 'rt') as f:
                    frames = [line for line in f if line.startswith('frame=')][32:]
                counts.append(sum(int(line.split(' wall=')[1].split()[0]) > limit for line in frames))
            print(backend, run, policy, counts, median(counts))
PY
```
