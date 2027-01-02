# Per-frame graph compilation by recording path

[Reproduce](../../benchmarks/external/README.md#recording-paths) ·
[Samples](../data/recording-028811a/samples.log.gz) ·
[Run statistics](../data/recording-028811a/summary.csv.gz) ·
[Differences from fresh](../data/recording-028811a/paired.csv) ·
[Repeated and asteroid frames](../data/recording-028811a/losses.csv)

**Keep reuse opt-in and retain the shared graph driver.** In a single
render group with 10k unique meshes, reuse saved 33–89 µs of compilation
against fresh recording in both orders on both backends. It still spent
about 268 µs resolving inputs and 273 µs checking bindings. Fresh scheduling
took 104 µs, almost all in the renderer's dependency declaration callback.
The [historical losses](#locating-the-earlier-losses) span several CPU
stages and post-submit waits. No production change follows from this study.

## Frame results without probes

Each cell gives **compile µs / completed FPS / drained P99 ms**. Values
are the median of two run statistics from the checkout (`bare`). See
[timing boundaries](#timing-boundaries) for the windows and order rule.
All inputs are resident except dynamic materials. SDL means SDL GPU on
Vulkan. The other backend is native VRX Vulkan.

| Producer | Backend | Explicit | Fresh | Plan |
|---|---|---:|---:|---:|
| Unique | SDL | 291.36 / 559.7 / 2.159 | 954.74 / 386.0 / 3.021 | 869.91 / 400.2 / 3.186 |
| Unique | Vulkan | 292.87 / 716.2 / 1.767 | 951.93 / 465.0 / 2.395 | 893.29 / 475.2 / 2.425 |
| Ordinary dynamic | SDL | 108.25 / 2127.5 / 0.634 | 793.86 / 798.3 / 1.576 | 680.55 / 883.6 / 1.294 |
| Ordinary dynamic | Vulkan | 108.69 / 2337.8 / 0.535 | 791.65 / 833.6 / 1.363 | 678.94 / 920.9 / 1.264 |
| Ordinary resident | SDL | 109.00 / 2227.6 / 0.570 | 794.40 / 810.6 / 1.494 | 676.12 / 894.2 / 1.322 |
| Ordinary resident | Vulkan | 110.80 / 2477.6 / 0.529 | 785.10 / 839.3 / 1.300 | 675.20 / 944.8 / 1.186 |
| Binned | SDL | 12.24 / 4573.6 / 0.324 | 44.43 / 3737.5 / 0.318 | 37.04 / 3960.6 / 0.345 |
| Binned | Vulkan | 12.57 / 5673.0 / 0.234 | 42.96 / 4759.8 / 0.284 | 37.02 / 4860.2 / 0.251 |
| Repeated | SDL | 5.00 / 7730.7 / 0.186 | 6.07 / 7672.7 / 0.196 | 5.66 / 7657.4 / 0.189 |
| Repeated | Vulkan | 5.23 / 7535.7 / 0.205 | 6.44 / 7464.6 / 0.220 | 6.02 / 7382.2 / 0.224 |
| Asteroids | SDL | 82.83 / 534.0 / 0.984 | 209.54 / 497.2 / 1.157 | 197.09 / 491.7 / 1.008 |
| Asteroids | Vulkan | 83.57 / 543.0 / 0.873 | 212.96 / 506.6 / 1.076 | 200.61 / 493.4 / 1.044 |

Across both builds, two orders and both backends, explicit beat fresh
compilation and FPS in all 32 unprobed unique and material comparisons.
The [paired differences](../data/recording-028811a/paired.csv) show where
plan reuse translates into delivery. Each count below is out of eight
comparisons against fresh at the specified probe setting.

| Producer | Lower compile, probes on / off | Higher FPS, on / off | Lower P99, on / off |
|---|---:|---:|---:|
| Unique | 8 / 8 | 7 / 8 | 2 / 6 |
| Ordinary dynamic | 8 / 8 | 8 / 8 | 8 / 6 |
| Ordinary resident | 8 / 7 | 8 / 7 | 7 / 8 |
| Binned | 8 / 8 | 8 / 8 | 6 / 5 |
| Repeated | 7 / 8 | 4 / 4 | 3 / 5 |
| Asteroids | 6 / 8 | 5 / 4 | 5 / 6 |

- Unique Vulkan gained 4.3 and 16.1 FPS unprobed in the checkout. The
  corresponding P99 changes were −7.5 and +67.5 µs. SDL gained 3.9 and
  24.6 FPS with P99 moving +385 and −56 µs. Both backends spent less
  process CPU with reuse, by 46 and 93 µs per frame respectively.
  GPU medians stayed near 201 and 214 µs. One instrumented SDL control
  lost 4 FPS despite saving 76 µs of compilation.
- Ordinary resident Vulkan lost in the first unprobed base run. Plan
  compilation rose from 785 to 821 µs and delivery fell from 853 to
  839 FPS. In reverse it fell from 797 to 668 µs and gained 95 FPS.
  The checkout saved 110 µs in each order. The identical binaries and
  similar first-order recording and submit times place that exception
  inside compilation. Its inner clocks were disabled. Keep this loss
  unresolved at the limit. A paired trace of the same captured inputs
  with stage clocks would help if it recurs.
- With binned inputs reuse saved 5.7–7.8 µs per frame in the checkout.
  SDL P99 rose in both unprobed orders by 30 and 23 µs, while it fell
  in both base orders by 21 and 39 µs. No reliable tail benefit follows.
  One-time unprobed plan construction cost 101–148 µs in these four
  checkout processes, versus 15–32 µs for unique meshes. The much smaller
  binned saving needs more frames to recover setup.

## Which stages account for the difference

Continuous medians in µs from the checkout with probes (`stages`), taking
the median of four run medians across both backends and orders. Each graph
cell lists **fresh / plan**. The fresh schedule includes the declaration
and hazard clocks. A plan uses neither fresh expansion nor scheduling.

| Producer | Resolve | Fresh expand | Fresh schedule | Plan instantiate | Lower | Allocate and freeze | Emit |
|---|---:|---:|---:|---:|---:|---:|---:|
| Unique | 271.5 / 267.7 | 240.8 | 103.5 | 272.9 | 16.1 / 16.1 | 51.9 / 52.2 | 120.9 / 120.1 |
| Ordinary dynamic | 272.5 / 263.4 | 270.9 | 111.5 | 277.3 | 16.1 / 16.5 | 22.6 / 21.0 | 3.6 / 3.7 |
| Ordinary resident | 270.0 / 266.9 | 269.8 | 112.4 | 278.5 | 16.1 / 16.5 | 22.7 / 20.6 | 3.7 / 3.6 |
| Binned | 13.2 / 9.2 | 7.2 | 9.6 | 14.7 | 0.5 / 0.4 | 1.2 / 1.3 | 3.2 / 3.2 |
| Repeated | 0.36 / 0.27 | 0.27 | 0.46 | 0.25 | 0.13 / 0.08 | 0.07 / 0.06 | 0.09 / 0.10 |
| Asteroids | 55.3 / 52.3 | 48.7 | 22.0 | 55.1 | 3.6 / 3.1 | 6.7 / 6.3 | 12.3 / 12.4 |

**Unique.** Explicit compilation took 295 µs with probes. All three paths
spent 14–15 µs gathering packets, 71 µs validating them, 6 µs ordering,
43–44 µs batching, 10–11 µs generating records and about 121 µs emitting.
The explicit snapshot cost 0.05 µs. Both graph paths additionally resolve
names, ranges and material views for every packet. The fresh path expands
four reads per indexed packet and checks their dependencies. Of 103.5 µs
in compact scheduling, 103.0 µs went to declaration and 0.09 µs to storage
hazards. With one group, almost no time remains for topology and publication.
This does not predict the cost of many groups or overlapping writes.

Reuse replaces expansion and scheduling with binding and permission
checks over the frame's selections. Both graph paths also
[freeze draw geometry](../../vendor/vrx/src/rendering/compiler/instances.c)
for submission. Table allocation and freezing together cost about 26 µs
more than explicit. Neither path shortens the emitted draw stream.
Unprobed Vulkan recording itself cost 133 / 231 / 234 µs for explicit /
fresh / plan. That cost precedes the compile comparison.

**Materials.** At fixed 10k packets, emitting 256 draws greatly reduces
encoding, yet graph resolution still takes about 270 µs. In the resident
case, 111.2 of 112.4 µs in fresh scheduling went to dependency declaration.
Feeding 256 binned packets cuts the number of per-packet selections while
retaining 256 sampled imports. On Vulkan, unprobed fresh packing rose
from 16.2 to 28.6 µs. Recording fell from 219.7 to 5.1 µs, compilation
from 785 to 43 µs and process CPU from 1,193 to 210 µs. GPU time stayed
near 43.5 µs. This is a producer decision where grouping is legal. It
changes the cost of every recorder.

## Matched controls

2027-01-02, from `028811a` with the benchmark changes here. The
[build](../../benchmarks/external/build.sh) linked the same harness against
the renderer from [`6733fa9`](baseline.md) and the checkout. The headers
and compiler sources matched. The replay source changes since the baseline
include a private first-index experiment. With production slice binding,
the [executables](../data/recording-028811a/build.sha256) were byte-identical
across revisions at each probe setting. Use the paired base runs to gauge
variation. They cannot establish a revision speedup.

Ryzen 7 7800X3D, Linux 7.3.0-27, GCC 15.3 `-O3 -DNDEBUG`, SDL 3.5.0,
Vulkan headers 1.4.357, RTX 5080 with driver 620.85.02. The desktop
shared the GPU, at [0% utilization before collection](../data/recording-028811a/before.csv).
Pinned Flecs `fa65547`, [shader inputs](../data/recording-028811a/shaders.sha256),
one renderer thread, three rotating slots, 800×600 offscreen, no presentation
or temporal selection. Use the [saved baseline](baseline.md#what-was-measured)
for scale. Its four runs used the earlier harness with native draw counters
and compiler clocks. The new comparison uses two orders and separate links.

- The [producer](../../benchmarks/external/sdl.c) submits identical spans to
  each path. Explicit packets name slices. Fresh frames define one exported
  color group and record version selections. A plan captures the union of
  permitted reads and one root choice at setup. It takes the same selections
  each frame. Every path uses ordinary packets and full submission validation.
- Ordinary materials alternate 256 textures across 10k slots. The archived
  automatic case uploads geometry every frame. Also hold geometry resident
  to compare against the [binned producer](../../benchmarks/external/draws.h).
  Binning counts materials and scatters matrices during packing. These are
  different producer workloads. Compare recorders **within** a row.
- Repeated geometry forms one span of 10k instances. Asteroids retain live
  Flecs update, extraction and projection, consecutive runs and both sides
  of the wrap. Fixed mesh bins would remove part of the work under review.
- Four-frame synchronization validation includes slot reuse. The separate
  207-frame audit checks native bindings, draw and instance counts, transfer
  regions, bytes and memory flags. The [image check](../../benchmarks/external/main.c)
  checks slot colors and compares every pixel against strict SDL at frames
  1 and 4 under validation and 1, 106 and 207 under audit. Asteroids add
  49, 50, 99 and 100.
- The [stream check](../../benchmarks/external/addressing.c) compares source
  vertices and indices, projected mesh, material and matrix per slot, T2 and
  each used staging request byte for byte with explicit SDL. Reserve matching
  setup identities in the audit so generations remain comparable. Verify
  exactly one pass on target zero and graph work ID 1. Compare its common
  header with the explicit opcode, preserving all color actions, plus the
  full prefix and suffix. The original commands go to submission. The graph
  work ID adds four bytes. Raw digests still match within each encoding.
- Separate copy commands read [SDL](../../benchmarks/external/sdl.c) and
  [Vulkan](../../benchmarks/external/vulkan.c) device buffers after submission.
  Check immutable geometry once, dynamic geometry each frame and the entire
  matrix and generated record stream each frame against mapped bytes saved
  before unmapping. A pilot included Vulkan readback fences in the observer.
  Moving downloads outside the observer restored the slot wait bound. The
  pilot supplied no timed frames. Temporary streams and images are discarded.

All 148 validation and 148 audit processes passed. Across the six producers
and four builds, 144 cases checked 211 frames each, including the reference
writers. The four additional strict references in each phase supplied the
image controls. This covers 840 full images, 30,384 buffer checks by frame
and 49,680,000 [effective native addresses](../../benchmarks/support/gpu/external_audit.h)
on unique meshes. All audited copies matched memory flags 14 → 1. The
[comparator test](../../benchmarks/external/test_recording.c)
accepted the graph encoding and rejected eight independent changes to the
input, uploaded bytes, copy, pass tag, target, clear, work ID and draw.

## Physical work

Each packet is 80 B. T2 bytes below include the upload and complete pass
for explicit recording. Add four bytes for either graph path. Useful and
transferred bytes agree. Each emitted draw adds one generated record-table
request to the producer uploads. Copy planning combines adjacent ranges.

| Producer | T1 packets | Draws | T2 bytes | Upload bytes / copies | Peak bytes, explicit / fresh / plan |
|---|---:|---:|---:|---:|---:|
| Unique | 10,000 | 10,000 | 680,140 | 800,000 / 1 | 3,120,284 / 4,882,904 / 4,882,520 |
| Ordinary dynamic | 10,000 | 256 | 11,492 | 1,460,000 / 3 | 2,760,976 / 4,067,692 / 4,081,588 |
| Ordinary resident | 10,000 | 256 | 11,428 | 800,000 / 1 | 2,100,788 / 3,407,504 / 3,421,400 |
| Binned resident | 256 | 256 | 11,428 | 800,000 / 1 | 853,556 / 990,992 / 1,004,888 |
| Repeated | 1 | 1 | 208 | 800,000 / 1 | 800,516 / 803,312 / 802,928 |
| Asteroids | 1,000–2,000 | 1,000–1,001 | 68,356–68,424 | 4,000,000 / 1 | 4,360,604 / 4,662,448 / 4,662,568 |

Peak is the maximum [reported frame working set](../../vendor/vrx/README.md#measurements).
It excludes temporary logical analysis and setup plan storage. Unique draws
use 68.014 explicit T2 bytes per draw. Ordinary resident materials use 44.64
and combine 39.06 input packets per draw. Binned materials use the same
command space with one packet per draw. The producer changes matrix order
and record contents, so equal bytes across these two producers are a size
comparison only.

Retained Vulkan allocation bytes matched across paths, orders and probe
settings within each backend and producer. For unique meshes they were
105,645,856 on SDL and 11,482,144 on Vulkan. Both resident material
producers retained 105,645,856 and 9,611,296 B. Process RSS after draining
spanned 107,933,696–182,120,448 B across timed processes, including drivers.

## Timing boundaries

Each of 288 timed processes has one cold frame and four further warmups. Continuous
frames 6–106 supply the stage and GPU medians. Completed FPS divides 101
by the sum of consecutive GPU end intervals in seconds, including idle gaps.
Process CPU spans preparation through the final drain divided by 101. Frames
107–207 are individually drained. Latency starts after preparation at render
entry and ends after device idle. P99 is the second slowest of 101. Each
[summary](../data/recording-028811a/summary.csv.gz) row includes nearest-rank
P50, P95 and P99. Two short windows cannot establish stable tail rates.

The [runner](../../benchmarks/external/integrated.py) reverses the complete
sequence after one order. Within a producer and backend, run explicit,
fresh, plan for base and current with clocks, then base and current without.
Reverse the triples and build order together. Keep all losses. Require the
same direction in both unprobed orders for a saving on that metric. A mixed
result stays unresolved. Inspect the identical control before interpreting
small or probe-sensitive differences.

| Clock | Boundary |
|---|---|
| Plan | One call to compile the definition during setup. Excluded from frame times. |
| Begin, pack, record | Slot acquisition including fence wait and frame begin. Then producer allocation, bindings and packing. Then span creation and encoding. |
| Resolve | Pinned registry snapshot and, for graphs, [join and resolution](../../vendor/vrx/src/rendering/recording/declarations.c) of actual packet selections. |
| Gather, packet | Packet references and phase counts, then validation before culling. |
| Expand, schedule | Fresh [logical access expansion](../../vendor/vrx/src/rendering/recording/logical.c), then compact projection. [Dependency declaration and storage hazards](../../vendor/vrx/src/rendering/constraints/dependencies.c) nest inside schedule. Declaration includes allocation, indexing and coverage. |
| Instantiate | [Plan frame checks](../../vendor/vrx/src/rendering/compiler/instantiate.c) of bindings, sharing, aliases, operands and per-draw read permissions. No schedule rebuild. |
| Lower | Per-frame partition time less expansion, scheduling and instantiation. Includes phase partition, group sequence checks, live span traversal, lowering, cleanup and phase preparation. |
| Sort through emit | [Compiler counters](../../vendor/vrx/README.md#measurements) for local ordering, batching, table allocation and freezing, record generation, copy planning and T2 emission. |
| Submit, drain | Submit includes full validation, replay and queue submission. Drain is latency less renderer wall on the same isolated frame. Neither includes preparation. |

The [additional clocks](../../benchmarks/external/recording.c) wrap whole
calls. Check nesting, expected paths and the exclusive sum within the outer
compile clock each frame. No per-draw clocks. Residual time includes timer
overhead. Independently ranked medians need not sum. Bare runs disable
compiler stage timers, omit all linker probes including validation, replay
and fence clocks, and disable native draw counters. Outer clocks, GPU
timestamps and transfer counts remain. Missing inner times are marked
`NA` in the summary. These switches change together.

## Locating the earlier losses

The [23.4 comparison](https://github.com/KenthJohan/gxplan2/blob/6733fa97349c37768d80ded1063227f341c1ebc8/docs/benchmarks/graph-closure.md#limits-and-repeated-losses)
compared `ea437e3` with `fb37504`. Replaying both archived logs reproduces
both summaries byte for byte. The [decomposition](../data/recording-028811a/losses.csv)
keeps the continuous means and selects the actual ordinal at drained P99
in each run. All changes below are after minus before, in µs, forward /
reverse. GPU intervals can overlap CPU work. Wait is inside begin and
validation and replay are inside submit.

| Original fresh frames | Completion interval | Preparation | Slot wait | Compile | Submit | GPU |
|---|---:|---:|---:|---:|---:|---:|
| Repeated SDL | +4.14 / +15.13 | +0.83 / +7.66 | +3.86 / −0.86 | −0.08 / +0.97 | −0.48 / +4.65 | +0.71 / −0.24 |
| Repeated Vulkan | +9.19 / +5.43 | +2.72 / +5.19 | +0.25 / −0.75 | +0.61 / +0.36 | +3.79 / +0.29 | +0.11 / −1.96 |
| Asteroids Vulkan | +26.30 / +136.49 | +7.78 / +77.81 | +0.06 / +0.04 | +6.99 / +20.18 | +7.44 / +27.38 | +0.26 / +1.41 |

On repeated SDL, waiting grew in the first order. Preparation and submission
grew in the second, including 3.08 µs of extra validation. On Vulkan most
of the second loss was preparation. In all four cases the entire change in
mean compilation was below 1 µs. On Vulkan asteroids the larger loss also
included 14.75 µs more validation and 9.49 µs more replay.

| Original P99 frame | Latency | Wall | Of which compile | Of which submit | Drain |
|---|---:|---:|---:|---:|---:|
| Repeated SDL explicit | +422 / +409 | −25 / −7 | −3 / 0 | −22 / −8 | +447 / +415 |
| Asteroids Vulkan fresh | +128 / +205 | +102 / −172 | +73 / −66 | −1 / −87 | +27 / +377 |
| Asteroids SDL plan | +282 / +320 | −201 / −141 | −37 / −105 | −84 / −20 | +483 / +461 |
| Asteroids Vulkan plan | +175 / +191 | −17 / +440 | −5 / +162 | −5 / +192 | +192 / −249 |

Draining explains the repeated explicit and both SDL plan tail losses.
The two Vulkan fresh tails moved for different reasons. The second rose
despite lower compile and submit time. The second Vulkan plan tail spent
more time across CPU stages, including validation and replay, without
invoking the graph driver. These observations localize elapsed time.
They do not identify a scheduler, driver or hardware cause for a long drain.

### Matched repeats and limits

The new matrix repeats the inputs with identical control binaries. It
tests variation at the present revision. Only the original pairs compare
the pre-migration and post-migration code.

- Unprobed repeated fresh intervals changed by +2.45 / −1.98 µs on SDL
  and −2.37 / +1.95 µs on Vulkan between identical builds. Record
  generation took 4.7–5.0 µs with clocks and dominated all three compiles.
  The entire fresh schedule took 0.46 µs. Reuse won unprobed FPS in only
  four of eight comparisons, just as with clocks.
- With asteroids the checkout's unprobed plan beat fresh median compile
  time by 9–16 µs in all four comparisons. It gained FPS in forward order
  only. In reverse the mean completion interval grew by 53 µs on SDL and
  123 µs on Vulkan. Preparation grew by 37 and 72 µs, submission by 16
  and 31 µs, and begin changed by less than 0.4 µs. Vulkan mean compile
  time grew by 5 µs even though its median fell by 9 µs. With probes the
  reverse Vulkan interval instead **fell** by 86 µs, including lower
  preparation and submission times. Neither setting isolates timer cost.
- On the unprobed Vulkan asteroid plan, P99 moved +278 / −166 µs
  **between identical binaries**. The mixed result and the historical
  bypass losses give no basis for attributing tails to the graph driver.
  If a delivery decision depends on this margin, replay one captured
  projection in both orders alongside the live producer. That separates
  preparation variance at the cost of dropping live extraction from one
  control. Keep the two-order limit here.

For these single-group workloads, target repeated resolution and read
checks before changing graph ordering. Reconsider that priority if a
matched multigroup workload spends the gap in traversal after excluding
renderer callbacks. An explicit pass also lacks the graph's dependency,
culling and permission semantics. Its lower time measures the cost of this
choice on already ordered work.

## Verify the samples

From the repository root with Python 3 and Git history through `6733fa9`.
The analysis reproduces both old summaries and the new summary from raw
frames before deriving the two CSV tables. Offline checks use the recorded
digests, coverage and native counts. [Collection](../../benchmarks/external/README.md#recording-paths)
is required for byte comparisons and synchronization validation.

All 90,844 CPU/GPU frame pairs replayed. A clean rebuild reproduced the
four executable hashes, shaders and timing layers. Both benchmark builds
with the shared stream checker compiled with warnings as errors. All
20 external sample tests, Clang format, shell syntax and Python type checks
passed. No production renderer, Work, public header or example changed.

```bash
set -euo pipefail
data=docs/data/recording-028811a
out=$(mktemp -d)
(cd "$data" && sha256sum -c SHA256SUMS)
sha256sum -c "$data/shaders.sha256"
python3 -B benchmarks/external/recording.py "$data" "$out"
cmp "$data/paired.csv" "$out/paired.csv"
cmp "$data/losses.csv" "$out/losses.csv"
python3 -B benchmarks/external/test_samples.py
```
