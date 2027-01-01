# 9A.1 Establish the bottleneck

[Benchmark index](../benchmarks.md) · [Raw observations](../data/vrx-9a/bottleneck/) ·
[Protocol and reproduction](../../benchmarks/vrx/gpu/bottleneck/README.md) ·
[Parent milestone](../../TODO.md#gpu-bound-frame-scheduling)

**Both 1440p and 4K were GPU-bound on the RTX 5080.** All 64 paired
increases in shader cost raised both device duration and completion
spacing beyond unchanged variation. All 16 high-resolution cases passed
on their own. The CPU controls spent substantially longer on the device
without a repeatable increase in frame time. Scheduling stayed disabled.

## What the experiment isolates

The [earlier visibility comparison](integrated-9-review.md#fresh-runs-and-recomputation)
gained 30.5% completed FPS on populated views while spending 22.8% more GPU
time. That change also saved CPU work. The [8C measurements](temporal.md#method)
drained the device on every frame. Neither comparison establishes the
throughput limit with multiple frames in flight.

Here each process unconditionally executes the complete frame. The only
treatment is the loop bound in the [fragment shader](../../benchmarks/vrx/gpu/bottleneck/cost.frag).
Three unsigned updates change the RGB accumulator and the inverse loop
undoes them in reverse order, including wraparound. Fragment coordinates
and column height affect the output. The validated binaries differ by one
word. The measured device response tests whether the extra work survived
driver compilation. This is a synthetic arithmetic load. It gives no
texture bandwidth or representative game cost estimate.

### Scene and observations

The [workload](../../benchmarks/vrx/gpu/bottleneck/main.c) replays an
11-step cycle. Sixteen moving sources determine column heights by nearest
Manhattan distance. The CPU control uses 1,024 sources and a 640×360 main
view. Its extra preparation produces the actual height field. All three
orthographic cameras pan, each with a separate reflected view. The main
view and five half-width, half-height outputs cover 8,294,400 pixels per
1440p frame or 18,662,400 per 4K frame.

| Operation | Inputs and observable result |
|---|---|
| [Shadow and lighting passes](../../benchmarks/vrx/gpu/bottleneck/field.comp) | One dispatch builds two 128×64 directional depth maps in a two-channel buffer. A second projects receivers into both maps and shades a tile image using a persistent 131,072 B albedo table. |
| Optional post-processing and expansion | An optional horizontal three-tap blur filters the lit tile image before projection. Expansion writes a 1 MiB resident table per slot with two triangles per cell. All slots keep generation 1 for the same occupants. |
| [Visibility](../../vendor/vrx/tests/visibility.comp) | Classify 16,384 candidates in 128 blocks and scatter stable ranks with the original preceding-block scan. Each result contains an indexed command, overflow word and guarded records with payload address, sequence and local ID. |
| [Six readers](../../benchmarks/vrx/gpu/bottleneck/view.vert) | Each draws one generated command into a separate exported RGBA8 target. A horizontal reflection reverses projection about the center of the camera. Each output is a required root. There is no final composite or display. |

The domain-independent requirement is that each reader observes the
same version of its prerequisite. In VRX the indirect count, ordered
records and candidate table must agree and stay alive through the last
draw. The [plan](../../benchmarks/vrx/gpu/bottleneck/plan.h) checks actual
producer-to-draw edges. A pilot that put all views in one phase failed
with a [conflicting sequence](../../vendor/vrx/src/rendering/compiler/lower.c).
Consumers of one prefix share the same logical ID. Each export therefore
has a separate strict phase, preserving IDs and order on the original
renderer. There is no linked selector or grouping variant.

| Readers per result | Frusta | Instances per draw | Instances submitted across views | Dispatches without / with blur | Requests → copies | Bytes per frame |
|---|---|---:|---:|---|---|---:|
| 2 | Three 64×36 rectangles | 4,608 | 27,648 | 9 / 10 | 4 → 1 | 33,104 |
| 6 | One enclosing 80×44 rectangle | 7,040 | 42,240 | 5 / 6 | 2 → 1 | 32,880 |

The wider rectangle contains offscreen instances. Raster clipping keeps
the same pixels. The two rows therefore change both generation and vertex
work. They cannot isolate the value of counting shared dependencies once.
Both rows have six indirect calls, six physical render passes, 720 B T1
and one transfer of heights plus 112 B per frustum. Instance counts come
from checked argument words, as the timing layer cannot inspect GPU counts
at submission. Occupied transient color capacity across the three slots is
99,532,800 B at 1440p and 223,948,800 B at 4K. Other buffers and driver
allocations are separate.

### Equivalence

The [audit](../../benchmarks/vrx/gpu/bottleneck/audit.h) submits batches
of three before draining and reading all outputs before slot reuse.
Eleven batches exercise each state on each slot. The CPU projects occupied
voxels forward to obtain the nearest depths independently of the GPU gather.
It computes expected lighting, blur, all candidate words and the visible
rectangle in world order. Compare masks, block totals, every defined record,
all five argument words and overflow. Ignore the undefined tail. Check
every pixel against the projected tile, orientation and coordinate pattern.

All 36 [audit processes](../data/vrx-9a/bottleneck/audit.log.gz) passed
on both backends with validation enabled, covering 1,188 frames and
7,128 complete images. All eleven states changed the terrain, maps, lighting,
table and every image. Both shader costs, backends and all slots agreed.
Both sharing layouts produced matching images. Filtering changed the
output at every step. The logs keep observational digests after exact
checks. Timed runs compare input and T2 digests by frame, including the
first 33 command streams against the audit. Later generations change T2
identities. Digests do not replace the exact audit.

## Timing boundaries

2026-12-31, work-model starting at `fa8a6ee`. The [build](../../benchmarks/vrx/gpu/bottleneck/build.sh)
uses a Git export of `cc82332` for the renderer and instrumentation.
Production sources and headers are identical at both revisions. Linux
7.3.0-27-generic, Ryzen 7 7800X3D, CPUs 4–7, RTX 5080, NVIDIA 620.85.02,
Vulkan 1.4.357, SDL 3.5.0 on X11, GCC 15.3 GNU C11 `-O3` with assertions,
shaderc 2026.3. One recording worker, inline compilation, offscreen, one
queue. No locked clocks or isolated desktop. No other benchmark or build
ran alongside the measured processes.

- Each process builds one plan, pipelines and resident inputs before
  warming 22 frames. It measures 132 continuous frames through one final
  idle wait. Three slots rotate throughout. The host window can include
  outstanding warm work at entry. GPU completion spacing is independent
  of this boundary. No presentation, readback or validation layer in timing.
- A monotonic host clock separates simulation and camera preparation
  including an input digest, plan begin excluding the fence wait, that
  wait itself, recording and packing, compilation, a T2 digest, and submit
  including validation, replay and queue submission. Driver stalls inside
  submit remain there. Process CPU includes other threads and the drain.
  Wait time can overlap GPU execution. Do not add host and device medians.
- The [timestamp layer](../../benchmarks/support/gpu/vrx_gpu_time.c)
  measures top to bottom of each render command buffer, including transfer,
  compute, barriers and raster work. A marker before the first render
  separates pre-render from rendering. Intervals between consecutive bottom
  stamps include queue gaps. Start at the last warm completion. These are
  completion spacings. Input-to-display latency remains unmeasured.
- The [decision rule](../../benchmarks/vrx/gpu/bottleneck/README.md#decision-rule)
  compares adjacent pairs in AB, BA, BA, AB order, reversing case traversal
  halfway. The unchanged band for each metric is the larger full range
  among four light or four heavy windows for the **same case and API**.
  Require the smallest paired increase to exceed the band independently
  for device P50, completion P50, mean completion spacing and host wall
  per frame. The four process observations per arm are the repeats.
  Frames within each process share queue state. P95/P99 are descriptive only.

## Results

The [timing log](../data/vrx-9a/bottleneck/time.log.gz) contains 144
fresh processes, 19,008 measured frames plus 3,168 warm frames. Each
entry below is the median of [window values](../data/vrx-9a/bottleneck/windows.csv)
at 128 → 1,408 rounds, in ms except FPS. Each high-resolution row
summarizes 16 windows per cost across both sharing and filter settings.
The CPU control uses four windows per cost, two readers and filtering.
The [gate](../data/vrx-9a/bottleneck/decision.csv) uses each setting separately.

| Scene and backend | GPU P50 | Completion P50 | Mean interval | Wall per frame | FPS through drain |
|---|---:|---:|---:|---:|---:|
| 1440p SDL | 0.853 → 8.848 | 0.859 → 8.859 | 0.865 → 8.919 | 0.884 → 9.121 | 1131.7 → 109.6 |
| 1440p Vulkan | 0.859 → 8.893 | 0.864 → 8.901 | 0.869 → 8.932 | 0.888 → 9.134 | 1126.1 → 109.5 |
| 4K SDL | 1.855 → 19.827 | 1.860 → 19.835 | 1.883 → 19.792 | 1.925 → 20.238 | 519.6 → 49.4 |
| 4K Vulkan | 1.857 → 19.843 | 1.863 → 19.850 | 1.886 → 19.842 | 1.928 → 20.292 | 518.8 → 49.3 |
| CPU control SDL | 0.145 → 1.057 | 2.051 → 2.050 | 2.058 → 2.062 | 2.060 → 2.070 | 485.5 → 483.1 |
| CPU control Vulkan | 0.147 → 0.991 | 2.051 → 2.051 | 2.056 → 2.057 | 2.057 → 2.065 | 486.1 → 484.2 |

### Variation and attribution

Each cell gives the **smallest paired increase / largest unchanged
range** in ms across cases at that resolution. The extrema can come
from different cases. In each high-resolution pair the increases in
GPU P50 and completion P50 agreed within 0.038 ms.

| Load | GPU P50 | Completion P50 | Mean interval | Wall per frame |
|---|---:|---:|---:|---:|
| 1440p | 7.922 / 0.193 | 7.923 / 0.195 | 7.986 / 0.124 | 8.167 / 0.127 |
| 4K | 17.955 / 0.107 | 17.963 / 0.104 | 17.872 / 0.134 | 18.281 / 0.137 |
| CPU control | 0.842 / 0.063 | −0.010 / 0.064 | −0.009 / 0.060 | −0.003 / 0.059 |

Host time per frame exceeded mean completion spacing by 2.1–2.4% on
these GPU-bound runs. This is consistent with draining three outstanding
warm frames in a 132-frame window. Use consecutive completions for
steady delivery. Across both APIs and sharing layouts, median window
completion P95/P99 went from 0.977/1.002 to 9.114/9.143 ms at 1440p
and 2.000/2.092 to 20.018/20.137 ms at 4K.

Host phases below are median window P50s in µs. Process CPU is the median
of per-frame means. The begin and record columns exclude the fence wait.
The separately timed command digest cost 0.4–0.7 µs by the same aggregation.

| Load | Preparation | Begin | Record | Compile | Submit | Fence wait | Process CPU |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1440p SDL | 37.7 → 47.2 | 0.4 → 1.5 | 1.2 → 2.4 | 45.0 → 62.3 | 30.2 → 68.1 | 743 → 8,703 | 125 → 231 |
| 1440p Vulkan | 37.7 → 47.2 | 0.4 → 1.3 | 1.2 → 2.3 | 44.8 → 61.8 | 23.4 → 55.2 | 755 → 8,744 | 118 → 210 |
| 4K SDL | 37.9 → 47.2 | 1.3 → 2.1 | 2.0 → 2.8 | 49.7 → 61.6 | 49.9 → 78.1 | 1,719 → 19,611 | 165 → 1,351 |
| 4K Vulkan | 37.9 → 47.1 | 1.1 → 1.8 | 1.9 → 2.8 | 50.5 → 62.7 | 42.9 → 66.9 | 1,726 → 19,662 | 151 → 1,547 |
| CPU control SDL | 1,940 → 1,958 | 0.3 → 0.3 | 1.1 → 1.1 | 43.6 → 43.4 | 32.0 → 32.3 | 0.5 → 0.4 | 2,061 → 2,065 |
| CPU control Vulkan | 1,975 → 1,975 | 0.2 → 0.2 | 1.1 → 1.0 | 43.3 → 43.4 | 24.3 → 24.4 | 0.2 → 0.2 | 2,058 → 2,060 |

The CPU control spent at least 93.7% of the wall period in preparation
by the median-to-mean comparison. On 4K the higher process CPU at the
expensive setting remains unattributed. The clocks do not separate
driver threads or CPU spent inside a wait. Even that aggregate increase
is small compared with the device and completion changes. Work was
fixed within each pair. With two readers T2 used 1,792/1,880 B and
peak working storage 55,224/56,228 B without/with blur. With six readers
these were 1,440/1,528 B and 48,360/49,364 B.

## What this qualifies

Retain both resolutions and the CPU control for a future strategy check.
Re-establish the bottleneck after changing the producer, consumer, table
policy or shader mix. The control demonstrates device sensitivity on
one GPU. It does **not** show that shared work is expensive enough to
change admission. Pre-render P50 including all transfers, generation
and transitions was only 22–47 µs across the high-resolution windows.
The timing boundary cannot price an individual prerequisite.

For [GPU-bound frame scheduling](../../TODO.md#gpu-bound-frame-scheduling),
keep the reader set, culling volume and physical work fixed when
isolating cost accounting. Before a policy comparison, check whether a
measured shared cost actually changes a feasible choice at the intended
budget. A matched replay of one marginal choice is cheaper than another
full policy matrix. If it never differs, a neutral result would repeat
the [8C ambiguity](temporal.md#decision). A repeatable difference with
the same producer would justify the larger comparison. No rendering
strategy, scheduling policy or adoption decision was evaluated here.

## Reproduction and checks

Use the [collection and replay commands](../../benchmarks/vrx/gpu/bottleneck/README.md#reproduction).
The [build log](../data/vrx-9a/bottleneck/checks/build.log) records the
executable, layer and validated shader hashes. The [pilot log](../data/vrx-9a/bottleneck/checks/pilots.log.gz)
includes the rejected declaration, its corrected audits and calibration.
Its filenames after `run-` or `pre-` concatenate API, height, readers,
filter, cost and audit. The first corrected build used 128/512 rounds
without the input and command digests. Native 4K device medians were
1.87 and 7.19 ms in that pilot. Widening the range to 128/1,408 gives
the larger scenes more device demand. The small native preflight
(`pre-`) checks the final build. All pilots are excluded from the matrix.

The [audit order](../data/vrx-9a/bottleneck/checks/audit.log),
[timing order](../data/vrx-9a/bottleneck/checks/time.log) and
[exit statuses](../data/vrx-9a/bottleneck/checks/status.txt) are separate
from the samples. [Verification](../data/vrx-9a/bottleneck/checks/verification.log)
covers the control sources, shader validation, binary hashes, compression
round trips, byte-for-byte replay, corruption tests and an independent
recalculation of all 18 decisions.

There is no matching 8C, 9.6, 9B or original baseline
window for these scenes. The unchanged repetitions provide the control.
This benchmark adds no production code, SDK dependency to the work
package, renderer test fixture, public interface, renderer replay change or
scheduling policy. The parent renderer checks and permanent external
comparisons remain with their roadmap gates.
