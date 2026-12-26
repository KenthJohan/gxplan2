# 8D.1 Share checked array growth and reservation

[8C inventory](../vrx-storage.md#array-reservations) · [Storage contract](../../vendor/vrx/README.md#performance-boundaries) · [Samples](../data/vrx-8d/arrays/)

## Failure and retry

The old schedule formed `phases + 1` in 32 bits. At `UINT32_MAX` it
requested zero bytes before any size check. Some doubling sites checked
only the product after computing the new count. The private
[header](../../vendor/vrx/src/core/array.h) checks addition, capacity
width, doubling and byte size before resizing. A zero request reuses
storage. Only a successful resize can change capacity. Callers keep
typed pointers, counts, diagnostics and destruction. The six
[specialized resizes](../vrx-storage.md#specialized-resizes) stay local.

[Portable tests](../../vendor/vrx/tests/arrays.c) exercise the arithmetic
limits directly, including a synthetic maximum group count. With the
original source the allocator saw a zero-byte request. The first
implementation rejected it but still published the requested phase
count. Gather now publishes the pass and phase declarations only
after reserving the offsets. A failed
17th arc preserves both adjacency heads and the prefix through retry
and a second doubling. A failed transient binding expansion preserves
the previous bindings because retirement now follows reservation.
Failing the model array after reserving selections, draws and an instance
table leaves the earlier capacities available. Both modes restore the
producer prefix, reject more recording and pass independent command
validation on retry.

## Allocation and reuse

The [untimed probe](../../benchmarks/vrx/cpu/arrays.c) alternates indexed
and array draws in one strict group. It counts calls to `malloc`,
`calloc` and `realloc` in linked code from backend begin through compile.
A resize counts once regardless of relocation. The separate worker
interval includes declarations and the instance upload. Plan construction,
frame initialization, validation, cancellation, driver memory and allocator
overhead are outside the counts. SDL doubles supply the device.

Occupied bytes count live elements in the eight reusable arrays for
phases, offsets, batches, copies, selections, draws, matrices and operations.
Retained bytes count their capacities at the same point after compilation.
Temporary graph analysis contributes to call counts. The broader compiler
peak follows the [renderer counters](../../vendor/vrx/README.md#measurements).

All [42 observations](../data/vrx-8d/arrays/allocations.csv) matched
byte for byte between builds. No worker allocated. The seven frames
use 2, 2, 10,000, 10,000, 2, 0 and 10,000 draws. Cold and warm refer to
the first two frames. Returning to the peak took no further resizes.
Fresh graph analysis still needed 12 allocations per warm frame.

| Path and mode | Calls cold / warm / first peak | Occupied B at peak / back at two | Retained B after peak |
|---|---:|---:|---:|
| Explicit optimized | 11 / 0 / 26 | 280,044 / 100 | 487,948 |
| Fresh optimized | 29 / 12 / 40 | 1,160,136 / 368 | 1,368,040 |
| Plan optimized | 17 / 0 / 28 | 1,160,136 / 368 | 1,368,040 |
| Explicit reference | 11 / 0 / 28 | 440,044 / 132 | 749,836 |
| Fresh reference | 29 / 12 / 42 | 1,320,136 / 400 | 1,629,928 |
| Plan reference | 17 / 0 / 30 | 1,320,136 / 400 | 1,629,928 |

## Paired recording

The [disabled controls](temporal.md#recording-paths) use explicit passes,
fresh graphs and reused plans with the same producers. Each run includes
sequential bgfx as an independent control. The [initial control](../data/vrx-8d/arrays/control/)
and the [paired control](../data/vrx-8d/arrays/before/) use `8a4d526`,
whose renderer is identical to `24470ed`. The [candidate](../data/vrx-8d/arrays/after/)
includes the array changes. The first order runs the control immediately
before each candidate. The second reverses both workload and build order.

Each timing process runs one cold frame, four warm-ups, 101 continuous
frames and 101 individually drained frames. FPS measures completed work.
Process CPU includes preparation and drain. Latency percentiles use
individually completed frames. Audits run separately. No allocation
probe or temporal selection runs in these windows.

The [first comparison](../data/vrx-8d/arrays/first/) preceded the
change to publish the phase count on success. Its 204 VRX pairs had
median FPS, CPU and P99 ratios of 1.002, 0.998 and 1.005. For each
workload we compared both candidate windows with all four unchanged
windows. We selected [23 cases](../data/vrx-8d/arrays/recheck.txt)
where both FPS readings fell below the control range or both CPU, P95
or P99 readings exceeded it. The [four extra orders](../data/vrx-8d/arrays/recheck/)
repeated those cases on the same binaries.

The extra orders gave median FPS, CPU, P95 and P99 ratios of 0.999,
1.001, 1.013 and 1.022. Only SDL explicit binned materials stayed
outside the repeat control range in all four orders. It gave 4337–4409
against 4514–4576 FPS, within the earlier unchanged range of 4302–4628.
We carried this and the four other workloads with a consistent slowdown
in any flagged metric into the final recheck.

### Final comparison

Each build had 226 windows, including 22 bgfx controls. Compared with
[8C](../data/vrx-8c/graphs/), each full run matched 95,372 records
comprising case and device labels, image checks, work counts, command
digests and sizes. Placement, copies and transfer bytes also matched.
The table gives median candidate / paired control ratios across 34 VRX
windows per row. Higher FPS and lower costs are better.

| Backend and path | FPS | Process CPU | P50 | P95 | P99 | Compile P50 | GPU P50 |
|---|---:|---:|---:|---:|---:|---:|---:|
| SDL explicit | 0.993 | 1.006 | 0.999 | 1.001 | 0.978 | 1.005 | 0.999 |
| SDL fresh | 0.991 | 1.009 | 1.003 | 1.002 | 1.019 | 1.002 | 1.001 |
| SDL plan | 0.997 | 1.003 | 1.000 | 1.005 | 1.017 | 1.000 | 1.000 |
| Vulkan explicit | 1.002 | 0.997 | 0.998 | 0.984 | 0.988 | 1.001 | 1.000 |
| Vulkan fresh | 1.000 | 1.001 | 1.002 | 1.008 | 1.040 | 0.999 | 1.001 |
| Vulkan plan | 1.000 | 1.000 | 1.000 | 0.996 | 0.984 | 1.004 | 1.000 |
| All 204 | 0.998 | 1.002 | 1.000 | 1.002 | 1.012 | 1.002 | 1.000 |

Median absolute changes between the initial and final unchanged builds
were 1.5% for both FPS and CPU, 1.0% for P50, 4.5% for P95 and 10.0%
for P99. Each path's median shift stayed within that path's measured
variation. Cold latency was 0.999× with 3.5% control variation. Against
8C the final FPS, CPU, P50, P95 and P99 ratios were 0.996, 1.004, 1.000,
1.014 and 1.032.

We compared both final windows per workload with all six unchanged
windows from the full runs, adding P50 to the earlier screen. Eleven
cases crossed the control range. With the five carried forward this gave
[16 cases](../data/vrx-8d/arrays/final-recheck.txt) for
[four more orders](../data/vrx-8d/arrays/final-recheck/).
These 64 pairs gave 0.996 FPS, 1.003 CPU and 1.002 / 0.985 / 1.007
latency ratios. Each flagged metric reversed at least once. Two medians
across the six candidate windows still exceeded all unchanged controls.
SDL repeated resident plans reached 280 µs P99 and Vulkan binned
asteroid plans reached 875 µs P95. The latter also had higher P99 in
six of six pairs. For [eight workloads](../data/vrx-8d/arrays/focus.txt)
with a flagged slowdown in at least five pairs, we ran another
[four orders](../data/vrx-8d/arrays/focus-1/) and an
[independent repeat](../data/vrx-8d/arrays/focus-2/).

Those 64 additional pairs gave 0.992 FPS, 1.007 CPU and 1.000 / 1.007 /
1.024 latency ratios. All flagged medians fell inside their control
ranges, with substantial noise. Across all 14 pairs SDL resident plan
P99 rose 16% against 27% median absolute variation between successive
unchanged runs in the same order. SDL explicit binned materials lost
FPS in 12 pairs, with a median loss of 0.9% against 1.9% variation.
Two Vulkan results warranted a separate check. Binned asteroid plans
had higher compile P50 in 13 pairs (+5.6% against 3.8% variation).
Automatic materials with a fresh graph had higher P99 in 11 pairs
(+9.3% against 4.9% variation).

For [these two cases](../data/vrx-8d/arrays/affinity.txt) we restricted
each process to CPUs 4 and 5, on different physical cores. We bracketed
the [first block](../data/vrx-8d/arrays/fixed-1/) and
[repeat](../data/vrx-8d/arrays/fixed-2/) with identical-binary controls
[before](../data/vrx-8d/arrays/same-1/) and
[after](../data/vrx-8d/arrays/same-2/). Each case had eight candidate
pairs and eight unchanged pairs. Asteroid compile P50 fell 0.44% against
1.83% median absolute control variation. Materials P99 fell 4.66% against
10.94% variation. FPS and process CPU changed by at most 0.33% for both
cases. Materials GPU P50 rose 7.0% in the median pair, higher in five of
eight pairs. The candidate median of 77.2 µs was close to the 77.3 and
77.4 µs for identical binaries. The paired control measured 72.2 µs.

## Decision

Keep the shared checks and existing capacity policies. We found no
repeatable regression beyond control variation. The two largest remaining
timing concerns reversed with matched CPU placement. This check cannot
identify the cause of the earlier differences. The short 101-frame
windows and unlocked clocks limit tail comparisons. Timing covers one
RTX machine. The change fixes failed reservations without adding
allocations or reducing retained storage after a peak.

## Shared checks

[Verification record](../data/vrx-8d/arrays/checks.log) · [RTX suite](../data/vrx-8d/arrays/gpu.log) · [Radeon offscreen](../data/vrx-8d/arrays/offscreen-radv.log) · [RTX placement](../data/vrx-8d/arrays/placement-nvidia.log) · [Radeon placement](../data/vrx-8d/arrays/placement-radv.log)

The [graph audit](../data/vrx-8d/arrays/graph/) matched the unchanged
control and [8C](../data/vrx-8c/graph/) across 52 fresh, 52 plan and 48
chain rows and every output, shader and chain hash. The identical
commands, tables and references remain in [7H.4](../data/vrx-7h4/graph/),
copy and compute traces in [7I](../data/vrx-7i/graph/) and integration
in [8.1.1](../data/vrx-811/graph/). Both adapters matched on all 144
transient rows, retained views and temporal traces. Both passed eight
Vulkan placements in both modes. RTX also passed window and recovery
checks. All three examples ran 12 frames on both backends. Flecs
verified 524 results across 75 configurations.

The [standard samples](../data/vrx-8d/arrays/standard/) use one warm-up
and the median of five CPU samples, or 101 for two-input scenes.
All 32 workloads matched the
[8C repeat](../data/vrx-8c/standard/repeat.csv) in work, storage, commands
and transfers. The two unchanged runs gave median per-case CPU ratios
of 0.985 and 0.995 against 8C. The final runs (`-live`) gave 0.985 and
0.982 against 8C and 1.001 and 0.983 against the corresponding unchanged
runs. For the 22 shared [Milestone 1 cases](early.md#1-establish-correctness-and-performance-baselines)
they gave 0.736 and 0.733. M1 excluded begin, replicated uploads and had
no graphs. See [measurement boundaries](../benchmarks.md#sources-and-measurement-boundaries).
The `-first` samples preserve the intermediate build.

At 100k optimized unique draws the final runs took 13.88 and 13.84 ns
to record and 30.38 and 30.02 ns to compile each input. Each emitted
one draw with 80 B T1 and 68 B T2. Peak storage was 31,200,268 B.
All 8 MB transferred were useful and 100,001 requests became one copy.
Four workers recorded identical inputs 3.06× and 3.12× faster than one.
Each demo matched 480,000 pixels. Each timestamped frame moved 148 B in
three regions. Twelve-frame GPU medians were 8.784 and 8.688 µs against
8.928 and 8.144 unchanged, 8.192 and 8.768 in 8C and 10.048 in M1.

## Reproduction

Linux 7.3.0-23-generic, Ryzen 7 7800X3D, GCC 15.3.0, SDL 3.5.0,
Vulkan 1.4.357, RTX 5080 with driver 620.73.04 on X11. Additional
offscreen checks used integrated Radeon graphics with RADV 26.2.4.
Clocks were unrestricted. Only the final two-case check restricted CPU
affinity. Use absolute paths for the
[pinned dependencies](../../benchmarks/external/README.md#reproduction)
and [8C settings](temporal.md#reproduction). External controls use
`-O3 -DNDEBUG -DFLECS_NDEBUG`. The standard workload and allocation
probe use `-O2` with assertions. Run from the repository root.
Capture the baseline before editing or restore it in a fresh directory.

```bash
set -euo pipefail
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json SDL_VIDEO_DRIVER=x11
mkdir "$out/source"
git archive 8a4d526 | tar -xf - -C "$out/source"
export FLECS_DIR=${FLECS_DIR:-$(realpath ../flecs)}
for rev in base live; do
    root=$PWD
    if [[ $rev == base ]]; then root=$out/source; fi
    (
        cd "$root"
        bake rebuild -r
        bash benchmarks/run.sh --gpu > "$out/$rev.log"
        bash benchmarks/run.sh --gpu > "$out/$rev-repeat.log"
        bash benchmarks/vrx/gpu/graph/current.sh "$out/graph-$rev"
        bash benchmarks/external/build.sh "$out/$rev" --vulkan --controls
    )
    lib=$root/vendor/vrx
    cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread \
        -I"$lib/include" -I"$lib/tests/support" -I"$lib/src" \
        benchmarks/vrx/cpu/arrays.c "$lib/tests/support/test_gpu.c" \
        "$lib"/src/{*.c,recording/*.c,graph/*.c,compiler/*.c,resources/*.c,backend/*.c,backend/sdlgpu/*.c} \
        -Wl,--wrap={malloc,calloc,realloc} $(pkg-config --cflags --libs sdl3) -o "$out/$rev-probe"
    "$out/$rev-probe" > "$out/$rev-arrays.csv"
done
cmp "$out/base-arrays.csv" "$out/live-arrays.csv"
diff -qr "$out/graph-base" "$out/graph-live"
python3 -B benchmarks/external/integrated.py graphs "$out/control" "$out/base"
python3 -B benchmarks/external/paired_graphs.py "$out/paired" "$out/base" "$out/live"
python3 -B benchmarks/external/paired_graphs.py "$out/final-recheck" "$out/base" "$out/live" \
    --recheck docs/data/vrx-8d/arrays/final-recheck.txt
for block in focus-1 focus-2; do
    python3 -B benchmarks/external/paired_graphs.py "$out/$block" "$out/base" "$out/live" \
        --recheck docs/data/vrx-8d/arrays/focus.txt
done
for block in same-1 fixed-1 fixed-2 same-2; do
    target=$out/live
    if [[ $block == same-* ]]; then target=$out/base; fi
    taskset -c 4,5 python3 -B benchmarks/external/paired_graphs.py "$out/$block" "$out/base" "$target" \
        --recheck docs/data/vrx-8d/arrays/affinity.txt
done
```

Replay the saved windows without a GPU.

```bash
set -euo pipefail
for run in control first/before first/after before after; do
    data=docs/data/vrx-8d/arrays/$run
    python3 -B benchmarks/external/integrated.py graphs "$data" | cmp - <(gzip -dc "$data/summary.csv.gz")
done
PYTHONPATH=benchmarks/external python3 -B - <<'PY'
import gzip
from pathlib import Path
from integrated import report
from paired_graphs import trials
data = Path('docs/data/vrx-8d/arrays')
cases_by_run = {name: name for name in ('recheck', 'final-recheck')}
for number in (1, 2):
    cases_by_run[f'focus-{number}'] = 'focus'
    for pair in ('same', 'fixed'):
        cases_by_run[f'{pair}-{number}'] = 'affinity'
for run, listing in cases_by_run.items():
    cases = data / (listing + '.txt')
    for build in ('before', 'after'):
        path = data / run / build
        raw = gzip.decompress((path / 'samples.log.gz').read_bytes())
        summary = next(path.glob('summary.csv*'))
        saved = gzip.decompress(summary.read_bytes()) if summary.suffix == '.gz' else summary.read_bytes()
        assert saved == report('graphs', raw, trials(cases))
PY
```
