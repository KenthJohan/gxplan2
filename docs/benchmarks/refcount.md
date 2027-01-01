# 8D.4 Share atomic reference counting

[CPU ownership contract](../../vendor/vrx/README.md#cpu-revision-ownership) · [8C inventory](../vrx-storage.md#other-storage-and-ownership) · [8D.3 control](payloads.md) · [Evidence](../data/vrx-8d/refcount/)

## Lifetime checks

The [counter](../../vendor/vrx/src/core/refcount.h) shares the relaxed
compare-exchange loop and the acquire-release decrement. A caller must
already hold a reference. Publication makes the contents visible to a
reader. Incrementing the count only extends their lifetime. The owner
that observes the decrement from one to zero destroys the object.
Only the [element writer](../../vendor/vrx/src/rendering/recording/elements.c)
tests whether a page can be updated in place, using an acquire load.

The [portable test](../../vendor/vrx/tests/refcount.c) reaches the last
representable count and checks rejection without a write. A saturated
plan returns an empty selection and reports `plan reference limit`.
An incomplete nested declaration fails after copying the work, choices
and name. A saturated second page rejects an edit and restores the
first page's count. Cancelling a subsequent edit frees its private page
and directory while leaving the source unchanged.

Two readers keep the old revision across removal of a slot. The third
holds the replacement. They share one unchanged page across the two
directories and three selections across two root choices on one plan.
Three threads start releasing at a barrier. A linker probe counts
exactly one free of each directory, each of the three pages and the plan.
The [plan tests](../../vendor/vrx/tests/plans.c) separately replace a plan
with two selections still live. The [three-slot image tests](elements.md#correctness-and-lifetime)
cover the gap between releasing CPU descriptions and retiring GPU work.

## Allocation and retention

The [owner probe](../../benchmarks/vrx/cpu/refcount.c) uses the
[linked allocation tracker](../../benchmarks/vrx/gpu/graph/space.h)
on one thread. Each row counts new nonempty requests since the previous
row and all requested bytes still live, counting shared pages once.
The numbers exclude stack, allocator overhead and native GPU resources.
The [8C](../data/vrx-8d/refcount/owners-8c.log),
[8D.3](../data/vrx-8d/refcount/owners-base.log) and
[working tree](../data/vrx-8d/refcount/owners-live.log) results matched
byte for byte.

| Stage | Allocations | Held bytes |
|---|---:|---:|
| Compile a plan with two choices | 50 | 3,440 |
| Publish 100,000 occupied slots | 1,564 | 4,842,504 |
| Retain two readers and select both choices | 0 | 4,842,504 |
| Copy the directory | 1 | 4,867,528 |
| Change one material, publish and drop the old owner | 1 | 4,870,608 |
| Drop the first older reader | 0 | 4,870,608 |
| Drop the second older reader | 0 | 4,842,504 |
| Release the current revision and plan | 0 | 0 |

The extra 28,104 B consists of a 25,024 B directory and a 3,080 B
page. Only the last older reader releases that storage. Editing more
pages or retaining more revisions changes the peak.

All 42 [array](../data/vrx-8d/refcount/live-arrays.csv) and
24 [join](../data/vrx-8d/refcount/live-joins.csv) rows matched 8D.3.
The one-copy plan made six allocations cold, zero warm and one on
growth to 128 versions. Returning to two versions used 632 B of the
15,624 B join. The optimized plan's measured arrays used 368 B after
returning to two draws from 10k and retained 1,368,040 B.
Worker recording remained allocation-free. All 76
[memory rows](../data/vrx-8d/refcount/memory.csv) matched
[8D.2](../data/vrx-8d/joins/memory.csv) and all 60 common rows matched
[8D.3](../data/vrx-8d/payloads/memory.csv). All 14 current plan binding
intervals allocated zero bytes.

## Paired recording

The [unchanged control](../data/vrx-8d/refcount/control/) used 8D.3
at `b99f946`. The [paired runner](../../benchmarks/external/paired_graphs.py)
runs the two builds back to back with the order reversed on the second
pass. Both use the [8D.3 workloads](payloads.md#paired-recording) with
temporal selection disabled. Each window has one cold frame, four warm-ups,
101 continuous frames for completion rate and process CPU including drain,
then 101 individually drained frames for latency. The explicit path and
fresh recording bypass plan acquisition. These runs measure overall frame
cost. They do not isolate contention between readers.

For each path the table gives the median of 34
[working tree](../data/vrx-8d/refcount/after/) to
[8D.3](../data/vrx-8d/refcount/before/) ratios. Higher completed FPS
and lower times are better. Variation is the median absolute difference
between the two runs of the unchanged build relative to the first.

| Backend and path | FPS | Process CPU | P50 | P95 | P99 | Compile P50 | GPU P50 |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDL explicit | 0.999 | 1.003 | 0.998 | 1.007 | 1.015 | 1.002 | 0.999 |
| SDL fresh | 1.004 | 0.997 | 0.996 | 1.006 | 1.015 | 0.998 | 1.000 |
| SDL plan | 1.005 | 0.994 | 0.997 | 0.985 | 0.972 | 0.999 | 0.999 |
| Vulkan explicit | 1.003 | 0.995 | 0.996 | 0.994 | 0.961 | 1.001 | 1.000 |
| Vulkan fresh | 0.998 | 1.001 | 1.002 | 0.984 | 0.990 | 1.001 | 1.000 |
| Vulkan plan | 0.998 | 1.002 | 1.000 | 1.020 | 1.015 | 0.999 | 1.000 |
| All 204 pairs | 1.001 | 0.998 | 0.998 | 0.999 | 0.992 | 1.000 | 1.000 |
| Absolute variation | 1.49% | 1.54% | 1.27% | 5.00% | 9.04% | 0.96% | 0.31% |
| Working tree relative to [8C](../data/vrx-8c/graphs/) | 1.000 | 0.999 | 1.004 | 1.016 | 1.059 | 1.003 | 0.999 |

Across all pairs, FPS rose 0.09% and process CPU fell 0.17%.
Cold latency fell 0.54% against 3.97% unchanged variation. All 95,372
physical and verification records per run matched 8C after allowing
for the 96 B reduction in compiler peak on the 136 graph windows.
This includes 22 sequential bgfx controls outside the timing ratios.
The historical 8C latency P99 comparison rose 5.89%, within the
variation between current unchanged runs.

We repeated [19 cases](../data/vrx-8d/refcount/recheck.txt) where both
orders were worse than all four unchanged readings for FPS, process CPU,
latency P50, P95 or P99 or, on graph paths, compile P50. In
[four more orders](../data/vrx-8d/refcount/recheck/) the 76 pairs gave
median ratios of 1.000 FPS, 1.001 CPU and 1.001 / 1.011 / 0.989 latency.
We selected [11 cases](../data/vrx-8d/refcount/focus.txt) with a flagged
metric slower in at least five of six pairs or a median outside the
unchanged range. We also included metrics slower in all six.
The [next 44 pairs](../data/vrx-8d/refcount/focus/) gave ratios of
0.999 FPS, 1.001 CPU and 0.999 / 0.987 / 0.989 latency. These subsets
deliberately select earlier losses.

Two [explicit SDL cases](../data/vrx-8d/refcount/affinity.txt) had
a metric slower in at least eight of ten pairs and a median change
larger than the typical absolute change between successive unchanged
readings in the same order. Neither acquires a plan. We repeated them
on CPUs 4 and 5 in four alternating orders with
[identical binaries](../data/vrx-8d/refcount/same-1/) and then
[both builds](../data/vrx-8d/refcount/fixed-1/). The materials loss
reversed. Binned asteroid latency P95 rose 1.05% against 6.27%
variation, but FPS fell in three of four pairs. We repeated
[both builds](../data/vrx-8d/refcount/fixed-2/) and then the
[unchanged binary](../data/vrx-8d/refcount/same-2/).

Across all eight fixed pairs per case, matched materials FPS rose 0.17%
and process CPU fell 0.19% against 0.70% variation for each. Binned
asteroids gained 0.09% FPS against 0.53% variation. Latency P95 fell
0.19% against 4.44% variation. The earlier losses did not persist.

## Decision

Keep the shared operations. The three owners preserved their storage
and release policies without adding allocations. The paired comparisons
found no repeatable regression beyond control variation. The short
timing windows cover one RTX system with unlocked clocks. They cannot
rule out small costs on other workloads or devices.

Defer [scoped allocation and in-place heaps](../../TODO.md#8d5-and-8d6-conditional-container-experiments).
The allocation counts alone do not attribute significant frame time to
inherited fragments, roots or copied declarations. The [earlier scratch
study](graph.md#scratch-ownership) used whole versions without terminal
roots. A new measurement isolating those costs could justify a scoped
allocator. The ready queue and lifetime sweep have distinct ordering
rules and already reuse storage. The temporal fixture still compares
only two requests. No additional production heap was needed.

## Shared checks

[Verification record](../data/vrx-8d/refcount/checks.log) · [RTX](../data/vrx-8d/refcount/gpu.log) · [Radeon offscreen](../data/vrx-8d/refcount/offscreen-radv.log) · [RTX placement](../data/vrx-8d/refcount/placement-nvidia.log) · [Radeon placement](../data/vrx-8d/refcount/placement-radv.log)

The [graph audit](../data/vrx-8d/refcount/graph/) matched the
[8D.3 audit](../data/vrx-8d/payloads/graph/) on 52 fresh, 52 plan and
48 chain rows. Against [8C](../data/vrx-8c/graph/), only compiler peaks
and retained join capacities changed, by the [payload savings](payloads.md#layout-and-retry)
at the active and peak declaration counts. All 263 output, 60 chain
and four shader hashes matched. The runner compared decompressed T2,
generated tables and decoded references with [7H.4](../data/vrx-7h4/graph/).

Both backends preserved corruption diagnostics, images, buffer contents
and retirement. Both devices passed all eight placement policies and
reproduced the retained-view differences of 0, 40 and 176 pixels. The
RTX passed Vulkan lifetime and recovery and all three examples on both
backends. Flecs verified 524 results in 75 configurations.

All 32 cases in both [standard runs](../data/vrx-8d/refcount/standard/)
matched the [8C repeat](../data/vrx-8c/standard/repeat.csv) in physical
work, transfers, peak and command sizes. The median CPU ratios against
8D.3 were 1.000 and 1.017. The two unchanged runs varied by 1.15%
in median absolute terms. Against 8C the ratios were 0.985 and 0.991.
Against [M1](early.md#1-establish-correctness-and-performance-baselines)
they were 0.729 and 0.756 over the 22 shared cases. M1 excluded begin
and replicated uploads. See the [timing boundaries](../benchmarks.md#sources-and-measurement-boundaries).

On [CPUs 4–7](../data/vrx-8d/refcount/cpu-fixed.csv.gz) eight alternating
pairs per case gave a median CPU change of −0.73% across 256 pairs.
Eight identical-binary pairs per case bracketing the comparison varied
by 1.53%. No case was slower in more than six of eight pairs. All 1,024
rows matched physical work and sizes. The standard runner records
explicit frames, so these checks measure effects outside plan reuse.

At 100k unique optimized inputs the two working tree runs
recorded in 13.89 and 15.37 ns per input and compiled in 29.40 and
29.65 ns per input. T1 used 80 B per input and T2 about 68 B per emitted
draw. Peak working storage was 31,200,268 B. All 8 MB transferred were
useful and 100,001 requests became one copy. Four workers recorded
identical inputs 3.25× and 3.00× faster than one. Each demo matched
480,000 pixels. Each timestamped frame transferred 148 B in three
regions. The twelve-frame GPU medians of 7.872 and 7.376 µs compare
with 7.312 and 7.472 µs unchanged and 10.048 µs in M1. These samples
are too short to establish a GPU speedup.

## Reproduction

Linux 7.3.0-23-generic on Ryzen 7 7800X3D, GCC 15.3.0, SDL 3.5.0,
Vulkan 1.4.357, RTX 5080 driver 620.73.04 on X11. The integrated
Radeon with RADV 26.2.4 supplied a second offscreen check. Use the
[pinned external dependencies](../../benchmarks/external/README.md#reproduction).
Run from the repository root in the working tree following `b99f946`.

Follow [8D.2 reproduction](joins.md#reproduction) with `git archive b99f946`
for the predecessor. Use a fresh directory, run through the paired
comparison, then use the fixed CPU loop and the reuse memory check.
The [fixed CPU table](../data/vrx-8d/refcount/cpu-fixed.csv.gz) combines
the 32 CSVs in filename order with the stem in the first column.
Keep the current graph audit and array and join probes for both builds.
For reuse we ran the working tree and compared the saved allocation
rows from 8D.2 and 8D.3. To verify the stored summaries without a GPU,
use the offline replay in the same instructions with the root set to
`docs/data/vrx-8d/refcount`.

Use the case lists from this run with the same binaries.

```bash
data=docs/data/vrx-8d/refcount
for panel in recheck focus; do
    python3 -B benchmarks/external/paired_graphs.py "$out/$panel" "$out/base" "$out/live" \
        --recheck "$data/$panel.txt"
done
for panel in same-1 fixed-1 fixed-2 same-2; do
    target=base
    if [[ $panel == fixed-* ]]; then target=live; fi
    taskset -c 4,5 python3 -B benchmarks/external/paired_graphs.py "$out/$panel" \
        "$out/base" "$out/$target" --recheck "$data/affinity.txt"
done
```

Run the owner probe with the same source trees and 8C.

```bash
set -euo pipefail
mkdir "$out/8c"
git archive 24470ed vendor/vrx | tar -xf - -C "$out/8c"
for rev in 8c base live; do
    root=$PWD
    if [[ $rev == base ]]; then root=$out/source; fi
    if [[ $rev == 8c ]]; then root=$out/8c; fi
    lib=$root/vendor/vrx
    cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -I"$lib/include" -I"$lib/tests/support" \
        benchmarks/vrx/cpu/refcount.c "$lib"/src/{*.c,recording/*.c,graph/*.c,compiler/*.c,resources/*.c,backend/*.c} \
        -Wl,--wrap={malloc,calloc,realloc,free} $(pkg-config --cflags sdl3) -o "$out/owners-$rev"
    "$out/owners-$rev" > "$out/owners-$rev.log"
    cmp "$out/owners-8c.log" "$out/owners-$rev.log"
done
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash examples/smoke.sh
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
unset SDL_VIDEO_DRIVER
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json
bash vendor/vrx/tests/run.sh --placement
bash vendor/vrx/tests/run.sh --offscreen
```
