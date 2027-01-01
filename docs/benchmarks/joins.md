# 8D.2 Unify graph join layout calculations

[8C layout inventory](../vrx-storage.md#joined-recordings) · [Storage contract](../../vendor/vrx/README.md#performance-boundaries) · [Raw samples](../data/vrx-8d/joins/)

## Layout and retry

The old byte totals and pointer walks described the same columns twice.
Neither accounted for alignment padding if a column's type changed.
The [layout helper](../../vendor/vrx/src/core/layout.h) checks padding,
multiplication and addition, returning each offset as it advances the
active byte count. Both [join paths](../../vendor/vrx/src/rendering/recording/declarations.c)
finish this calculation before reserving storage. Each new high water
mark costs one resize. Each join clears only the active prefix and
builds views from the current base.

The fresh name index and plan scratch occupy the same pointer slot in
the header. Only a fresh join indexes names. Plans use the definition's
indices and reuse scratch for alias sorting and then operand resolution.
Device and render inputs still have separate columns. The order and
byte counts on x86-64 match [8D.1](arrays.md).

The [portable tests](../../vendor/vrx/tests/arrays.c) checked empty
layouts, invalid alignment, exact fit at `SIZE_MAX` and overflow in
padding, products and sums. Two workers joined 65,536 render declarations
and rejected 65,537 before growth. This exercises the join alone.
For a synthetic maximum plan we intercepted the request for 65,536
groups, `UINT32_MAX` versions and `UINT32_MAX` operands before allocation.
The portable fixture also ran with 32-bit `size_t`. It rejected the
same layout before calling the allocator. GCC needed `-malign-double`
to meet the existing T1 and compiler reference size assertions on i386.
This additional check exposed a warning on the conditional input
offset. The final join lays out the last column with zero elements
when the schedule has no transients. Only x86-64 ran the GPU suites.

Both compile modes rejected failed join growth with the existing
diagnostic and preserved the mapping, producer prefix and previous
block. A forced move on retry passed independent T2 validation on both
paths. An empty join then cleared the header and left the marked suffix
intact. The [transient tests](../../vendor/vrx/tests/transients.c) checked
input offsets and predecessor sharing after both scratch uses, including
fully culled work.

## Allocation and scratch

The [untimed probe](../../benchmarks/vrx/cpu/joins.c) counts linked
`malloc`, `calloc` and `realloc` calls from backend begin through compile
with SDL doubles. It measures worker recording, `vrx_recording_join_inputs` and
`vrx_instantiate` separately. Plan setup, frame initialization, submission
validation, cancellation, driver allocations and allocator overhead are
outside the interval. No transient resources participate in this probe.

One observable 16-byte copy stays live across 2, 2, 128, 128, 2 and
128 versions. Descending source offsets force sorting to use its merge
buffer. Occupancy runs to the end of the last access or shared scratch.
Capacity counts the recording's join block alone. All
[24 observations](../data/vrx-8d/joins/allocations.csv) matched the
predecessor exactly. Both modes gave the same results.

| Path | Total calls cold / warm / first peak | Join calls cold / warm / first peak | Occupied B at 2 / 128 | Retained B back at 2 |
|---|---:|---:|---:|---:|
| Fresh | 17 / 11 / 12 | 1 / 0 / 1 | 864 / 16,992 | 16,992 |
| Plan | 6 / 0 / 1 | 1 / 0 / 1 | 728 / 15,720 | 15,720 |

Neither path allocated during recording or grew the block on returning
to the peak. Plan binding allocated nothing. Two operands required 144 B
at two versions. At 128 versions two index arrays required 1,024 B.
The larger requirement determined the exact bound in each case.
The [42 array observations](../data/vrx-8d/arrays/allocations.csv)
also reproduced byte for byte, including 10k mixed draws.

The [separate memory audit](../data/vrx-8d/joins/memory.csv) matched
all 76 rows between builds. Fresh and plan rows also matched
[8B](../data/vrx-8b/binding/memory.csv). Seven plan cases on each
backend requested zero heap bytes during binding, including 100k reads,
128 producers and both compact scene sizes and roots. The probe counts
setup separately and [checks captured images](../../benchmarks/vrx/gpu/graph/paired.py).
The fresh frame interval covers logical expansion and scheduling.
Peak temporary storage there reached 13,795,012 B at 100k reads.

## Paired recording

The [unchanged control](../data/vrx-8d/joins/control/) repeated the
8D.1 recording matrix. The [paired runner](../../benchmarks/external/paired_graphs.py)
then ran each case first on 8D.1 and immediately on 8D.2. The second
order reversed both the cases and the builds. All runs used the same
producers, with temporal scheduling disabled. No allocation probes or
competing benchmark jobs ran in the timing windows.

Each process ran a cold frame, four warm-ups, 101 continuous frames
and 101 individually drained frames. FPS counts completed work.
Process CPU includes preparation and drain. Latencies use individually
completed frames. Compile and GPU medians use the continuous window.
Image and command checks ran separately. Each full run covers 204 VRX
windows and 22 sequential bgfx controls.

We compare each metric by workload and order. Variation is the median
absolute fractional difference between paired and initial unchanged
windows. For each workload we check whether both candidate runs fell
below all unchanged FPS values or exceeded all unchanged CPU or latency
values. We apply the same check to compile P50 on both graph paths.

The [first comparison](../data/vrx-8d/joins/first/) preceded the
zero-count change. It gave median ratios of 1.001 FPS, 0.999 CPU and
0.999 / 0.998 / 0.995 latency against the paired predecessor.
[21 cases](../data/vrx-8d/joins/first/flags.txt) crossed the range of
four unchanged readings. The final comparison uses all six unchanged
readings per case. We also recheck earlier flags if the same metric
slows in both final pairs.

### Final comparison

Each path gives the median of 34 [candidate](../data/vrx-8d/joins/after/)
to [predecessor](../data/vrx-8d/joins/before/) ratios. Higher FPS and
lower times are better. P50, P95 and P99 measure latency.

| Backend and path | FPS | Process CPU | P50 | P95 | P99 | Compile P50 | GPU P50 |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDL explicit | 1.005 | 0.995 | 0.992 | 0.960 | 0.979 | 0.997 | 1.000 |
| SDL fresh | 1.003 | 0.999 | 1.001 | 0.999 | 1.002 | 1.002 | 1.000 |
| SDL plan | 1.007 | 0.993 | 1.001 | 1.005 | 1.019 | 0.997 | 1.000 |
| Vulkan explicit | 1.003 | 0.998 | 1.000 | 1.005 | 0.982 | 1.001 | 1.001 |
| Vulkan fresh | 0.999 | 1.001 | 0.997 | 1.000 | 0.999 | 1.001 | 1.000 |
| Vulkan plan | 1.004 | 0.999 | 0.995 | 1.025 | 1.030 | 0.996 | 1.001 |
| All 204 | 1.003 | 0.997 | 0.999 | 1.000 | 1.002 | 0.999 | 1.000 |

Median FPS rose 0.33% and process CPU fell 0.31% against 1.54% and
1.51% variation. P50, P95 and P99 changed by −0.11%, +0.004% and
+0.22% against 0.99%, 3.74% and 8.33% variation. Cold latency was
0.999× with 3.60% variation. Against [8C](../data/vrx-8c/graphs/) the
FPS, CPU and latency ratios were 1.001, 1.000 and 0.997 / 0.998 / 0.997.
All 95,372 physical work, image, device, label and hash records per
full run matched 8C. Placement, transfers, draws, T1, T2 and peak bytes
also matched.

Fifteen cases crossed the unchanged range. Four more carried over
from the first comparison. For these [19 cases](../data/vrx-8d/joins/recheck.txt)
the [next four orders](../data/vrx-8d/joins/recheck/) gave 76 pairs
with median FPS, CPU and latency ratios of 1.000, 1.000 and
1.002 / 1.009 / 1.012. Six cases still had a slower metric in at least
five of six pairs or a median outside the unchanged range. Five used
the explicit path, which skips the join. We included all 17 Vulkan plan
cases in the [next set](../data/vrx-8d/joins/focus.txt) because the
2.53% P95 increase exceeded the 2.27% variation for that path.

Across these [88 additional pairs](../data/vrx-8d/joins/focus/) FPS
and CPU both rounded to 1.000×. For the 68 Vulkan plan pairs P95 fell
0.46% and P99 fell 1.91%. Both fell in each of the four orders.
For Vulkan automatic UI plans, the one graph case from the six above,
P95 rose 0.35% over ten pairs against 4.78% median absolute variation
between successive unchanged runs in the same order. P99 fell 0.12%.

Only [SDL explicit automatic materials](../data/vrx-8d/joins/affinity.txt)
still had a median outside the unchanged range. P50 rose in all ten
pairs, by 0.95% against 0.77% variation. On CPUs 4 and 5, we bracketed
[four pairs](../data/vrx-8d/joins/fixed-1/) and an
[independent repeat](../data/vrx-8d/joins/fixed-2/) with identical
8D.1 binaries [before](../data/vrx-8d/joins/same-1/) and
[after](../data/vrx-8d/joins/same-2/). P50 rose in five of eight pairs,
by 0.20% against 0.67% median absolute variation between identical
builds. All eight lost FPS and used more CPU, by 0.31% and 0.33% in
the median against 1.34% and 1.33% variation.

## Decision

Keep the checked layouts. Occupied and retained bytes and allocation
counts matched the predecessor. No regression beyond control variation
repeated across checks. The extra runs cannot explain the earlier
differences. Timing covers one RTX system with unlocked clocks and short
windows that limit tail comparisons. These results establish no speedup.

## Shared checks

[Verification record](../data/vrx-8d/joins/checks.log) · [RTX suite](../data/vrx-8d/joins/gpu.log) · [Radeon offscreen](../data/vrx-8d/joins/offscreen-radv.log) · [RTX placement](../data/vrx-8d/joins/placement-nvidia.log) · [Radeon placement](../data/vrx-8d/joins/placement-radv.log)

The [graph audit](../data/vrx-8d/joins/graph/) matched the unchanged
control, [8D.1](../data/vrx-8d/arrays/graph/) and [8C](../data/vrx-8c/graph/)
on 52 fresh, 52 plan and 48 chain rows, 263 output hashes, 60 chain
hashes and all four shaders. Both paths and backends matched within
each mode. [Commands, tables and decoded references](../data/vrx-7h4/graph/),
[copy and compute traces](../data/vrx-7i/graph/) and the
[integration trace](../data/vrx-811/graph/) retain their original bytes.
In the plan sequence the small frame after 100k reads retained
25,601,320 B of graph storage and 3,200,012 B of spans while compiler
occupancy fell from 43,202,520 to 2,952 B. This graph total includes
worker logs, physical declarations, operations and frozen draws.

All 144 transient rows, retained view differences and temporal traces
matched across adapters. Both passed eight Vulkan placements in both
compile modes. RTX also passed window and lifetime recovery checks.
All three examples ran for twelve frames on both backends. Flecs
verified 524 results in 75 configurations.

The [standard runs](../data/vrx-8d/joins/standard/) matched the
[8C repeat](../data/vrx-8c/standard/repeat.csv) across 32 cases in work,
storage, command sizes and transfers. Each row uses the median CPU
trial of five after one warm-up, or 101 trials for two-input scenes.
The `first-` samples preserve the build before the zero-count change.
The final median per-case CPU ratios against the corresponding unchanged
runs were 1.028 and 1.006, with 3.32% median absolute variation between
the unchanged runs. Against 8C they were 1.009 and 0.983.
For 22 shared [M1 cases](early.md#1-establish-correctness-and-performance-baselines)
they were 0.761 and 0.725. M1 excluded begin, replicated uploads and
had no graph path. See the [timing boundaries](../benchmarks.md#sources-and-measurement-boundaries).

[Four alternating CPU runs](../data/vrx-8d/joins/cpu/) gave 128 pairs
with a median increase of 0.21% against 2.31% variation. The twelve
cases above both initial controls in both runs rose 0.05% on repeat.
Optimized four-worker transparent and painter scenes took longer in
all four repeats. With [CPUs 4–7](../data/vrx-8d/joins/cpu-fixed.csv.gz)
the increases were 2.99% and 1.23% against 5.35% and 2.26% variation
in eight identical-binary pairs. All 32 cases together rose 0.14%
against 1.90% variation. Some individual differences only appeared
with fixed placement. Optimized sorted inputs rose 2.66% in the median
pair there, but alternated between faster and slower in the four
unrestricted repeats. These CPU workloads use explicit recording.

At 100k optimized unique draws the two runs used 15.40 and 14.05 ns to
record and 30.89 and 30.42 ns to compile each input. T1 was 80 B per
input and T2 was 68 B per emitted draw. Peak working storage was
31,200,268 B and 100,001 requests became one 8 MB copy with all bytes
useful. Four workers recorded identical inputs 3.31× and 3.00× faster
than one. Each demo matched 480,000 pixels. Each timestamped frame
transferred 148 B in three regions. The twelve-frame GPU medians were
7.824 and 8.144 µs against 8.672 and 8.464 unchanged, 8.192 and 8.768
in 8C and 10.048 in M1. These short runs do not establish GPU speedups.

## Reproduction

Linux 7.3.0-23-generic, Ryzen 7 7800X3D, GCC 15.3.0, SDL 3.5.0,
Vulkan 1.4.357, RTX 5080 driver 620.73.04 on X11. Radeon integrated
graphics with RADV 26.2.4 supplied the second offscreen check.
Use the [pinned dependencies](../../benchmarks/external/README.md#reproduction)
with absolute paths and the [8C settings](temporal.md#reproduction).
External comparisons use `-O3 -DNDEBUG -DFLECS_NDEBUG`. Standard CPU
and allocation checks use `-O2` with assertions. Start at the repository
root at `ed0a0e5` for the candidate and its private linker hooks. The
baseline uses the renderer from `88127d0`.

```bash
set -euo pipefail
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
export FLECS_DIR=${FLECS_DIR:-$(realpath ../flecs)}
mkdir "$out/source"
git archive 88127d0 | tar -xf - -C "$out/source"
for rev in base live; do
    root=$PWD
    if [[ $rev == base ]]; then root=$out/source; fi
    (
        cd "$root"
        bake rebuild -r
        bash benchmarks/external/build.sh "$out/$rev" --vulkan --controls
        bash benchmarks/run.sh --gpu > "$out/$rev-standard.log"
        bash benchmarks/run.sh --gpu > "$out/$rev-repeat.log"
        bash benchmarks/vrx/gpu/graph/current.sh "$out/graph-$rev"
    )
    lib=$root/vendor/vrx
    for workload in joins arrays; do
        extra=()
        if [[ $workload == joins ]]; then extra=(-Wl,--wrap={vrx_graph_join,vrx_instantiate}); fi
        cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread \
            -I"$lib/include" -I"$lib/tests/support" -I"$lib/src" \
            benchmarks/vrx/cpu/"$workload".c "$lib/tests/support/test_gpu.c" \
            "$lib"/src/{*.c,recording/*.c,graph/*.c,compiler/*.c,resources/*.c,backend/*.c,backend/sdlgpu/*.c} \
            -Wl,--wrap={malloc,calloc,realloc} "${extra[@]}" $(pkg-config --cflags --libs sdl3) -o "$out/$rev-$workload"
        "$out/$rev-$workload" > "$out/$rev-$workload.csv"
    done
done
cmp "$out/base-joins.csv" "$out/live-joins.csv"
cmp "$out/base-arrays.csv" "$out/live-arrays.csv"
diff -qr "$out/graph-base" "$out/graph-live"
python3 -B benchmarks/external/integrated.py graphs "$out/control" "$out/base"
python3 -B benchmarks/external/paired_graphs.py "$out/paired" "$out/base" "$out/live"
data=docs/data/vrx-8d/joins
for panel in recheck focus; do
    python3 -B benchmarks/external/paired_graphs.py "$out/$panel" "$out/base" "$out/live" --recheck "$data/$panel.txt"
done
for block in same-1 fixed-1 fixed-2 same-2; do
    target=$out/live
    if [[ $block == same-* ]]; then target=$out/base; fi
    taskset -c 4,5 python3 -B benchmarks/external/paired_graphs.py "$out/$block" "$out/base" "$target" \
        --recheck "$data/affinity.txt"
done
mkdir "$out/cpu"
for round in 1 2 3 4; do
    order=(base live)
    if ((round % 2 == 0)); then order=(live base); fi
    for rev in "${order[@]}"; do
        (
            if [[ $rev == base ]]; then cd "$out/source"; fi
            bash benchmarks/run.sh > "$out/cpu/$round-$rev.csv"
        )
    done
done
```

For the fixed CPU repeats, reuse the standard binaries across processes.
The saved table combines all rows with the filename stem in `file`.

```bash
mkdir "$out/cpu-fixed"
for rev in base live; do
    (
        if [[ $rev == base ]]; then cd "$out/source"; fi
        cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -Ivendor/vrx/tests/support \
            benchmarks/vrx/cpu/vrx_baseline.c vendor/vrx/tests/support/test_gpu.c \
            vendor/vrx/src/{*.c,recording/*.c,resources/*.c,graph/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c} \
            $(pkg-config --cflags --libs sdl3) -o "$out/cpu-$rev"
    )
done
for block in same-1 fixed-1 fixed-2 same-2; do
    for round in 1 2 3 4; do
        order=(before after)
        if ((round % 2 == 0)); then order=(after before); fi
        for side in "${order[@]}"; do
            rev=base
            if [[ $block == fixed-* && $side == after ]]; then rev=live; fi
            taskset -c 4-7 "$out/cpu-$rev" > "$out/cpu-fixed/$block-$round-$side.csv"
        done
    done
done
```

Use the [reuse audit](../../benchmarks/vrx/gpu/graph/README.md#plan-reuse)
separately. It needs the repository history for its older controls and
a Bake Flecs build. The optional 32-bit check requires GCC multilib.

```bash
set -euo pipefail
graph=benchmarks/vrx/gpu/graph
bake rebuild benchmarks/flecs
(
    export GIT_DIR="$(git rev-parse --absolute-git-dir)"
    cd "$out/source"
    bash "$graph/paired.sh" "$out/memory-base" reuse
)
bash "$graph/paired.sh" "$out/memory-live" reuse
for rev in base live; do
    python3 -B "$graph/paired.py" "$out/memory-$rev" --reuse --memory
done
cmp "$out/memory-base/memory.csv" "$out/memory-live/memory.csv"
lib=vendor/vrx
cc -std=gnu11 -m32 -malign-double -Wall -Wextra -Werror -O2 -pthread \
    -I"$lib/include" -I"$lib/tests/support" \
    "$lib"/tests/{portable,arrays,support/schedule}.c \
    "$lib"/src/{*.c,recording/*.c,graph/*.c,compiler/*.c,resources/*.c,backend/*.c} \
    -Wl,--wrap={vrx_schedule_graph,realloc} -o "$out/portable32"
"$out/portable32"
```

Recompute each saved summary from its own samples without a GPU.

```bash
PYTHONPATH=benchmarks/external python3 -B - <<'PY'
import gzip
from pathlib import Path
from integrated import report
from paired_graphs import trials

root = Path("docs/data/vrx-8d/joins")
for raw in root.rglob("samples.log.gz"):
    directory = raw.parent
    panel = directory.parent.name
    cases = root / ("affinity.txt" if panel.startswith(("fixed-", "same-")) else panel + ".txt")
    summary = next(directory.glob("summary.csv*"))
    saved = summary.read_bytes()
    if summary.suffix == ".gz":
        saved = gzip.decompress(saved)
    runs = trials(cases if cases.exists() else None)
    assert saved == report("graphs", gzip.decompress(raw.read_bytes()), runs)
PY
```
