# 8.2.2 Merge compatible render passes

Verified 2026-12-25 against `a65949f` (8.2.1). **Keep merging at fixed
order.** A clear and two compatible loads became one physical pass.
The three-draw chain gained 23.2% completed FPS on SDL GPU and 25.3% on
native Vulkan on RTX. At 768 inputs, batching and per-draw costs mattered
more. No control changed the order of the work.

## Physical boundaries and rejection

The [planner](../../vendor/vrx/src/rendering/compiler/execution.c) previously assigned
one physical pass to each render group. This made a pass begin the only
place to check its work ID. The [pass contract](../../vendor/vrx/README.md#physical-render-passes)
now describes spans of consecutive live steps. A reusable plan fixes these
spans per root choice. Fresh graphs apply the same rule after scheduling.
The smallest ready work ID still wins. No dependency, copy cut or lifetime
changes. Every group retains its own ordering and batching phase.

The [definition checks](../../vendor/vrx/src/rendering/constraints/definition.c) restrict
execution to one whole color target and read-only draw inputs. Neither
feedback nor resolves are expressible on the executable path. A continuation
must load the preceding group's stored output. A new clear, a discard
load, a copy, a dispatch or an observable group breaks the chain. The
[plan tests](../../vendor/vrx/tests/plans.c) also reject a second target,
target sampling and a load of discarded contents.

T2 names each group at pass begin or at a marker. The
[validator](../../vendor/vrx/src/rendering/backend/validate.c) checks the expected
transition, draw count and complete consumption of indexed inputs before
advancing. It checks each draw against the geometry and matrix snapshots.
Bindings may carry across a marker. The marker emits no native command.
The [parallel emitter](../../vendor/vrx/src/rendering/compiler/emit.c) resumes at the
logical phase containing the last completed draw, including when a cut
immediately precedes an empty group.

| [Three-group test](../../vendor/vrx/tests/support/graph_images.h) | Required result |
|---|---|
| Empty clear and two empty loads | Work 32, 20, 4 in order. Removing, duplicating or exchanging the later groups fails. The original clears every pixel blue. |
| Exchanged draws | Swap the complete indexed and array bodies, leaving IDs and one draw of three vertices and two instances in each group. Reject at the frozen draw selection. |
| Transform inheritance | Reject a stale matrix within a group and across a merged boundary. Equal matrices need only one push across the boundary. Separate passes restore the first matrix in each pass. |
| Original indexed selections | Reject reordered, adjacent, out-of-range and wrong-ID records. Match the explicit image after restoration. |
| Different roots on the same plan | A single clear turns the target red. The empty selection submits no commands and preserves it. |

The [corruption helper](../../vendor/vrx/tests/support/corruption.h)
installs a native submit callback that would abort. Rejection must preserve
the mapped slot without pending work. Retry uses the original commands.
The fixture checks all 64 × 64 RGBA pixels and 256 B of model data.
The [overwrite controls](../../vendor/vrx/tests/support/compute_images.h)
keep two passes across a copy or dispatch and check intermediate pixels,
final vertex data and matrix-only corruption. See the [prior measurement](transforms.md#rejection-and-retry).

## Four-view warm-ups

The [original 7F.2 samples](../data/vrx-7f2/frames/frames.csv.gz) contain
a 1.82–1.94 ms maximum in all 16 four-view windows for 7E and compact
publication. It occurs at zero-based frame 7 on SDL and 6 on Vulkan.
Compilation took only 129–172 µs on those frames. The
[new probe](../../benchmarks/vrx/gpu/graph/views.c) uses the frozen
13 scenes and both builds. It measures the full submit call and the
nested SDL submission or Vulkan queue call. Each window begins after a
drain and ends after the final drain. Output checks run afterward.

We first ran both scene directions with five and 32 warm-ups, reversing
build and backend order too. An [initial pilot](../data/vrx-822/overlap/pilot.csv.gz)
overlapped the end of the graph audit. We excluded it and used two isolated
pilots with 32 diagnostic frames per window.

| Pilot | Five warm-ups | 32 warm-ups |
|---|---:|---:|
| [First](../data/vrx-822/history/pilot.csv.gz) · [summary](../data/vrx-822/history/pilot-summary.csv) | 0.54% | 0.75% |
| [Repeat](../data/vrx-822/confirm/pilot.csv.gz) · [summary](../data/vrx-822/confirm/pilot-summary.csv) | 0.20% | 0.37% |

Values are median absolute changes in four-view frame P50 from the first
16 frames to the last 16 across eight windows. With 32 warm-ups, 14 of
16 windows were within 1.2%. Two rose 6.2% and 7.4% on different builds
and backends and neither rise repeated. In reverse order, the native call
still took 111–143 µs at frame 16 on SDL and 15 on Vulkan. Stable medians
do not rule out isolated stalls. We kept every sample.

The [101-frame rerun](../data/vrx-822/history/frames.csv.gz) contains
38,688 frames including warm-ups. Each of the 24 processes had one
native submission over 0.75 ms. The frame index below counts from zero
in the affected scene. Both builds showed the same location.

| Warm-ups | Scene order | Affected scene | SDL / Vulkan frame | Time inside native call |
|---:|---|---|---:|---:|
| 5 | Original | Four views | 7 / 6 | 1.71–1.99 ms |
| 5 | Reversed | Distinct producers | 7 / 6 | 1.60–1.69 ms |
| 32 | Original | Sparse | 11 / 10 | 1.60–1.86 ms |
| 32 | Reversed | Explicit | 11 / 10 | 1.59–1.89 ms |

With five warm-ups in the original order, only 15–19 µs of the slow
submit call elapsed outside the native call. Varying the sequence moved
the delay to other workloads. The clocks cannot identify a driver cause.
Use the [32-warm-up windows](../data/vrx-822/history/summary.csv) for
four-view comparisons. Median completed µs/frame over four rounds fell
from 228.0 / 219.3 on 7E to 198.4 / 195.6 with compact publication on
SDL / Vulkan. Keeping two views gave 179.5 / 176.8, one gave
173.6 / 171.7 and sharing one producer across all four gave 191.5 / 186.0.
These are historical binaries with four independent clears.

## Pass counts and traffic

One dispatch generates three vertices. The [workload](../../benchmarks/vrx/gpu/graph/run.c)
issues a clear followed by two loads, one or 256 indexed inputs per
group. The same schedule runs on the unchanged 8.2.1 library
(`a65949f`), the working tree with `VRX_SEPARATE_PASSES` and the default
working tree. The observable middle group in `cut` tests both boundaries.
The four independent clears test culling and sharing. No test changes
the scheduling policy.

The [timestamp layer](../../benchmarks/support/gpu/vrx_gpu_time.c)
counts Vulkan render pass or dynamic rendering begins under both APIs.
For 8.2.1 the workload supplies the logical and attachment counts and the
layer independently counts native passes. Both current builds report all
counts. One 64 × 64 RGBA8 surface holds 16,384 B. Removing two loads and
two stores avoids **65,536 B of nominal full-surface traffic** if each
action transfers the entire surface once. Compression, caching and tiling
can change the actual memory traffic. No device memory bus counter was
collected. Copy byte counts come from the recorded native commands.

| Scene | Live renders | Native passes | Loads | Stores | Dispatches | Copied bytes |
|---|---:|---:|---:|---:|---:|---:|
| Three inputs | 3 | 3 → 1 | 2 → 0 | 3 → 1 | 1 | 272 |
| 768 inputs | 3 | 3 → 1 | 2 → 0 | 3 → 1 | 1 | 61,472 |
| Observable middle | 3 | 3 | 2 | 3 | 1 | 272 |
| Four clears | 4 | 4 | 0 | 4 | 4 | 82,048 |
| Two live | 2 | 2 | 0 | 2 | 2 | 73,856 |
| One live | 1 | 1 | 0 | 1 | 1 | 69,760 |
| Shared producer | 4 | 4 | 0 | 4 | 1 | 81,952 |

Arrows compare separate and merged execution. Both chains use 80 B T1 per
input. Optimized execution emits three draws and one copy in each, with
596 → 340 B T2. Reference execution emits three or 768 draws, five or
770 copies and 724 → 468 or 40,504 → 40,248 B T2. Each chain saves 256 B
of commands and 328 B of occupied compiler storage. Logical phases and
the per-draw selections stay intact.

## Frame cost

[Frames](../data/vrx-822/paired/frames.csv.gz) · [Window totals](../data/vrx-822/paired/windows.csv) · [Percentiles](../data/vrx-822/paired/summary.csv)

The [runner](../../benchmarks/vrx/gpu/graph/passes.py) starts each window
on a fresh renderer. Both backends, both compile modes, fresh graphs and
plan frames run in both orders. The two compatible chains get two more
rounds. Each process warms up for 32 frames, drains, runs 101 frames and
drains again. Completed FPS and process CPU include the final drain.
Full image and generated vertex checks are outside the window. Plan setup
is a separate, single cold build. Partition time is inside compilation.
The [validation timer](../../benchmarks/vrx/gpu/graph/intervals.h) is
inside submission, which includes unmap, replay and queueing. Device time
uses Vulkan command-buffer timestamps. Per-window P95 and P99 use nearest
rank. They describe short windows.

Each sweep has 432 windows and 57,456 frames including warm-ups. Each
plan window compiled one definition and one schedule. The first sweep's
median setup time across APIs and modes for three inputs was 11.24 µs
at 8.2.1, 11.34 µs separate and 11.36 µs merged. For 768 inputs it was
11.23, 11.22 and 11.37 µs. Retained compiler and T2 capacity fell by
512 B on the small and batched chains. The 768-draw reference case
retained the same capacity. The counters exclude immutable definitions,
driver memory and allocator overhead.

The table gives first-sweep medians across four rounds, separate → merged.
Times are µs per frame. Stage values are per-window P50. Process CPU and
completed FPS use whole windows. The first column identifies indexed
inputs, backend, optimized or reference mode and fresh or reusable plan.

| Case | Partition | Compile | Validation | Submit | GPU | Process CPU | Completed FPS |
|---|---:|---:|---:|---:|---:|---:|---:|
| 3 SDL opt fresh | 1.35 → 1.33 | 2.24 → 2.16 | 0.33 → 0.26 | 9.36 → 6.94 | 9.34 → 5.68 | 13.61 → 11.05 | 63,174 → 78,037 |
| 3 SDL opt plan | 0.58 → 0.57 | 1.29 → 1.24 | 0.34 → 0.24 | 9.30 → 6.76 | 9.36 → 5.84 | 12.62 → 10.07 | 60,835 → 68,374 |
| 3 SDL ref fresh | 1.38 → 1.34 | 2.30 → 2.21 | 0.37 → 0.28 | 11.12 → 8.57 | 12.53 → 9.20 | 15.82 → 12.86 | 48,446 → 61,607 |
| 3 SDL ref plan | 0.58 → 0.57 | 1.32 → 1.26 | 0.36 → 0.28 | 10.99 → 8.33 | 12.48 → 9.25 | 14.61 → 11.75 | 49,532 → 63,982 |
| 3 Vulkan opt fresh | 1.36 → 1.36 | 2.25 → 2.22 | 0.34 → 0.25 | 9.49 → 6.25 | 13.30 → 7.50 | 13.50 → 10.63 | 52,594 → 66,663 |
| 3 Vulkan opt plan | 0.56 → 0.57 | 1.30 → 1.26 | 0.33 → 0.23 | 9.64 → 6.08 | 13.17 → 7.44 | 13.49 → 9.65 | 50,409 → 67,612 |
| 3 Vulkan ref fresh | 1.45 → 1.33 | 2.45 → 2.24 | 0.38 → 0.28 | 10.48 → 6.80 | 15.62 → 10.50 | 16.29 → 11.61 | 45,969 → 58,370 |
| 3 Vulkan ref plan | 0.57 → 0.57 | 1.33 → 1.27 | 0.36 → 0.27 | 9.87 → 6.75 | 15.62 → 10.70 | 13.72 → 10.81 | 46,936 → 59,945 |
| 768 SDL opt fresh | 34.13 → 34.56 | 60.96 → 61.28 | 1.72 → 1.67 | 11.85 → 9.44 | 13.22 → 9.44 | 90.57 → 88.99 | 11,016 → 11,217 |
| 768 SDL opt plan | 25.04 → 25.30 | 52.04 → 52.42 | 1.69 → 1.66 | 11.01 → 8.65 | 13.36 → 9.52 | 81.68 → 78.84 | 11,791 → 12,655 |
| 768 SDL ref fresh | 36.09 → 36.46 | 79.91 → 79.50 | 17.39 → 17.34 | 380.03 → 377.51 | 711.52 → 706.86 | 518.80 → 497.49 | 1,344 → 1,336 |
| 768 SDL ref plan | 25.28 → 24.85 | 66.64 → 67.05 | 16.95 → 16.98 | 371.11 → 371.95 | 718.19 → 715.58 | 477.68 → 488.31 | 1,342 → 1,324 |
| 768 Vulkan opt fresh | 34.85 → 34.22 | 62.40 → 60.66 | 1.76 → 1.69 | 10.41 → 8.25 | 17.20 → 12.53 | 93.23 → 88.28 | 10,707 → 11,288 |
| 768 Vulkan opt plan | 25.19 → 24.91 | 51.39 → 51.02 | 1.70 → 1.65 | 11.32 → 8.24 | 17.15 → 12.54 | 80.90 → 77.53 | 12,320 → 12,839 |
| 768 Vulkan ref fresh | 35.30 → 35.32 | 77.42 → 75.79 | 17.30 → 16.58 | 124.14 → 118.78 | 375.41 → 370.35 | 234.76 → 222.28 | 2,493 → 2,513 |
| 768 Vulkan ref plan | 24.54 → 24.71 | 64.50 → 64.95 | 16.60 → 16.57 | 120.58 → 118.46 | 375.66 → 370.27 | 212.60 → 209.93 | 2,491 → 2,527 |

### Repeat and limits

[Repeat frames](../data/vrx-822/repeat-paired/frames.csv.gz) · [Window totals](../data/vrx-822/repeat-paired/windows.csv) · [Percentiles](../data/vrx-822/repeat-paired/summary.csv)

The repeat used the same binaries. Within each sweep we paired rows by
round, API, mode, recording path and scene. The table gives medians of
the paired changes across both sweeps, relative to the separate build
except in the 8.2.1 column. Wins count higher completed FPS against
separate passes. Submit and GPU changes use P50.

| Inputs and mode | Backend | FPS wins | FPS | FPS vs 8.2.1 | Submit | GPU |
|---|---|---:|---:|---:|---:|---:|
| 3, both | SDL | 31/32 | +23.2% | +23.8% | −24.6% | −31.3% |
| 3, both | Vulkan | 31/32 | +25.3% | +24.9% | −33.4% | −37.6% |
| 768, optimized | SDL | 12/16 | +2.9% | +4.3% | −20.8% | −28.4% |
| 768, optimized | Vulkan | 14/16 | +4.3% | +4.7% | −22.7% | −27.1% |
| 768, reference | SDL | 9/16 | +0.5% | −0.1% | −0.2% | −0.4% |
| 768, reference | Vulkan | 11/16 | +0.7% | +2.1% | −1.5% | −1.4% |

For three inputs, validation changes accounted for about 0.1 µs of the
2–4 µs submit reduction. Most of the gain came outside the validator.
Median frame P99 fell in 58 of 64 pairs. At 768 inputs, compile time
already exceeded optimized submission time. Reference mode still sent
770 copy regions and 768 draws. Its SDL frame P99 rose in eight of
16 pairs, with a median paired change of +1.7%. Median P99 across windows
went from 959 to 1,119 µs in the first sweep and 1,037 to 1,100 µs in the
repeat. The direction varied by round. Do not rely on a reference-mode
latency improvement.

GPU medians in the unmergeable controls moved by at most 0.4% in either
sweep using the same paired comparison. The SDL observable cut showed
+10.2% completed FPS in the first sweep and −0.1% in the repeat with
identical commands. Treat small throughput differences cautiously.
These results cover a small offscreen target on one discrete device.
They leave [scheduling for adjacency](../../TODO.md#follow-up-from-822)
open.

## External controls

The [five-path runner](../../benchmarks/external/integrated.py) replayed
both orders with 101 measured frames per window. It checks full images
and work in separate probes. Across 344 timing windows, median draw counts,
T1 and T2, copy regions and transfer bytes matched
[6K.4](../data/vrx-6k4/) and [7F.2](../data/vrx-7f2/).
Core also matched [6L](../data/vrx-6l/nvidia/core/).

| Group and raw samples | Windows | Median VRX SDL / Vulkan FPS relative to 6K.4 | Relative to 7F.2 |
|---|---:|---:|---:|
| [Core](../data/vrx-822/core/summary.csv) · [samples](../data/vrx-822/core/samples.log.gz) | 142 | 0.988 / 0.985 | 0.959 / 0.959 |
| [Threading](../data/vrx-822/threads/summary.csv) · [samples](../data/vrx-822/threads/samples.log.gz) | 88 | 0.982 / 0.987 | 0.956 / 0.943 |
| [Scaling](../data/vrx-822/scale/summary.csv) · [samples](../data/vrx-822/scale/samples.log.gz) | 114 | 0.997 / 0.996 | 0.957 / 0.933 |

These are medians of matched ratios for **explicit frames**. Core ratios
against 6L were 0.976 / 0.983. Direct Vulkan and bgfx core ratios against
7F.2 were 0.991 and 0.999. The historical differences include intervening
[validation changes](command-validation.md#attribution) and machine
variation. Some windows overlapped CPU builds or tests. Use the paired
graph runs above to isolate grouping.

For 50k resident asteroids, 1,000 draws and 4 MB transferred, ordinary
VRX SDL / Vulkan delivered 534–542 / 546 FPS. Direct SDL / Vulkan gave
575–610 / 594–608 and sequential bgfx 532–534. Producer-ordered controls
gave 586–587 / 594–599 and 564–588 respectively. At one million distinct
draws and 80 MB, VRX SDL / Vulkan delivered 1.46–1.47 / 6.60 FPS against
1.65–1.67 / 8.50–8.64 direct. The pinned bgfx limit of 65,535 draws
excluded 100k and 1M unique and 1M mixed. Cold latency, setup, end-to-end
tails and competing simulation results remain separate in the tables.
The external harness has no matching graph or plan variant. The graph
workloads here use different shaders, transfers and images, so their FPS
cannot be compared directly to bgfx.

## Shared checks

The [RTX suite](../data/vrx-822/gpu.log) passed both policies, modes and
backends, including presentation skips and Vulkan lifetime recovery.
All eight offscreen placements passed on [RTX](../data/vrx-822/nvidia.log)
and [integrated Radeon](../data/vrx-822/radeon.log) in both modes.
Radeon presentation remains [outside this check](../../TODO.md#follow-ups-from-6k).
The 18 CPU suites passed with [ASan, leak detection and UBSan](../data/vrx-822/sanitizers.log)
and separately with [merging disabled](../data/vrx-822/unmerged.log).

The [graph audit](../../benchmarks/vrx/gpu/graph/current.sh) matched
8.2.1 byte for byte on [fresh](../data/vrx-822/graph/audit.csv) and
[plan](../data/vrx-822/graph/plan.csv) rows for 13 scenes, all
[263 output hashes](../data/vrx-822/graph/outputs.sha256) and
[four shaders](../data/vrx-822/graph/shaders.sha256).
The first audit linked the planner outside the library, allowing plan setup
to consume frame identities reserved by the allocator probe. Linking each
planner with its registry restored the historical generation order.
The portable trace control uses separate passes. The 13 GPU scenes use
the default compiler. Their [7H command, table and reference bytes](../data/vrx-7h4/graph/)
and [7F.2 normalization](reuse.md#counting-builds-and-checking-execution)
still match.

The additional [48 chain cases](../data/vrx-822/graph/chains.csv) compared
the full T2, tables, references and images between recording paths and
backends within each policy. Across policies, images, tables and decoded
selections matched, as did the command bytes for the observable cut.
The [hashes](../data/vrx-822/graph/chains.sha256) retain one copy per
policy and mode. Each renderer released the pipeline, compute registration
and generated buffer while referenced, then retired pins through all
three frame slots.

Bake rebuilt the package, recursive tree, Flecs benchmark and three
examples. The installed headers matched. All 75 Flecs checks and 12 frames
of each example on both backends passed. GCC and Clang 19 checked the
library, public headers and graph example with warnings as errors.
Formatting, shell syntax, Doxygen, strict mypy per module tree, graph
and external checker tests, placement buckets, SPIR-V validation, module
and consumer includes passed. Mermaid 12.3.0 rendered all ten
[architecture diagrams](../architecture.md).

The [standard CPU harness](../benchmarks.md#sources-and-measurement-boundaries)
measures explicit frame begin through compilation. All 32 cases preserved
work, peak, commands and uploads against the unchanged and
[8.2.1](../data/vrx-821/repeat.csv) runs. Values below are medians of
per-case elapsed ratios. [M1](../data/vrx-baseline.csv) shares 22 cases
and differs in setup and upload accounting. It has no graph baseline.

| CPU and demo | CPU / unchanged | CPU / 8.2.1 | CPU / M1 | GPU median | Paced CPU median |
|---|---:|---:|---:|---:|---:|
| [Before](../data/vrx-822/before.csv) · [demo](../data/vrx-822/before.log) | 1.000 | 0.999 | 0.767 | 8.208 µs | 10.78 ms |
| [After](../data/vrx-822/after.csv) · [demo](../data/vrx-822/after.log) | 0.991 | 0.988 | 0.725 | 8.928 µs | 8.06 ms |
| [Repeat](../data/vrx-822/repeat.csv) · [demo](../data/vrx-822/repeat.log) | 0.998 | 1.001 | 0.761 | 9.040 µs | 10.59 ms |

In the repeat, 100k unique optimized inputs on one worker took 15.26 ns
to record and 29.54 ns to compile per input. Each emitted one draw with
80 B T1 and 68.00124 B T2. Peak usage was 31,200,268 B and 100,001 requests
became one 8 MB copy, all useful. Four workers recorded identical inputs
3.35× faster than one. Every demo matched 480,000 pixels and recorded
12 GPU timestamps with three regions and 148 B per frame. GPU time covers
command buffers. Paced CPU includes presentation waits. Prior GPU medians
were [8.256 µs at 8.2.1](transforms.md#shared-checks) and
[10.048 µs at M1](early.md#1-establish-correctness-and-performance-baselines).
These short runs cannot establish latency tails.

Against the initial control, both post-change runs took over 5% longer
for empty and single-draw frames in both modes and the optimized 16 MiB
mixed upload. [Four more rounds](../data/vrx-822/cpu/) reversed build
order on even rounds. The median paired ratios were 0.992–1.024 for
empty and single-draw cases and 1.046 for the mixed upload. No case lost
over 5% in all four rounds. The mixed upload is dominated by recording
and varies from 136 to 193 µs in the new runs. These explicit workloads
have no logical groups to merge.

## Reproduction

Linux x86-64, Ryzen 7 7800X3D, RTX 5080 driver 620.73.04, Vulkan 1.4.357,
SDL 3.5.0 and GCC 15.3.0. Graph builds use GNU C11 with
`-O2 -Wall -Wextra -Werror -pthread`. Bake uses debug builds. Run the
[graph comparison](../../benchmarks/vrx/gpu/graph/README.md#physical-render-passes)
on one idle GPU with the full Git history. It includes both collection and
offline verification. Use the [external prerequisites](../../benchmarks/external/README.md#integrated-controls)
for pinned bgfx, bx, bimg and Flecs. Use a rebuilt checkout of `a65949f`
for the pre-change standard run.

```bash
set -euo pipefail
out=$(mktemp -d)
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json
export SDL_VIDEO_DRIVER=x11
bake rebuild
bake rebuild -r
bake rebuild benchmarks/flecs
bake run benchmarks/flecs -- check
bash vendor/vrx/tests/run.sh --gpu
bash vendor/vrx/tests/run.sh --placement
env -u SDL_VIDEO_DRIVER VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json \
    bash vendor/vrx/tests/run.sh --placement
bash examples/smoke.sh
bash benchmarks/vrx/gpu/graph/current.sh "$out/graph"
for file in audit.csv plan.csv outputs.sha256 shaders.sha256; do
    cmp "$out/graph/$file" "docs/data/vrx-821/graph/$file"
done
bash benchmarks/run.sh --gpu > "$out/after.out"
bash benchmarks/run.sh --gpu > "$out/repeat.out"
bash benchmarks/external/build.sh "$out/external" --vulkan --controls
for group in core threads scale; do
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" "$out/external"
    python3 -B benchmarks/external/integrated.py "$group" "$out/$group" | cmp - "$out/$group/summary.csv"
done
```

For the sanitizer run, replace `-O2` in the
[CPU suite](../../vendor/vrx/tests/run.sh) with
`-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer`.
Set `ASAN_OPTIONS=detect_leaks=1` and run outside ptrace. For separate CPU
coverage, add `-DVRX_SEPARATE_PASSES` to the ordinary flags.

To reproduce the extra CPU rounds, build the standard harness once per
revision. The following uses the same units and flags as
[`benchmarks/run.sh`](../../benchmarks/run.sh).

```bash
set -euo pipefail
out=$(mktemp -d)
mkdir "$out/base"
git archive a65949f vendor/vrx benchmarks/vrx/cpu | tar -xf - -C "$out/base"
for v in previous merged; do
    (
        if [[ $v == previous ]]; then cd "$out/base"; fi
        read -ra sdl <<<"$(pkg-config --cflags --libs sdl3)"
        cc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Ivendor/vrx/include -Ivendor/vrx/tests/support \
            benchmarks/vrx/cpu/vrx_baseline.c vendor/vrx/tests/support/test_gpu.c \
            vendor/vrx/src/{*.c,recording/*.c,resources/*.c,graph/*.c,compiler/*.c,backend/*.c,backend/sdlgpu/*.c} \
            "${sdl[@]}" -o "$out/$v"
    )
done
for i in 1 2 3 4; do
    versions=(previous merged)
    if (( i % 2 == 0 )); then versions=(merged previous); fi
    for v in "${versions[@]}"; do "$out/$v" > "$out/$i-$v.csv"; done
done
```
