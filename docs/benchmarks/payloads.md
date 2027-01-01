# 8D.3 Evaluate one payload per joined operation

[Decision](#decision) · [8C inventory](../vrx-storage.md#joined-recordings) · [8D.2 control](joins.md) · [Join contract](../../vendor/vrx/README.md#performance-boundaries) · [Raw evidence](../data/vrx-8d/payloads/)

## Layout and retry

Both paths in `ed0a0e5` reserved a render input and a device input for
every work index. Only one could be used. The [union](../../vendor/vrx/src/rendering/recording/declarations.h)
uses the declaration's existing kind. The [join](../../vendor/vrx/src/rendering/recording/declarations.c)
checks IDs and kinds before linking a draw, marking a group ordered or
accepting dispatch dimensions. The compiler checks device operands even
for dead groups. [Lowering](../../vendor/vrx/src/rendering/compiler/lower.c) reads
the payload by declaration index and copies the active member's data
into the frozen schedule in execution order. Submission still validates
T2 independently.

The two paths retain their existing logical declarations, indices and
scratch. In particular a fresh dispatch still has its logical command
before device validation fills the scheduled bindings.

```text
Fresh   header | work names | version names | work | payloads | versions
               | array pointers | passes | edges | roots | accesses | dispatches
Plan    header | payloads | versions | array pointers | scratch
               | transient inputs if needed
```

On x86-64 each 8-byte-aligned payload uses 160 B. The old columns took
160 + 88 B per declaration. The header shrank from 112 to 104 B.
The saving for a join with G declarations is **8 + 88 × G bytes**.
Only the largest occupied join determines retained capacity. Worker
arenas, the plan revision, live operations and GPU allocations have
separate lifetimes.

The [portable fixture](../../vendor/vrx/tests/arrays.c) puts the render
before the copy in the fresh join and after it in the plan. Another
worker contributes the draw. Both modes reject failed growth, preserve
the sealed upload prefix, rebuild the views after forced relocation and
validate the same execution order. On the reused block a draw naming a
copy and a plan dispatch naming a render each fail twice while sealed.
Both errors identify the offending work ID and leave the upload mapped.
The empty frame clears only its active prefix.
On i386 with GCC `-malign-double` the shorter header requires
four bytes of padding. The first test assumed there was none. The test
now obtains the aligned offset independently of the layout helper.
The [original size assertions](joins.md#layout-and-retry) still apply.

## Allocation and retention

The [one-copy probe](../data/vrx-8d/payloads/allocations.csv) matched
the [8D.2 counts](../data/vrx-8d/joins/allocations.csv) across 24 rows.
Both modes saved 96 B on every join. Frame begin through compile counts
linked heap calls with SDL doubles. See the [measurement boundary](joins.md#allocation-and-scratch).

| Path | Calls cold / warm / first peak | Occupied B at 2 versions | Retained B after 128 versions |
|---|---:|---:|---:|
| Fresh | 17 / 11 / 12 | 768 | 16,896 |
| Plan | 6 / 0 / 1 | 632 | 15,624 |

Both paths grew the join block once on the cold frame and once at
the new peak. Recording and plan binding allocated nothing. The
[42 array rows](../data/vrx-8d/payloads/arrays.csv) reproduced the
[8D.1 counts and capacities](../data/vrx-8d/arrays/allocations.csv).
Graph compiler peaks dropped by 96 B at both zero and 10k draws.
Explicit peaks stayed unchanged. The separate [binding audit](../data/vrx-8d/payloads/memory.csv)
reproduced [all 148 rows from 8B](../data/vrx-8b/binding/memory.csv),
including every one of the 60 shared rows with [8D.2](../data/vrx-8d/joins/memory.csv).
The 14 current plan binding intervals requested zero heap bytes.
The [binding diagnostics](../data/vrx-8d/payloads/binding/) checked
the five permission and slot variants and the 100k read controls.
Both backends reported 254 pairs for 128 producers and no range
resolutions for the current 10k resident case.

## Group count and traversal

The [group sweep](../../benchmarks/vrx/gpu/graph/payloads.c) partitions
one 16 KiB resident copy into 1, 32, 256 and then 1 logical copy.
The device-only plan also reaches 2,048. Work IDs restore contiguous
order after a fixed permutation. Two encoders record on the calling thread.
Every nonempty live transfer becomes one physical copy. Each scene
starts without copies. The device-only scene therefore starts empty.
The others add one clear, one render with 32 array draws, or the same
32 draws and transfers with all work culled. The draw sequence runs
backwards across the encoders. A plan compiles once per window outside
timing. Every fresh frame rebuilds the graph.

The traversal probe walks the real declarations and reads the selected
draw count or copy length through a volatile pointer. Each of 101 samples
times about 65,536 visits with the thread CPU clock. The checksum includes
culled declarations. This measures repeated reads of warm columns.
It excludes clearing, device checks, sorting and scheduling. Empty graphs
have no per-group result.

Each timing window follows a checked frame, the walk and 16 warm-ups.
Measure wall and process CPU across 101 continuous frames including
the final drain. Use compiler elapsed counters from those same frames.
For P50, P95 and P99 use another 101 individually completed frames
and nearest ranks. Empty and culled frames finish without submitting.
Report their CPU cost separately and omit FPS. Verify copied bytes, image
pixels and command checksums outside timing.

The [raw sweep](../data/vrx-8d/payloads/groups/) covers 82 combinations
of backend, path, scene and step. Each has two alternating pairs with
the same 8D.2 executable and six alternating pairs across builds.
That gives 1,312 windows with 132,512 samples per series. The
[checker](../../benchmarks/vrx/gpu/graph/payloads.py) found the expected
saving on every occupied join and every compiler peak. It also checked
retention independently over the full sequence in each process.

| Work | Fresh B before → after | Plan B before → after | Saved B |
|---|---:|---:|---:|
| Empty | 112 → 104 | 112 → 104 | 8 |
| One copy | 880 → 784 | 728 → 632 | 96 |
| 32 copies | 16,256 → 13,432 | 8,416 → 5,592 | 2,824 |
| 256 copies | 127,360 → 104,824 | 63,968 → 41,432 | 22,536 |
| 256 copies and one render, 0 or 32 draws | 127,992 → 105,368 | 64,440 → 41,816 | 22,624 |
| All 257 groups culled | 127,976 → 105,352 | 64,440 → 41,816 | 22,624 |
| 2,048 copies | — | 508,384 → 328,152 | 180,232 |

Returning from 256 copies to one occupied the original one-copy size.
Capacity stayed at the 256-copy size on both paths. The subsequent
clear raised the high water mark at 257 groups. Neither draws nor
culling changed that capacity.

The device stride increased from 88 to 160 B. At 32 copies the median
walk fell from 0.420 to 0.381 ns per group fresh and from 0.421 to
0.360 ns with a plan. At 256 copies it rose from 0.501 to 0.531 ns
fresh and 0.524 to 0.560 ns with a plan. At 2,048 both measured
0.811 ns. These are medians of the twelve window medians per build
at each count. They do not measure random access or a cold cache.

Across 348 live pairs the median change was −0.35% FPS, −0.04%
process CPU and −0.11% / −0.97% / +0.26% latency P50 / P95 / P99.
The corresponding absolute changes between identical binaries were
3.05%, 2.13% and 3.25% / 5.03% / 9.91%. Empty and culled process
CPU changed by +1.25% and −0.19% in 24 and 120 pairs respectively.

### Sensitivity to CPU and allocation

The initial medians hide a Vulkan plan cost at 256 copies plus one
render. All six clear pairs lost FPS and all six culled pairs spent more
CPU. Partition P50 rose 22% and 26% respectively while the isolated
walk got faster. Partition includes binding checks and lowering.
A slower read loop alone cannot explain these observations.

We repeated the complete sweep on [CPUs 4–7](../data/vrx-8d/payloads/groups-fixed/)
and again on those CPUs with [32 KiB mmap and 64 MiB trim thresholds](../data/vrx-8d/payloads/groups-mmap/).
The last two sweeps used [the original settings](../data/vrx-8d/payloads/groups-repeat/)
and then [disabled glibc's thread cache](../data/vrx-8d/payloads/groups-cache/).
Each column gives the median paired change with the same setting on
both sides. A threshold controls allocator policy without guaranteeing
an address or alignment.

| Metric | Original | CPUs 4–7 | CPUs 4–7 and thresholds | Original repeat | Cache off |
|---|---:|---:|---:|---:|---:|
| All live FPS | −0.35% | +0.08% | −0.72% | −0.13% | +0.69% |
| All live process CPU | −0.04% | −0.18% | +0.53% | −0.03% | −0.30% |
| Vulkan plan 257 groups, clear FPS | −11.21% | +3.74% | −1.08% | −1.07% | −0.27% |
| Vulkan plan 257 groups, 32 draws FPS | −7.19% | +2.77% | −5.37% | +1.14% | +0.58% |
| Vulkan plan 257 groups, culled CPU | +20.39% | −2.98% | −0.32% | −0.53% | +2.17% |
| SDL plan 2,048 copies FPS | −2.29% | +0.72% | −2.13% | −0.61% | −0.04% |
| Vulkan plan 2,048 copies FPS | +0.97% | +0.66% | −3.83% | +0.78% | −0.52% |
| Vulkan fresh empty CPU | +14.56% | +17.07% | +18.24% | −0.32% | −1.58% |

On the default repeat the Vulkan clear's partition P50 still rose
2.30% against 0.82% unchanged variation. FPS varied by 5.26%.
At 2,048 copies SDL lost FPS in all six original pairs and four of
six on repeat. The two default runs varied by 1.65% and 6.61%
between identical binaries. Under fixed allocator thresholds all
six pairs on each backend lost FPS. The device-heavy case is a real
tradeoff for a 35.5% reduction in retained join bytes.

The empty Vulkan case has no payload to traverse. Its process CPU
rose from 621 to 720 ns per frame initially. On the default repeat
the predecessor also took 731 ns against 729 ns for the union.
Partition P50 on the predecessor changed from 90 to 201 ns across
the two runs. Disabling the thread cache raised both costs to
767 and 755 ns. These runs cannot attribute the difference to
allocator reuse.

## Paired recording

The [8D.2 protocol](joins.md#paired-recording) compares each build on the
same workloads in both orders. The [initial unchanged run](../data/vrx-8d/payloads/control/)
uses the 8D.2 renderer for both orders. Each comparison window uses
one cold frame, four warm-ups, 101 continuous frames and 101 individually
drained frames. FPS comes from GPU completion intervals, process CPU
includes preparation and drain, and latency percentiles come from
the individually completed frames. These workloads use at most one
render group. Temporal selection stays disabled.

Each row gives the median of 34 [union](../data/vrx-8d/payloads/after/)
to [8D.2](../data/vrx-8d/payloads/before/) ratios. Higher FPS and lower
times are better. The explicit path bypasses the join.

| Backend and path | FPS | Process CPU | P50 | P95 | P99 | Compile P50 | GPU P50 |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDL explicit | 1.002 | 0.998 | 1.002 | 1.004 | 0.985 | 1.000 | 1.000 |
| SDL fresh | 0.998 | 1.003 | 1.003 | 0.995 | 0.978 | 0.998 | 1.000 |
| SDL plan | 0.998 | 1.002 | 1.002 | 0.998 | 0.993 | 1.001 | 1.000 |
| Vulkan explicit | 1.000 | 1.000 | 1.006 | 1.010 | 1.018 | 1.001 | 0.999 |
| Vulkan fresh | 0.999 | 1.002 | 0.999 | 0.986 | 0.985 | 1.003 | 1.001 |
| Vulkan plan | 0.999 | 1.001 | 1.003 | 1.018 | 1.019 | 1.003 | 1.000 |
| All 204 pairs | 0.999 | 1.001 | 1.002 | 1.000 | 0.996 | 1.002 | 1.000 |
| Absolute variation between unchanged runs | 1.65% | 1.63% | 1.03% | 3.73% | 6.82% | 1.15% | 0.37% |
| Union relative to [8C](../data/vrx-8c/graphs/) | 1.001 | 0.999 | 1.000 | 0.994 | 0.977 | 1.002 | 0.999 |

The cold latency ratio was 1.006 against 3.09% unchanged variation.
All 95,372 physical and verification records matched 8C per run,
including the 22 sequential bgfx controls, after accounting for a
96 B reduction in compiler peak in each of the 136 graph windows.

We flagged [32 cases](../data/vrx-8d/payloads/recheck.txt) where both
orders were worse than all four unchanged readings on FPS, process CPU,
latency P50, P95 or P99 or, for graphs, compile P50. In
[four more orders](../data/vrx-8d/payloads/recheck/) the median ratios
across 128 pairs were 0.994 FPS, 1.006 CPU and 1.001 / 1.006 / 0.993
latency. We repeated [13 cases](../data/vrx-8d/payloads/focus.txt) with
a flagged metric slower in at least five of six pairs or a median
outside the unchanged range. We also included metrics slower in all six.
These [52 pairs](../data/vrx-8d/payloads/focus/) gave ratios of 0.993
FPS, 1.007 CPU and 1.002 / 1.001 / 0.989 latency. These subsets select
earlier losses. Keep them separate from the full matrix.

Five cases had a metric slower in at least eight of the ten pairs
and a median change exceeding the typical difference between successive
unchanged runs in the same order. For example, matched Vulkan asteroid
plan compile P50 rose in all ten pairs, by 0.91% or 35 µs against
0.33% variation. On SDL fresh binned asteroids, latency P50 rose
4.33% against 3.36% variation. Submit P50 rose 24 µs and compile P50
rose 8 µs. The timing windows for these stages and for completed
latency differ. Their changes cannot be added to attribute the loss.

On CPUs 4 and 5 we ran [these cases](../data/vrx-8d/payloads/affinity.txt)
in four alternating orders with [identical binaries](../data/vrx-8d/payloads/same-1/)
and then [both builds](../data/vrx-8d/payloads/fixed-1/). Each cell gives
the median paired change followed by the median absolute variation
between identical binaries.

| Backend and workload | FPS | Process CPU | Latency P50 | Compile P50 |
|---|---:|---:|---:|---:|
| Vulkan plan, automatic unique | +0.14 / 1.46% | −0.17 / 1.52% | −0.06 / 0.27% | −0.17 / 0.17% |
| Vulkan fresh, resident materials | +0.20 / 0.88% | −0.07 / 0.86% | +0.09 / 1.30% | +0.28 / 0.18% |
| Vulkan plan, matched asteroids | +0.52 / 0.67% | −0.48 / 0.65% | −0.06 / 0.32% | +0.66 / 0.41% |
| SDL fresh, binned asteroids | +0.52 / 0.42% | −0.70 / 0.40% | +2.07 / 2.36% | −0.13 / 1.26% |
| Vulkan fresh, automatic asteroids | −0.42 / 0.80% | +0.44 / 0.79% | +0.85 / 1.06% | +1.30 / 0.70% |

SDL binned latency P50 rose in all 14 pairs, including the four within
the fixed CPU comparison where both tails fell. Vulkan automatic
asteroids took 51 µs longer to compile in the fixed comparison and
lost FPS in all four pairs. The change in completed rate was smaller
than the control variation. The fixed comparison has only four pairs
per case and cannot rule out small losses.

## Decision

Keep the union for both paths. It removes the unused column for
every declaration without new allocations or a second index.
The 256-copy plan retained 35.2% less join storage and the fresh
graph retained 17.7% less. The saving persists on every smaller frame
using that recording. The same change saves just 96 B with one group.
There is no general speedup. The median FPS loss across the 204
recording pairs was 0.11% against 1.65% unchanged variation.
Process CPU rose 0.15% against 1.63% variation.

The retained savings justify the extra warm traversal cost and the
small frame costs in the repeat sweeps on this system. The largest
initial losses did not repeat at the same magnitude. Keep the
[device-heavy and asteroid cases](../../TODO.md#follow-up-from-8d3)
as controls. Reconsider the layout if losses in completed frames
persist across allocation settings and CPU placements at representative
group counts. The measurements cover one RTX system and short windows.

## Shared checks

[Verification record](../data/vrx-8d/payloads/checks.log) · [RTX](../data/vrx-8d/payloads/gpu.log) · [Radeon offscreen](../data/vrx-8d/payloads/offscreen-radv.log) · [RTX placement](../data/vrx-8d/payloads/placement-nvidia.log) · [Radeon placement](../data/vrx-8d/payloads/placement-radv.log)

The [graph audit](../data/vrx-8d/payloads/graph/) reproduced the
[8D.2](../data/vrx-8d/joins/graph/) and [8C](../data/vrx-8c/graph/)
results in both modes on both backends. All 52 fresh, 52 plan and
48 chain rows matched apart from the predicted storage changes.
The 263 output, 60 chain and four shader hashes matched. The comparison
also checked the decompressed [T2, generated tables and decoded references](../data/vrx-7h4/graph/).
The 129-group case with 128 dispatches saved 11,360 B even after
the following frame returned to one render group.

Both adapters passed all eight placement policies and agreed on 144
transient rows, retained views and temporal traces. RTX passed presentation
and lifetime recovery. All three examples ran for twelve frames on both
backends. Flecs verified 524 results in 75 configurations. The migrated
[asteroid probe](../../benchmarks/vrx/gpu/asteroids/controls.c) matched
the [seven paused image pairs](../data/vrx-7h4/asteroids/paused.csv)
through population and window changes.

The [standard runs](../data/vrx-8d/payloads/standard/) matched the
[8C repeat](../data/vrx-8c/standard/repeat.csv) in work, transfers,
command sizes and peak storage across all 32 cases. The median ratios
of candidate CPU to the corresponding 8D.2 runs were 1.023 and 1.003,
with 2.11% median absolute variation between the unchanged runs. Against
8C they were 0.986 and 0.996. On the 22 shared [M1](early.md#1-establish-correctness-and-performance-baselines)
cases they were 0.762 and 0.720. These are explicit frames. M1 omitted
begin and replicated uploads. See [timing boundaries](../benchmarks.md#sources-and-measurement-boundaries).

On [CPUs 4–7](../data/vrx-8d/payloads/cpu-fixed.csv.gz), eight alternating
pairs per case gave a median CPU change of +0.46% across 256 pairs.
Eight identical-binary pairs per case bracketing the comparison varied
by 2.57%. No case was slower in all eight comparisons. All 1,024 rows
matched work, transfers, peak and command sizes.

At 100k unique optimized inputs the two runs used 15.06 and 13.97 ns
to record and 30.18 and 30.25 ns to compile each input. T1 used 80 B
per input, T2 about 68 B per emitted draw. Peak working storage was
31,200,268 B. All 8 MB were useful and 100,001 requests became one copy.
Four workers recorded identical inputs 3.30× and 3.02× faster than one.
Each demo matched 480,000 pixels. Each timestamped frame transferred
148 B in three regions. The twelve-frame GPU medians of 8.752 and
9.008 µs compare with 8.992 and 8.544 µs unchanged and 10.048 µs in M1.
These short samples cannot establish a GPU speedup.

## Reproduction

Linux 7.3.0-23-generic on Ryzen 7 7800X3D, GCC 15.3.0, SDL 3.5.0,
Vulkan 1.4.357, RTX 5080 driver 620.73.04 on X11. Radeon integrated
graphics with RADV provided the second offscreen check. Timings cover
one RTX system with unlocked clocks. Use the [pinned dependencies](../../benchmarks/external/README.md#reproduction)
and [8C settings](temporal.md#reproduction). Start at the repository root.
Use the working tree following `ed0a0e5` for the union.

Run the [payload sweep](../../benchmarks/vrx/gpu/graph/README.md#joined-payloads)
and the [8D.2 reproduction](joins.md#reproduction) in separate directories.
For the latter use `git archive ed0a0e5`, run through the paired comparison
and skip the earlier follow-up panels. Use the following checks instead
of comparing the allocation and graph tables byte for byte.

- Compare the allocation counts, array capacities, scratch and commands
  directly. Subtract 96 B from the predecessor's one-group occupied
  and retained join sizes and graph compiler peaks.
- Compare all non-CSV graph files directly. The compiler peak falls by
  8 + 88 × (live + removed) bytes for graph rows and stays fixed on explicit
  frames. Use the declaration count at the highest join size for retained
  differences, including later explicit frames.
- Use the [binding controls](../../benchmarks/vrx/gpu/graph/README.md#binding-controls)
  for variant builds, memory and diagnostics and
  [asteroids/run.sh](../../benchmarks/vrx/gpu/asteroids/run.sh) for the windows.

With the same external builds and the saved case lists, run the two
follow-up comparisons. For the group sweeps keep the original binaries.
Each invocation of the runner starts fresh processes for all windows.
Use the same temporary parent directory for both builds.

```bash
set -euo pipefail
data=docs/data/vrx-8d/payloads
for panel in recheck focus; do
    python3 -B benchmarks/external/paired_graphs.py "$out/$panel" "$out/base" "$out/live" --recheck "$data/$panel.txt"
done
for panel in same-1 fixed-1; do
    target=base
    if [[ $panel == fixed-1 ]]; then target=live; fi
    taskset -c 4,5 python3 -B benchmarks/external/paired_graphs.py "$out/$panel" "$out/base" "$out/$target" \
        --recheck "$data/affinity.txt"
done
for panel in groups-fixed groups-mmap groups-repeat groups-cache; do
    mkdir "$out/$panel"
    cp "$out"/groups/{before,after} "$out/$panel/"
    (
        affinity=()
        if [[ $panel == groups-fixed || $panel == groups-mmap ]]; then
            affinity=(taskset -c 4-7)
        fi
        if [[ $panel == groups-mmap ]]; then
            export MALLOC_MMAP_THRESHOLD_=32768 MALLOC_TRIM_THRESHOLD_=67108864
        elif [[ $panel == groups-cache ]]; then
            export GLIBC_TUNABLES=glibc.malloc.tcache_count=0
        fi
        "${affinity[@]}" python3 -B benchmarks/vrx/gpu/graph/payloads.py "$out/$panel" --run > "$out/$panel/summary.csv"
    )
done
```

Use the fixed CPU loop and the offline external replay in
[8D.2](joins.md#reproduction), changing the replay root to
`docs/data/vrx-8d/payloads`. For each group directory, run the
[offline sweep check](../../benchmarks/vrx/gpu/graph/README.md#joined-payloads).
