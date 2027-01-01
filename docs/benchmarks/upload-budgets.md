# 8.4 Upload placement and staging budgets

Verified 2026-12-25 in the working tree following `1496235` (8.3).
[Upload flow](../architecture.md#current-upload-path) ·
[Frame allocation](../../vendor/vrx/README.md#frame-allocation) ·
[Measurements](../../vendor/vrx/README.md#measurements) ·
[Raw runs](../data/vrx-84/)

Keep the public factories on regular staging. Prefer checked adaptive
partitions for experiments with bounded producers. For unknown demand
continue to mirror when all destinations fit and share a cursor otherwise.
Use blocks for known runs of independent small writes.

## Demand and publication

The old staging experiment changed writer pointers and source origins but
left claims bounded by the whole mapping and the GPU stride. An underestimated
vertex partition could overwrite the next source. The
[allocator](../../vendor/vrx/src/rendering/resources/frame_allocator.c) now installs
the origins, writers and effective capacities together before the first
reservation. Each claim, including a block or table suffix, checks its
own capacity before committing either head. GPU slot strides stay fixed.
Failure to obtain ordering scratch is an error. Rejection of an infeasible
manifest leaves the shared layout unchanged.

| Point in a frame | Available information |
|---|---|
| Setup | The selected plan constrains permitted reads and layouts. Producer CPU reads, validation reads, coherent memory types and the three-slot budget constrain routes. A declaration can be dead. |
| Before recording | A producer may supply per-arena high-water bounds including gaps and transfer tails. Programming a quota requires these bounds. There is no estimate from the last frame. |
| Join | The sealed log contains actual requests, useful bytes and addresses. Any surviving graph operation keeps the entire entry prefix, even for discarded branches. A fully culled frame keeps the demand counters but publishes no bytes and consumes no slot. |
| After scheduling and batching | Surviving indexed inputs determine exact table count, bytes and alignment. The compiler reserves one suffix. Failure preserves producer claims for retry or cancellation. |
| Submission | T2 can merge adjacent producers and records. Native replay splits at physical route changes. Scheduled GPU overwrites retain their position. Direct stores can publish entry values only. |

[Stream tests](../../vendor/vrx/tests/stream.c) cover a rejected three-element
block across an index partition, five-byte tails, all three slot strides,
a 32 B suffix failing with 16 B left, a successful 16 B claim and the next
begin with unknown demand. [Graph tests](../../vendor/vrx/tests/support/graph_images.h)
retain 398 useful producer bytes and transfer 400 for a surviving clear,
zero for a fully culled plan. Generated tables and scheduled copies enter
separate counts.

On [RTX](../data/vrx-84/nvidia.log) and [Radeon](../data/vrx-84/radeon.log)
all eight private routes in both compiler modes preserved coverage,
shader IDs, images, gaps, initialized tails and storage readback. The
[fixture](../../vendor/vrx/tests/support/placement.h) checks five producer
requests (262 useful B, 264 initialized B), 64 generated B and 400 occupied B
including alignment holes. It checks observed host and direct publication.
Only retired slots permit writes. A failed fence wait denies mapping.
Cancelling a half-written word abandons its generation even if the stores
reached the destination. Corrupted generations, records and T2 ranges fail
before publication. Incompatible memory bits, an unmirrored mapping and a
local budget one byte short each fail explicitly.

## Native placement

Compare [6L fixed asteroids](placement.md#fixed-asteroids) using 50,000
instances, 1,000 fixed bins, 66,000 B of resident geometry and an 800 × 600
offscreen target. The coordinator builds bins, scatters 3.2 MB of matrices
and submits 1,000 draws. VRX generates 0.8 MB of indexed records. The
[planner](../../vendor/vrx/src/rendering/backend/vulkan/submit.c) keeps CPU-read
inputs and generated records on the regular mapping through validation.
Matrix-local and direct require write-only producers. Bulk-local copies
validated data in replay. The historic record-local probes bypass selection
to measure uncached CPU reads.

| Route | Native transfers per frame by source → destination flags | Extra mapped staging across slots | Host repack | Direct stores |
|---|---|---:|---:|---:|
| Cached (`slices`) | 4 MB, 14 → 1 | 0 | 0 | 0 |
| Matrix-local | 3.2 MB, 7 → 1 and 0.8 MB, 14 → 1 | 12,001,536 B | 0 | 0 |
| Bulk-local | 4 MB, 7 → 1 | 12,001,536 B | 4 MB | 0 |
| Matrix-direct | 0.8 MB, 14 → 7 | 0 | 0 | 3.2 MB |

Flag 1 means device-local, 7 adds coherent host visibility, 14 means
cached coherent host-visible memory. Local staging requires another
4,000,512 B per slot. Direct uses the mapped GPU destination. Host repack
excludes initial packing. Peak Vulkan allocations include setup and
resident resources. RSS includes the process and any captured inputs.

The [runner](../../benchmarks/external/uploads.py) compares independent
processes in forward and reverse order, reversing input order too.
The [recorded path](../../benchmarks/external/main.c) captures the first
Flecs projection and 500 binding changes per subsequent frame. Reconstruction
matches each full projected array byte for byte before timing. The 3,006
updates occupy 18,036,000 B. Timed replay applies the captured changes.
Live preparation includes update, extraction and projection. Both paths
time binning, packing, normal validation and replay. Each has one cold
frame, four more warm-ups, 1,501 continuous frames and 1,501 individually
drained frames. Completed FPS uses GPU end-to-end intervals including
gaps. Process CPU per frame includes preparation through the final drain.
Drained latency starts at renderer entry after preparation and ends at
device idle. Whole-command GPU timestamps exclude preceding host writes.

Separate audits run 207 frames per input and route with a strict SDL
reference. Frames 1, 49, 50, 99, 100, 106 and 207 check every instance
center and every pixel. Audit checks include stream digests across routes,
native bindings and memory flags. Every timed frame checks draw and
instance counts, T1/T2 sizes and physical copy, repack and direct bytes.
Nearest-rank tails are per process. Clock samples use monotonic time,
the maximum reported CPU frequency and driver graphics and memory clocks,
with a 100 ms sleep between queries. Sampling is asynchronous and can
perturb the host. Frequencies are dynamic.

[RTX summary](../data/vrx-84/placement/nvidia/summary.csv) ·
[RTX clocks](../data/vrx-84/placement/nvidia/clocks.csv) ·
[Radeon summary](../data/vrx-84/placement/radeon/summary.csv) ·
[Radeon clocks](../data/vrx-84/placement/radeon/clocks.csv)

Forward / reverse orders. Times are µs per frame. GPU and drained values
are medians unless marked P99. Interval P99 includes gaps between GPU
completions. Each route had 80,000 B of T1, 68,356 B of T2 and 4,232,500 B
of peak compiler storage. The summaries include P95 and per-stage costs.

| GPU | Input | Placement | Completed FPS | CPU | GPU time | Drained | Drained P99 | Interval P99 |
|---|---|---|---:|---:|---:|---:|---:|---:|
| RTX | recorded | cached | 1,876 / 1,871 | 533 / 534 | 178 / 179 | 607 / 609 | 639 / 1,086 | 578 / 632 |
| RTX | recorded | matrix-local | 2,225 / 2,235 | 449 / 448 | 75 / 75 | 519 / 523 | 662 / 1,022 | 578 / 719 |
| RTX | recorded | bulk-local | 1,837 / 1,845 | 545 / 543 | 44 / 44 | 610 / 612 | 760 / 784 | 623 / 682 |
| RTX | recorded | matrix-direct | 2,227 / 2,232 | 448 / 448 | 66 / 66 | 512 / 510 | 959 / 977 | 617 / 691 |
| RTX | live | cached | 556 / 546 | 1,796 / 1,827 | 178 / 178 | 677 / 660 | 870 / 944 | 2,120 / 2,284 |
| RTX | live | matrix-local | 588 / 596 | 1,699 / 1,677 | 76 / 76 | 573 / 547 | 958 / 756 | 1,962 / 1,964 |
| RTX | live | bulk-local | 544 / 551 | 1,834 / 1,815 | 44 / 44 | 649 / 696 | 837 / 1,058 | 2,214 / 2,195 |
| RTX | live | matrix-direct | 594 / 591 | 1,683 / 1,690 | 66 / 66 | 560 / 547 | 890 / 747 | 2,026 / 2,024 |
| Radeon | recorded | cached | 1,750 / 1,739 | 573 / 576 | 359 / 358 | 873 / 867 | 1,077 / 1,071 | 710 / 742 |
| Radeon | recorded | matrix-local | 2,005 / 2,015 | 500 / 497 | 336 / 335 | 873 / 871 | 1,068 / 982 | 606 / 580 |
| Radeon | recorded | bulk-local | 1,675 / 1,696 | 598 / 591 | 352 / 352 | 992 / 985 | 1,257 / 1,122 | 842 / 742 |
| Radeon | recorded | matrix-direct | 2,032 / 2,024 | 493 / 495 | 274 / 275 | 776 / 774 | 1,004 / 981 | 621 / 663 |
| Radeon | live | cached | 542 / 551 | 1,843 / 1,815 | 372 / 372 | 1,119 / 1,087 | 1,379 / 1,438 | 2,352 / 2,326 |
| Radeon | live | matrix-local | 573 / 573 | 1,745 / 1,747 | 363 / 363 | 1,109 / 1,128 | 1,380 / 1,440 | 2,215 / 2,231 |
| Radeon | live | bulk-local | 523 / 542 | 1,907 / 1,846 | 359 / 354 | 1,265 / 1,243 | 1,525 / 1,494 | 2,415 / 2,294 |
| Radeon | live | matrix-direct | 574 / 565 | 1,740 / 1,768 | 262 / 263 | 799 / 875 | 1,215 / 1,227 | 2,226 / 2,232 |

**Keep direct matrices as a private candidate for these fixed bins.**
With recorded inputs they increased completed throughput 18.7 / 19.3%
on RTX and 16.2 / 16.4% on Radeon. Peak Vulkan allocations stayed at
28.36 / 28.56 MB respectively. Median preparation was about 1 µs in
all recorded cases. Matrix packing fell from 286 to 193–194 µs on RTX
and 276 to 192–193 µs on Radeon. Validation still took 105–108 µs.
Live direct gains were 6.8 / 8.2% and 5.9 / 2.4%. Live Flecs preparation
also fell by about 90–110 µs per frame. The recorded result shows that
a gain persists independently of that preparation change.

Drained P99 on RTX moved in opposite directions between orders for both
inputs. Recorded completion P99 increased in both orders. Radeon direct
improved both tails in both orders. The sampled graphics clocks ranged
from 210 to 2,865 MHz on RTX and 600 to 2,200 MHz on Radeon. Radeon held
2,200 MHz in the recorded throughput samples. Sampled memory clocks were
15,001 and 2,400 MHz respectively. A frequency sample spans neither a
specific draw nor an entire latency tail. These observations cannot
assign a cause to individual spikes.

Matrix-local approached direct throughput but added 12 MB and still
transferred all bytes. Bulk-local achieved 44 µs GPU time on RTX but
raised recorded submit time from 169–170 to 310–311 µs. Its host copy
lost completed throughput on both devices with recorded inputs. Defer
both extra allocations. Keep the cached default for unclassified CPU
reads and other workloads. Recorded process RSS was 169.5–169.8 MB on
RTX and 97.8–98.0 MB on Radeon versus 151.6–151.8 and 79.2–79.4 MB live.

The [initial sweeps](../data/vrx-84/pilot/placement/) and
[RTX repeat](../data/vrx-84/pilot/confirmation/nvidia/) used a 560 MB
loop of 100 projected frames. All routes within an input saw the same
data. After 100 frames live mesh IDs advanced while the loop restarted.
That run also streamed a different working set. Its recorded direct
gains of 19–25% on RTX and 7–8% on Radeon cannot isolate the effect of
placement on the full live sequence. One RTX live direct run reached
only 427 FPS with 1.87 ms median preparation. Its reverse reached 597
with 1.23 ms. The repeat reached 587 / 580. Keep the samples separate
from the full-history comparison.

## Scheduled quotas

[Summary](../data/vrx-84/quotas/summary.csv) ·
[RTX samples](../data/vrx-84/quotas/nvidia/) ·
[Radeon samples](../data/vrx-84/quotas/radeon/) ·
[Workload](../../benchmarks/vrx/gpu/graph/quotas.c)

Each backend creates one reusable plan with four root choices. Each
policy uses 3 MiB of staging and 2 MiB per vertex, index and storage
destination per slot (9 MiB staged and 18 MiB destination capacity over
three slots). Partitions require one retained ordering array of up to
256 four-byte indices. The first accepted partition allocates it during
warm-up. Timings use the same renderer across policies. Fixed divides
staging into thirds. Adaptive rounds vertex and index high waters up to
256 B and leaves the rest to storage, subject to the 2 MiB destination limit.

Each frame interleaves 64 requests per arena, including two independent
4 KiB model arrays. Producer demands cycle in KiB.

| Manifest | Vertex | Index | Storage | Fixed result |
|---|---:|---:|---:|---|
| Balanced | 1024 | 1024 | 1020 | Fits with table headroom |
| Vertex-heavy | 2048 | 256 | 256 | Rejected before recording |
| Index-heavy | 256 | 2048 | 256 | Rejected before recording |
| Storage-heavy | 256 | 256 | 2044 | Rejected before recording |
| Exact storage third | 256 | 256 | 1024 | Fits producers, fails on any table |

Consecutive groups of five frames cycle through both views, the first
only, a clear alone and no live work. Each live view writes `1 + (37 × frame) mod 64`
records of 16 B. The plan charges the actual suffix only after culling.
Each order skips 20 warm-ups, then measures 500 frames per policy per
backend and device (12,000 samples). Timing spans begin through queue
idle, including preparation, failed compilation and complete shared
re-recording when required. The allocation and compile columns cover
the successful compile. Selection measures the initial quota call only.
The shared path has no quota call. This serial latency test makes no
claim about overlapped throughput.

The separate validation runs compare all 4,096 pixels on 240 frames and
read back every occupied payload and generated offset on surviving
frames. Wrappers count actual SDL uploads and Vulkan buffer copies.
The [checker](../../benchmarks/tools/upload_budgets.py) reconstructs the
slot sequence, live records, expected traffic and failures per frame,
including skipped rotation on empty frames. Every policy averaged
630,395 B unused and 1,886,597 B transferred. Shared, fixed and adaptive
averaged 144, 106.2 and 2.25 physical regions including empty frames.

**In each 500-frame series** fixed rejected 300 manifests before any
claim and used shared staging immediately. Another 50 accepted manifests
exhausted storage when the compiler attempted to allocate records. Those
attempts published nothing. Cancellation and a shared re-record completed
each frame. Shared and adaptive had zero rejections and zero failed
allocations. No native allocation failed. Median quota selection took
30–31 ns and median allocation in the successful compile took 40–70 ns.
Clock granularity limits comparisons at that scale.

Each cell gives P50 / P99 in µs. P95 and both compilation and planning
tails are in the summary.

| Device and backend | Order | Shared | Fixed | Adaptive |
|---|---|---:|---:|---:|
| RTX SDL GPU | Forward | 391 / 489 | 370 / 532 | 172 / 233 |
| RTX SDL GPU | Reverse | 389 / 469 | 366 / 460 | 173 / 248 |
| RTX Vulkan | Forward | 308 / 451 | 288 / 452 | 163 / 295 |
| RTX Vulkan | Reverse | 305 / 574 | 306 / 644 | 170 / 526 |
| Radeon SDL GPU | Forward | 500 / 935 | 454 / 824 | 179 / 258 |
| Radeon SDL GPU | Reverse | 501 / 815 | 455 / 827 | 179 / 258 |
| Radeon Vulkan | Forward | 204 / 286 | 202 / 270 | 169 / 241 |
| Radeon Vulkan | Reverse | 202 / 287 | 197 / 255 | 168 / 237 |

Adaptive reduced P50 and P99 in every pairing. Keep it private for bounded
workloads. Spare space in one partition cannot satisfy another after
writers have pointers. Rounding or a larger suffix can still exhaust
capacity. Fixed remains a rejection and recovery control.

The [original changing budgets](staging.md#changing-source-budgets) also
ran through the checked allocator on RTX. In the
[105-case sweep](../data/vrx-84/staging/) per mode and order, the
unculled budget scene kept 389,323 B unused on average. Fixed rejected
75/101 plans and adaptive rejected none. Completed FPS rose from
4,007 / 4,020 to 6,907 / 6,816. These explicit frames have no scheduled
suffix failure. The historical `failures` field counts rejections here.

## Small writes

[Historical descriptor reuse](frame-allocation.md#ordinary-write-descriptors) ·
[Unchanged 8.3 run](../data/vrx-84/workers/before.csv.gz) ·
[Linked positions](../data/vrx-84/workers/positions.csv) ·
[Samples](../data/vrx-84/workers/) ·
[Per-process percentiles](../data/vrx-84/workers/summary.csv.gz)

The unchanged mirrored runner gave 76.57 / 61.18 µs for one worker
claiming 8,192 five- / eight-byte writes. Its original call sites and
uncontrolled code placement differ from the following comparison.

The [controlled runner](../../benchmarks/vrx/cpu/writes.sh) builds 8.3,
8.4 and a temporary 8.4 variant (`known`) using prevalidated ordinary
inputs. All three reuse one descriptor per worker. Only `known` skips
descriptor element count, stride, alignment validity and kind/ID consistency
predicates. Mapping, state, allocation kind, address alignment, extent and
capacity checks remain. No production validation changes. GNU ld places
individual and block entries at 0x3000 and 0x4000 plus 0, 16, 32 or 48 B.
The checker verifies both symbol addresses. This controls entry alignment
without fixing every instruction address or the compiler's code generation.

Each of 48 processes uses 1, 2, 4 and 8 persistent workers with affinity
to CPUs 0–7. Alternate five- and eight-byte writes over individual claims,
64 worker blocks of 128 and one coordinator block. Reverse build, position
and layout order on repeat. Each group has one warm-up and 101 measured
trials for 116,352 samples. Compiler stage clocks are off. Reservation
measures the longest worker interval before its fill, or the coordinator
claim. Producer time spans begin through joined fills. Retries count
failed atomic exchanges summed across workers. Compilation is separate.

[Coverage checks](../../benchmarks/vrx/cpu/vrx_upload_workers.c) verify
unique requests, each pointer and both offsets, all payloads and zero
tails, and one merged copy of 65,536 B. Five-byte writes transfer 40,960
useful B (62.5%), eight-byte writes 65,536 (100%). Requests use 16 B each.
Shared staging starts at zero. Mirrored storage starts at 512 B after
the unused vertex and index partitions.

Median of eight process medians per cell, µs for one worker with zero
retries. Position range spans the four two-order means for 8.4 individuals.

| Layout | Bytes | 8.3 single | 8.4 single | Position range | Known single | 8.4 blocks of 128 | Producer single → blocks |
|---|---:|---:|---:|---:|---:|---:|---:|
| Shared | 5 | 84.25 | 83.65 | 82.52–84.51 | 80.15 | 12.23 | 140.27 → 65.75 |
| Mirrored | 5 | 82.97 | 83.50 | 82.57–83.92 | 79.12 | 12.23 | 139.52 → 65.80 |
| Shared | 8 | 82.23 | 81.37 | 80.24–81.89 | 78.20 | 10.98 | 138.04 → 64.46 |
| Mirrored | 8 | 79.97 | 80.11 | 79.39–80.68 | 77.56 | 11.14 | 136.67 → 64.63 |

Eight workers, individual → 128 per block, same aggregation. Producer
P99 is the median of each process's P99.

| Layout | Bytes | Reserve µs | Retries | Producer µs | Producer P99 µs |
|---|---:|---:|---:|---:|---:|
| Shared | 5 | 1,270 → 11.55 | 110,332 → 627 | 1,295 → 37.12 | 1,747 → 97 |
| Mirrored | 5 | 1,442 → 10.88 | 128,755 → 559 | 1,462 → 36.90 | 1,811 → 90 |
| Shared | 8 | 927 → 11.29 | 83,916 → 619 | 955 → 36.21 | 1,516 → 103 |
| Mirrored | 8 | 1,024 → 11.08 | 92,281 → 585 | 1,058 → 36.21 | 1,570 → 52 |

The coordinator block eliminated retries and took 34.71–36.38 µs through
join with eight workers. Use it when the whole count is available.
Use worker blocks when only local counts are known. With one worker,
removing predicates recovered 2.55–4.38 µs per 8,192 claims. Moving entries
changed checked times by up to 2 µs. Neither explains the entire historical
7G to 7H.2 gap of 14–15 µs for five-byte writes. Those builds used different
call sites and affinity. With eight workers, mirrored five-byte individual
reservations increased from 1,261 to 1,442 µs versus 8.3 while shared
eight-byte reservations fell from 1,025 to 927 µs. Retries moved with time.
Treat individual contention as unresolved. Keep the validation and exploit
known counts before tuning instruction placement.

## Shared checks

[Verification](../data/vrx-84/checks.log) ·
[Renderer tests](../data/vrx-84/gpu.log) ·
[Graph audit](../data/vrx-84/graph/audit.csv) ·
[Output hashes](../data/vrx-84/graph/outputs.sha256) ·
[Chains](../data/vrx-84/graph/chains.csv)

The 52 graph cases, pass chains, plan rows, shader and output hashes
matched [8.3](../data/vrx-83/graph/). The 144 RTX transient capacity
rows also matched. The GPU suite covers presentation and recovery on
RTX. Both devices passed placement and the scheduled workload on their
supported paths. Forcing X11 for the Radeon SDL reference failed at
swapchain creation. Selecting the default SDL display fixed setup.
All three examples ran 12 frames on both backends. Bake refresh, recursive
and Flecs builds, the 75-case Flecs check, formatting, strict C and
Python checks, shader validation, Doxygen and the 11 architecture diagrams
passed. All 19 host suites passed AddressSanitizer and UndefinedBehaviorSanitizer
outside the sandbox after LeakSanitizer could not inspect traced processes.

[Before](../data/vrx-84/before.csv) · [After](../data/vrx-84/after.csv) ·
[Repeat](../data/vrx-84/repeat.csv) · [Paired runs](../data/vrx-84/cpu/) ·
[8.3](../data/vrx-83/repeat.csv) · [M1](../data/vrx-baseline.csv)

All 32 explicit CPU cases matched work, commands, uploads and working
bytes. The SDL doubles time begin through compile. Standard runs retain
the median elapsed sample of five, or 101 for pairs. Median per-case
elapsed ratios after / repeat were 0.995 / 0.999 versus the fresh control,
1.012 / 1.000 versus 8.3 and 0.774 / 0.765 over the 22 shared M1 keys.
M1 used different setup and upload accounting. On repeat, 100k unique
optimized inputs cost 15.16 ns to record and 29.55 ns to compile each,
with 80 B T1 per input and 68 B T2 per emitted draw. Identical recording
went from 1.550 to 0.481 ms with four workers (3.22×).

Four alternating build pairs rechecked three cases slower by over 5%
in both short runs. Median ratios were 0.994 for four-worker reference
identical, 1.002 for optimized uploads and 0.963 for optimized mixed 16 MiB.
All three changed direction. This leaves the [earlier mixed comparison](transients.md#mixed-upload-timing)
against `062eee9` open. [Before](../data/vrx-84/before.log),
[after](../data/vrx-84/after.log) and [repeat](../data/vrx-84/repeat.log)
matched all 480,000 pixels. Median GPU times for three regions and 148 B
were 8.29, 7.22 and 7.38 µs over 12 frames each. CPU medians were 13.28,
10.52 and 13.15 ms including waits.

## Reproduction

Linux 7.3.0-23-generic x86-64, Ryzen 7 7800X3D, GeForce RTX 5080
(620.73.04), integrated Radeon (RADV RAPHAEL_MENDOCINO), GCC 15.3.0,
SDL 3.5.0 and Vulkan headers 1.4.357. The external builds use Flecs
`fa6554710`, bgfx `480b30456b652d39d5bff0e2cdba07755f3bb910` and
`-O3 -DNDEBUG -DFLECS_NDEBUG -pthread`. The quota and worker controls
use `-O2` with assertions. Use the same host for both devices and run
the following groups separately from the repository root in fresh directories.

1. Capture `bash benchmarks/run.sh --gpu` and `bash benchmarks/run.sh --upload-workers`
   on `1496235`. Run the [alternating explicit CPU comparison](passes.md#reproduction)
   with `1496235` as previous, this tree as current and four pairs.
2. Follow the [recorded and live upload commands](../../benchmarks/external/README.md#recorded-and-live-uploads),
   [scheduled uploads](../../benchmarks/vrx/gpu/graph/README.md#scheduled-uploads)
   and [worker experiments](../../benchmarks/README.md#upload-strategies-and-staging-budgets).
   The [pilot patch](../data/vrx-84/pilot/loop.patch) restores the initial
   100-frame loop and four-frame checker in a separate copy of the
   8.4 tree. Apply with `patch -F0 -p1 -d benchmarks/external < docs/data/vrx-84/pilot/loop.patch`
   before rebuilding that copy. Repeat the RTX portion for confirmation.
3. Run shared checks on a display supporting the selected ICD. The graph
   comparison uses the [working tree runner](../../benchmarks/vrx/gpu/graph/README.md#working-tree-verification).
   Recompute saved summaries with the final commands below.

```bash
set -euo pipefail
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
export SDL_VIDEO_DRIVER=x11
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash format.sh --check
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
env -u SDL_VIDEO_DRIVER VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json \
    bash vendor/vrx/tests/run.sh --placement
bash examples/smoke.sh
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
for file in audit.csv plan.csv outputs.sha256 shaders.sha256 chains.csv chains.sha256; do
    cmp "$out/graph/$file" "docs/data/vrx-83/graph/$file"
done
bash benchmarks/run.sh --gpu > "$out/after.out"
bash benchmarks/run.sh --gpu > "$out/repeat.out"
bash benchmarks/run.sh --gpu-staging "$out/staging"

saved=docs/data/vrx-84
for driver in nvidia radeon; do
    path="$saved/placement/$driver"
    python3 -B benchmarks/external/uploads.py "$path" | cmp - "$path/summary.csv"
done
python3 -B benchmarks/tools/upload_budgets.py quotas "$saved/quotas" | cmp - "$saved/quotas/summary.csv"
python3 -B benchmarks/tools/upload_budgets.py workers "$saved/workers" | cmp - <(gzip -dc "$saved/workers/summary.csv.gz")
```
