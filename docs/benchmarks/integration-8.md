# 8.5 Integrated verification

Verified 2026-12-25 in the working tree following `242a0e6`.
Keep compatible merging and slot-local pooling. Use plans selectively
and keep bounded upload partitions experimental.

The renderer is unchanged from 8.4 (`242a0e6`). The comparisons separate
the cost of retaining a schedule, the work removed by pass merging, the
capacity saved by pooling and the effect of partitioning staging. No temporal
scheduling, persistent draw lists or changes to the public API are involved.

[Raw evidence](../data/vrx-85/) · [Graph windows](../data/vrx-85/matrix/summary.csv) ·
[External windows](../data/vrx-85/graphs/summary.csv.gz) · [Reproduction](#reproduction)

## Combined plan

[Workload](../../benchmarks/vrx/gpu/graph/combined.h) ·
[Measurement loop](../../benchmarks/vrx/gpu/graph/integrated.c) ·
[Collector and checker](../../benchmarks/vrx/gpu/graph/integration.py)

The first device copy feeds a single observable indexed draw into a
64 × 64 RGBA8 target. A second copy supplies the vertices for three
draws sharing another target. The last two draws load their predecessor's
stored color. The final image and second vertex buffer are outputs.
The first target and vertex buffer can retire before the second copy.
The controls change one setting at a time.

| Path | Difference from the combined plan |
|---|---|
| plan | One definition, merged passes, pooled allocations, ordinary shared staging |
| rebuild | Compile the same two choices for every frame. Include setup and owner release in frame time. |
| separate | Compile with `VRX_SEPARATE_PASSES` |
| independent | Set `disable_pooling`. Allocate independent resources each frame. |
| adaptive | Partition the same 1,024 B of staging with the [private 8.4 policy](upload-budgets.md#scheduled-quotas) |

Recompiling preserves the transient declarations that frame-local recording
cannot express. The [historical matrix](#matched-history) separately measures
fresh recording. Regular staging remains the [public policy](upload-budgets.md#native-placement).
Direct matrices are still a native placement experiment. The adaptive trial
reserves 256 B each for vertex and index inputs, leaving 512 B for storage
and generated tables. Each path provides the same six interleaved writes
of 48 B of vertices, 16 B of indices and 256 B of matrices in total.

Selecting no outputs keeps the observable draw and its copy. Removing
the effect in a separate definition permits complete culling. Timings
include recording all four inputs even then. The empty case reports a
CPU completion cost. It has no submitted rate or device interval.

### Measurement boundaries

The graph runner uses fresh processes, one graphics queue, three frame
slots, 32 warm frames, 101 continuous frames and 101 individually drained
frames. The second round reverses process order. One-time setup covers
definition construction through plan compilation. Compile includes frame
binding and partitioning. Frame wall covers entry through submission.
Completed FPS uses elapsed wall from a drained start through the final
drain. Aggregate process CPU covers the same window. Timestamps cover
the whole rendered command buffer, including transfers. Drained latency
includes the idle wait. Nearest-rank P99 is the second slowest of only 101
observations. Treat tails and small changes as descriptive.

### Work and storage

The [samples](../data/vrx-85/matrix/samples.log.gz) include nine-frame
debug runs before timing. The producer records consumers in reverse.
Check the compiled copy and draw order and the three slot generations,
then compare all 24 B of exported vertices and every RGBA pixel. The
checker independently rasterizes the alternating triangle positions
and checks the concatenated images, including the last three slots
after timing. The shorter schedules publish neither output. The
[checker](../../benchmarks/vrx/gpu/graph/integration.py) counts native
pass starts and copies. Neither those counters nor the exported image
can establish that the first draw produced fragments on its private
target. The [untimed follow-up](../../TODO.md#follow-up-from-85) keeps
that target's lifetime unchanged.

| Selection | Live copies + draws | Passes | Color loads / stores | Transferred B | Optimized regions, shared / adaptive | Reference regions |
|---|---:|---:|---:|---:|---:|---:|
| Both outputs | 2 + 4 | 2 | 0 / 2 | 432 | 8 / 5 | 12 |
| Separate passes | 2 + 4 | 4 | 2 / 4 | 432 | 8 / — | 12 |
| Effect only | 1 + 1 | 1 | 0 / 1 | 360 | 7 / 4 | 8 |
| Empty | 0 + 0 | 0 | 0 / 0 | 0 | 0 / 0 | 0 |

Two fewer loads and stores each remove 65,536 B of nominal color
preservation at full coverage. Caches and compression are unmeasured.
The timing layer counts actual buffer copy regions and bytes. A surviving
effect keeps all 320 B of entry uploads, even when only one 16 B record
and one 24 B device copy survive. With all outputs live the tables take
64 B and the two copies move 48 B. The adaptive control changes only
source layout. Separate passes use shared staging.

The first image and vertex buffer use 16,408 B at peak, as does the
second pair. Independent storage binds 32,816 B per full frame. Reusing
storage binds 16,408 B. Three slots therefore retain 98,448 and 49,224 B
of payload respectively. Independent execution has four misses per frame.
Pooling starts with two hits and two misses per slot and reaches four
hits after the first rotation. Native Vulkan still creates an alias per
full frame. Effect-only execution retains 49,224 B under either policy.
The empty schedule binds nothing. These counts exclude allocator padding,
driver objects, staging and command memory.

### Cost of each choice

Optimized combined scene on RTX. Times in µs average the two per-run
statistics. CPU is process time per continuous frame. Compile, frame
and GPU are P50. FPS lists forward and reverse separately. The last
column gives drained latency percentiles.

| Backend and path | Compile | Frame | CPU | GPU | FPS by order | P50 / P95 / P99 |
|---|---:|---:|---:|---:|---:|---:|
| SDL plan | 2.18 | 12.93 | 13.91 | 11.04 | 61,012 / 58,631 | 50 / 54 / 90 |
| SDL rebuild | 2.23 | 18.31 | 19.36 | 10.99 | 51,967 / 50,364 | 58 / 66 / 221 |
| SDL separate | 2.24 | 15.46 | 16.65 | 14.53 | 49,775 / 50,497 | 53 / 61 / 147 |
| SDL independent | 10.10 | 23.37 | 27.63 | 10.70 | 31,463 / 38,029 | 64 / 82 / 110 |
| SDL adaptive | 2.18 | 11.82 | 13.20 | 9.34 | 64,349 / 66,759 | 48 / 51 / 72 |
| Vulkan plan | 3.24 | 15.26 | 15.90 | 11.25 | 55,022 / 49,260 | 47 / 62 / 87 |
| Vulkan rebuild | 2.79 | 17.68 | 17.94 | 11.33 | 47,051 / 55,348 | 52 / 71 / 93 |
| Vulkan separate | 2.73 | 14.52 | 15.42 | 15.65 | 49,386 / 48,646 | 60 / 70 / 117 |
| Vulkan independent | 252.63 | 467.97 | 470.24 | 13.46 | 2,125 / 2,131 | 515 / 586 / 626 |
| Vulkan adaptive | 2.65 | 12.14 | 12.71 | 10.24 | 62,528 / 65,427 | 46 / 58 / 79 |

- **Reuse depends on binding cost.** One-time definition construction
  averaged 15.0 / 17.2 µs. Rebuilding in a warm process cost 4.66 / 4.65 µs
  per frame outside the compile column. SDL gained 16–17% completed FPS
  from reuse. Vulkan gained 17% in one order and lost 11% in the other.
  Keep the [larger binding cases](#matched-history) in the decision.
- **Merge where legal.** T2 shrank from 904 to 672 B. GPU P50 fell
  24% / 28% in both orders. Reference mode saved the same 232 B and
  reduced GPU P50 from 16.96 / 17.50 to 13.50 / 13.04 µs. CPU and tail
  rankings varied, particularly on Vulkan.
- **Pool within the slot.** Capacity savings also avoided substantial
  CPU work. Vulkan independent execution spent about 253 µs compiling
  and 470 µs per frame overall. Even effect-only frames with equal
  retained payload used 251 µs of Vulkan CPU independently versus 9.6 µs
  pooled. This includes allocation, retirement and driver calls. It does
  not isolate an allocator or predict the cost on another device.
- **Keep adaptive quotas private.** With known bounds and optimized
  copies, T2 fell another 96 B and GPU P50 fell in both orders. Reference
  execution kept all 12 regions and GPU P50 rose to 13.90 / 13.63 µs.
  The input bounds here are exact. [Underestimation and changing suffix
  sizes](upload-budgets.md#scheduled-quotas) still constrain adoption.

The effect-only plan took 11.4 / 9.6 µs of CPU with GPU P50 of 7.74 / 7.06 µs.
Empty frames took 2.4 / 2.4 µs CPU versus 6.5 / 7.2 µs rebuilding.
Forced idle waits in the empty latency series have no corresponding
queue submission. Exclude them from rendered-frame comparisons.

## Matched history

Each revision uses its own recorder, shader and renderer. The
[builder](../../benchmarks/vrx/gpu/graph/integrated.sh) extracts
[7F.2](execution.md) at `74f110c`, [7H](compact-asteroids.md#graph-control-for-81)
at `92c15e2` and [7I](recording.md#execution-control-for-81) at `11be242`.
All use the same timing loop. The original matrix index became a byte
offset in 7H. The [shader hashes](../data/vrx-85/matrix/shaders.sha256)
distinguish the two indexed vertex shaders. The other three shaders
match. Keep explicit frames separate. There is no plan in that path.

The older APIs cannot express plan-owned storage. Compare the thirteen
common scenes on every revision in optimized mode and use the identical
current definition for the storage controls above. The three attachment
chains and three transient selections also run in reference mode.
Across the 472 timed windows the checker verifies every frame's work,
native regions and pass starts. Final images match the frozen hashes.
The historical producer checks the output of each live compute writer.

### Paired results

Mean completed FPS across orders for SDL / Vulkan. The shared and
independent four-view cases keep the same 1,024 inputs. The former
uses one compute writer instead of four.

| Scene | 7F.2 | 7H | 7I | Fresh | Plan |
|---|---:|---:|---:|---:|---:|
| 100k reads | 70 / 72 | 68 / 72 | 78 / 81 | 81 / 86 | 103 / 108 |
| 128 producers | 4,569 / 1,850 | 4,615 / 1,851 | 4,324 / 1,840 | 4,287 / 1,833 | 2,175 / 1,816 |
| 10k resident | 777 / 771 | 754 / 758 | 1,292 / 1,273 | 1,249 / 1,259 | 1,065 / 1,061 |
| 10k explicit | 2,832 / 2,780 | 2,598 / 2,559 | 3,560 / 3,602 | 3,532 / 3,597 | — |
| Four independent views | 5,095 / 5,211 | 5,146 / 5,201 | 7,590 / 7,671 | 7,061 / 7,584 | 8,876 / 8,923 |
| Two live | 5,637 / 5,730 | 5,713 / 5,828 | 8,961 / 9,003 | 8,794 / 8,852 | 9,723 / 9,574 |
| One live | 5,541 / 5,984 | 5,989 / 5,817 | 9,587 / 9,241 | 9,196 / 9,488 | 10,212 / 10,250 |
| Four shared views | 5,373 / 5,219 | 5,409 / 5,260 | 7,985 / 8,076 | 7,865 / 7,873 | 9,519 / 8,053 |

Over twelve graph scenes and both orders the median paired fresh FPS
ratios were 1.277 / 1.373 against 7F.2, 1.283 / 1.385 against 7H and
0.978 / 0.990 against 7I. Plan ratios were 1.379 / 1.297, 1.425 / 1.312
and 1.020 / 0.993 respectively. Against 7I, process CPU ratios were
1.022 / 1.011 fresh and 0.962 / 0.962 planned. Median GPU ratios
were within 0.2% of one. These medians weight each case equally.

For 100k reads of one producer, the [per-order results](../data/vrx-85/matrix/summary.csv)
show fresh recording ahead of 7I by 25% / 27% in the forward run and
behind by 11% / 8% in reverse. The 7I partition P50 shifted from
7.80 / 7.80 ms to 3.46 / 3.49 ms. The archive has no fault counts to
test [allocator sensitivity](graph.md#exact-access-reservation).
Plan reuse beat fresh recording in both orders. Partition P50 fell from
3.60 / 3.50 to 1.24 / 1.25 ms. Setup was under 10 µs on average.

With 128 distinct producers, CPU rose from 232 / 224 to 459 / 422 µs
per frame. Native device time near 530 µs hid most of the Vulkan loss. The one-draw
resident plan increased partition time from 178 / 175 to 318 / 319 µs
and CPU from 801 / 795 to 939 / 943 µs. Both regressions justify
keeping reuse opt-in. Preserve [exact transform checks](transforms.md#submission-cost)
when investigating selection overhead.

Culling three independent views left 65,664 B of entry uploads but
reduced generated records from 16,384 to 4,096 B. Sharing reduced
total uploads from 82,048 to 81,952 B with all four outputs live.
The shared Vulkan plan ranged from 6,684 to 9,422 FPS. It does not
establish a throughput improvement over independent writers.

### Compatible attachment chain

With three draws, merging cut the plan from three passes to one,
two loads to zero, three stores to one and 596 to 340 T2 bytes.
Transfers stayed at 272 B. Optimized GPU P50 fell from 9.31 / 12.67
to 5.90 / 7.46 µs. Paired FPS changes were −0.9% and +21.3% on SDL,
+12.8% and +30.6% on Vulkan. At 768 inputs and 61,472 B transferred,
the optimized changes narrowed to +2.3–6.1% and −1.1 to +4.9%.
Unbatched reference FPS moved by less than 2% either way. The
observable middle group kept all three passes. Leave [adjacency
scheduling](../../TODO.md#follow-up-from-822) separate.

## External comparisons

[Five-path protocol](../../benchmarks/external/README.md#integrated-controls) ·
[6K.4](backends.md) · [6L](placement.md) ·
[Shader hashes](../data/vrx-85/shaders.sha256)

The permanent groups use the unmodified `242a0e6` benchmark and renderer.
The graph group uses the extended benchmark on that same renderer.
Every trial starts a fresh process. Four-frame probes check native work
and placement and compare full images at frames one and four against
strict VRX SDL. Three slots, 800 × 600 offscreen, no presentation.
One cold and four warm frames precede 101 continuous and 101 drained
frames. The second round reverses order. Setup includes resource creation
and initial idle. Preparation builds the grid or updates and projects
Flecs. Renderer wall includes packing, recording, compilation, validation,
replay and submission. Drained latency starts after preparation. Window
CPU includes preparation and the final drain. Completed FPS uses intervals
between GPU completions including idle gaps. The summaries keep cold costs,
RSS, Vulkan allocations, binding counts and P50/P95/P99 by run.

### Permanent controls

Median of per-window completed FPS ratios for **explicit VRX**, SDL GPU /
native Vulkan. 8.3 is the last full five-path suite. The 8.4 changes are
covered by the [standard controls](#shared-checks). The earlier runs use
different builds and shader generations. They give historical context.

| Group | Windows | vs 8.3 | vs 7F.2 | vs 6K.4 |
|---|---:|---:|---:|---:|
| [Core](../data/vrx-85/core/summary.csv) · [samples](../data/vrx-85/core/samples.log.gz) | 142 | 0.997 / 0.997 | 0.954 / 0.948 | 0.989 / 0.977 |
| [Threads](../data/vrx-85/threads/summary.csv) · [samples](../data/vrx-85/threads/samples.log.gz) | 88 | 1.018 / 1.016 | 0.963 / 0.942 | 0.989 / 0.979 |
| [Scale](../data/vrx-85/scale/summary.csv) · [samples](../data/vrx-85/scale/samples.log.gz) | 114 | 1.010 / 1.018 | 0.970 / 0.933 | 1.014 / 1.005 |

Core FPS ratios against [6L](../data/vrx-6l/nvidia/core/) were 0.975 /
0.975. Against 7F.2, aggregate CPU rose 4.8% / 5.5% for explicit VRX.
Direct SDL, direct Vulkan and bgfx had FPS ratios of 0.998, 0.996 and
0.991. These explicit paths bypass plan binding, merging and pooling.
Keep the [selection and validation investigation](../../TODO.md#shared-inputs-after-813)
separate. No backend or T2 change follows from these historical ratios.

At 50k strict unique draws without simulation, moving from the coordinator
alone to four additional workers raised VRX from 97–99 / 138–140 FPS to
112 / 159–164 FPS. Aggregate CPU rose from 10.1–10.3 / 7.2–7.3 ms to
10.9–11.0 / 8.1–8.3 ms per frame. Sequential bgfx reached 149–150 FPS
inline, 120–122 with four encoders and 81–82 with three workers plus a
render thread. With competing simulation the five-thread VRX rates were
94–98 / 140–148 FPS, with tick P99 of 153–161 / 192–200 µs. A worker
budget can buy throughput at a CPU cost. Keep the inline controls.

The [resident sweep](backends.md#scaling) covers 1k through 1M.
At 1M the 400 × 250 grid repeats ten times. Native counts and unique
address checks cover hidden layers. All 1M cases move 80 MB per slot.
The table gives mean completed FPS over both orders.

| 1M inputs | Draws | VRX SDL / Vulkan | Direct SDL / Vulkan | Sequential bgfx |
|---|---:|---:|---:|---:|
| Repeated | 1 | 68.3 / 67.1 | 86.9 / 87.9 | 22.0, changed placement |
| Mixed | 200,001 | 14.3 / 22.0 | 20.3 / 38.8 | Over limit |
| Unique | 1,000,000 | 1.48 / 6.46 | 1.67 / 8.69 | Over limit |

bgfx also exceeded 65,535 draws at 100k unique. The 1M repeated run
used source flags 6 instead of 7. Exclude it from matched placement
claims. Region counts, bytes, draw percentiles, placement breakdowns
and median command sizes matched each historical row, including that
exception. Some scale runs overlapped CPU builds and software pilots.
Treat small CPU differences as noise.

On repeated geometry VRX spent 6.4–6.5 ms preparing and 4.3 ms packing,
against 2.2 ms device time. At 1M unique, replay P50 reached 591 / 70 ms
and compilation 34 / 35 ms against 21 / 19 ms device time. Drained P99
was 782 / 228 ms and peak Vulkan allocation 895 / 742 MB. The direct
SDL path also slowed. These controls do not isolate driver tracking.

### Same producers across recording paths

The [graph producer](../../benchmarks/external/graph.h) names geometry,
matrices, a borrowed color output and every selectable sampled texture.
It preserves the UI painter order. Compare explicit passes, fresh graphs
and reused plans with the same renderer build, producer, geometry residency,
shader and transfer placement. Each graph has one render group. There
is no cross-pass saving. The [probes](../data/vrx-85/graphs/samples.log.gz)
cover all three paths for 34 VRX cases, plus 11 sequential bgfx controls.
A fresh audit reserves the generation
that a retained plan uses for its revision. This lets the checker compare
the raw T2 digests of the two graph paths on both backends. Explicit
passes use a different begin command.

Strict cases supply one input per object and upload geometry. Automatic
grouping keeps those uploads. Ordinary resident VRX combines consecutive
runs before recording. Binned producers also reorder opaque inputs before
recording, including matrix scatter inside the renderer clock. The same
visible instances can cost very different numbers of packet validations.
Compare fixed asteroid bins separately. A wrapping consecutive run can
emit 1,001 draws where a full binning pass emits 1,000.

All 226 timing windows matched placement. Mean completed FPS from the
two orders, SDL / Vulkan. The bgfx resident producer already groups
opaque inputs. The last row uses its material-ordered variant. The
asteroid scene has 50k objects, all others 10k.

| Scene and producer | Explicit | Fresh | Plan | Sequential bgfx |
|---|---:|---:|---:|---:|
| Repeated, strict | 868 / 1,098 | 523 / 602 | 507 / 592 | 813 |
| Unique, strict | 549 / 691 | 391 / 458 | 382 / 442 | 722 |
| Materials, strict | 496 / 772 | 358 / 484 | 284 / 362 | 515 |
| Asteroids, strict | 143 / 181 | 95 / 110 | 91 / 105 | 142 |
| UI, strict | 543 / 660 | 394 / 441 | 381 / 440 | 470 |
| Repeated, resident | 7,835 / 7,688 | 7,404 / 7,702 | 7,599 / 7,734 | 8,001 |
| Unique, resident | 568 / 737 | 408 / 476 | 396 / 466 | 729 |
| UI, resident | 539 / 654 | 384 / 439 | 381 / 423 | 471 |
| Materials, resident | 2,285 / 2,487 | 845 / 886 | 532 / 544 | 4,254 |
| Materials, binned | 4,581 / 5,650 | 3,942 / 4,631 | 1,899 / 2,030 | 4,254 |
| Asteroids, resident | 538 / 566 | 512 / 503 | 492 / 498 | 533 |
| Asteroids, binned | 430 / 544 | 522 / 507 | 500 / 511 | 566 |

Across strict cases the median paired fresh / explicit FPS ratios were
0.709 / 0.627 on SDL / Vulkan, with aggregate CPU ratios 1.410 / 1.595.
Plan / fresh FPS was 0.970 / 0.965 at effectively unchanged GPU time.
Definition compilation took 8–135 µs once. This cost cannot explain
the sustained losses. For example, each strict unique draw used 80 B
T1 and about 68 B T2. On native Vulkan, explicit, fresh and plan recording
took 13.9, 20.9 and 20.9 ns per input. Compilation took 30.9, 96.5 and
101.6 ns per input. All three transferred 1.46 MB in three regions.
Drained P99 averaged 1.81, 2.49 and 2.59 ms.

**Binding 256 sampled textures is expensive even with binned input.**
Both resident material producers emitted 256 draws and transferred
800,000 B in one region. Binning cut T1 from 800,000 to 20,480 B
and reduced fresh compile P50 from 784 / 776 to 43 / 43 µs.
The plan still spent 313 / 314 µs compiling each binned frame against
1,472 / 1,474 µs for ordinary inputs. On SDL the cold binned plan
took 1.10–1.13 ms after setup. Warmed process CPU averaged 527 µs
against 254 µs fresh, with GPU P50 near 42 µs for both. Drained P99
averaged 565 versus 306 µs. The [binding loops](../../vendor/vrx/src/compiler/instantiate.c)
check earlier versions and scan declared reads. This comparison varies
packet count at a fixed 256 imports. It cannot attribute time to either
loop individually. Include these cases in the [binding follow-up](../../TODO.md#follow-up-from-813).

Automatic asteroid grouping still recorded 50k inputs and moved 4,066,000 B.
The plan reached 142 / 145 FPS with compile P50 above 4 ms. Fixed bins
recorded 1,000 inputs and moved 4 MB, with plan compilation at 146 / 135 µs.
Separating residency and producer work is essential when comparing rates.

The second binned SDL explicit asteroid run reached only 328 FPS versus
532 in the first. Flecs preparation P50 rose from 1.39 to 2.57 ms,
renderer wall from 491 to 521 µs, while GPU time stayed at 180 µs.
A [30-window repeat](../data/vrx-85/graph-repeat/summary.csv)
in both orders with the same binary reached 525 and 539 FPS with
1.40 and 1.36 ms preparation. Keep the original result. It cannot
establish a graph advantage. The material cost did repeat, with
313–314 µs to compile each binned frame with a plan against 43–45 µs fresh across
both backends. [Repeat samples](../data/vrx-85/graph-repeat/samples.log.gz)
preserve both orders. These measurements retain the native draw counter.
No T2 or backend choice depends on small timing differences.

## Shared checks

[Verification log](../data/vrx-85/checks.log) ·
[Renderer suites and slot counts](../data/vrx-85/gpu.log) ·
[Fresh audit](../data/vrx-85/graph/audit.csv) · [Plan audit](../data/vrx-85/graph/plan.csv) ·
[Output hashes](../data/vrx-85/graph/outputs.sha256) ·
[Chains](../data/vrx-85/graph/chains.csv) · [Chain hashes](../data/vrx-85/graph/chains.sha256)

The [build-count test](../../vendor/vrx/tests/reuse.c) kept one definition,
one dependency build and two schedules through nine compatible frames in
both modes, including growth to 10k draws, changing instances, shrinkage
and replacing the backing buffer. A new read across a copy failed while
mapped. The old plan still worked for its original reads. A new revision
added the dependency and ran the expanded list twice.

Both pass policies passed shader IDs, rejected corrupted commands,
preserved images and handled skipped presentation. Vulkan recovery
covered five swapchains and twelve present calls. All 144 RTX transient
rows matched the [8.3 capacity checks](../data/vrx-83/memory.csv).
The [8.3 mixed recording](../../TODO.md#follow-up-from-83) and
[8.4 small reservation](../../TODO.md#follow-up-from-84) questions
remain independent. The shared renderer and public contracts are unchanged.

The 52 fresh rows, 52 plan rows, 48 chain rows, shaders, command and
output hashes matched [8.4](../data/vrx-84/graph/). The
[RTX](../data/vrx-85/nvidia.log) and [Radeon](../data/vrx-85/radeon.log)
passed all eight placements in both modes. The integrated timing
comparisons ran on RTX only. All three examples rebuilt and ran
twelve frames per backend. The 75 Flecs cases passed. All nineteen
host suites also passed address and undefined behavior sanitizers.

The [first CPU run](../data/vrx-85/after.csv) and
[repeat](../data/vrx-85/repeat.csv) matched both 8.4 runs on all 32
work, transfer, storage and command rows. Median per-case CPU ratios
against the [8.4 repeat](../data/vrx-84/repeat.csv) were 0.994 and
1.004. Against the 22 shared [M1 cases](../data/vrx-baseline.csv) they
were 0.763 and 0.768. M1 excluded begin and replicated uploads.
The [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries)
differ. These short controls cannot resolve small differences.

The repeat recorded 100k unique draws in 1.522 ms and compiled them
in 2.943 ms. Each input used 80 B T1 and each emitted draw about
68 B T2. Peak working bytes were 31,200,268. The 100,001 requests
became one 8 MB transfer with no padding. For 100k identical inputs,
four-worker recording took 0.508 ms versus 1.632 ms inline, a 3.21×
ratio with one emitted draw. The [first GPU run](../data/vrx-85/after.log)
and [repeat](../data/vrx-85/repeat.log) matched all 480,000 pixels.
Each twelve-frame series moved 148 B in three regions per frame.
Device medians were 9.25 and 7.28 µs. Presentation waits affect
the host times.

## Reproduction

Linux 7.3.0-23-generic x86-64, Ryzen 7 7800X3D, RTX 5080 (620.73.04),
GCC 15.3.0, SDL 3.5.0 and Vulkan 1.4.357. Graph binaries use GNU C11,
`-O2 -Wall -Wextra -Werror -pthread` with assertions. External binaries
use `-O3 -DNDEBUG -DFLECS_NDEBUG -pthread` with assertions in the layer.
Use the [pinned dependencies](../../benchmarks/external/README.md#reproduction),
including Flecs `fa6554710` and bgfx `480b30456`. Run serially from the
repository root with full history. Use the NVIDIA ICD and X11. Keep
each output directory fresh.

```bash
set -euo pipefail
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
export FLECS_DIR=$(realpath "${FLECS_DIR:-../flecs}")
export BGFX_DIR=$(realpath "$BGFX_DIR")
mkdir "$out/base"
git archive 242a0e6 benchmarks support vendor/vrx | tar -xf - -C "$out/base"
(
    cd "$out/base"
    bash benchmarks/external/build.sh "$out/build" --vulkan --controls
    for group in core threads scale; do
        python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/build"
    done
)
bash benchmarks/external/build.sh "$out/comparison" --vulkan --controls
python3 -B benchmarks/external/integrated.py graphs "$out/graphs" "$out/comparison"
python3 -B benchmarks/external/integrated.py graph-repeat "$out/graph-repeat" "$out/comparison"
graph=benchmarks/vrx/gpu/graph
bash "$graph/integrated.sh" "$out/matrix"
python3 -B "$graph/integration.py" "$out/matrix" --run > "$out/matrix/summary.csv"
bash "$graph/current.sh" "$out/graph"
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
env -u SDL_VIDEO_DRIVER VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json \
    bash vendor/vrx/tests/run.sh --placement
bash examples/smoke.sh
for run in after repeat; do
    bash benchmarks/run.sh --gpu > "$out/$run.out"
    awk -F, 'NF==43' "$out/$run.out" > "$out/$run.csv"
    grep -E '^(frame|images|timestamp_device|gpu_frame)=' "$out/$run.out" > "$out/$run.log"
    test "$(wc -l < "$out/$run.csv")" = 33
done
```

Replay archived samples without a GPU from this checkout.

```bash
set -euo pipefail
saved=docs/data/vrx-85
for group in core threads scale graphs graph-repeat; do
    python3 -B benchmarks/external/integrated.py "$group" "$saved/$group" |
        cmp - <(gzip -cdf "$saved/$group"/summary.csv*)
done
python3 -B benchmarks/vrx/gpu/graph/integration.py "$saved/matrix" |
    cmp - <(gzip -cdf "$saved/matrix"/summary.csv*)
python3 -B benchmarks/vrx/gpu/graph/test_check.py
python3 -B benchmarks/external/test_samples.py
```
